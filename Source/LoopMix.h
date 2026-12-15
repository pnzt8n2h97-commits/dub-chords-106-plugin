#pragma once
// Loop MIXER sound for the plugin looper (port of the web loop mixer, index.html lpEqNodes / lpFltNodes / lpFxGraph, 19-21 Nov 2026):
// - per layer: 3-band EQ (LOW shelf 100 Hz, MID bell 900 Hz Q .7, HIGH shelf 5 kHz, +-12 dB) then the DJ FILTER (-100..+100: left = low-pass down to
//   150 Hz, right = high-pass up to 6 kHz, 0 = off), then the fader. WebAudio's BiquadFilterNode formulas (RBJ cookbook; shelves with S = 1;
//   low- / high-pass Q given in dB, as WebAudio does). The filter glides (20 ms) so a jump never clicks.
// - two sends per layer, after the fader: DELAY (tape echo, dotted 1/8 at the host tempo, HP 180 Hz in, LP 2.6 kHz in the feedback, feedback .48,
//   a quarter of the repeats also into the reverb) and REVERB (2.4 s generated IR, seed 4242, normalised like WebAudio's ConvolverNode).
// Used live (audio thread) and offline (the WAV mix export: same classes, fresh state).
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <cmath>
#include <vector>
#include "DubDelay.h"

namespace loopmix
{
struct Biquad      // transposed direct form II, stereo
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
    inline float run (float x, int ch)
    {
        const double y = b0 * x + z1[ch]; z1[ch] = b1 * x - a1 * y + z2[ch]; z2[ch] = b2 * x - a2 * y; return (float) y;
    }
    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2) { b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0; }
    // WebAudio BiquadFilterNode (Chromium biquad.cc)
    void lowShelf (double sr, double f, double dB)
    {
        const double A = std::pow (10.0, dB / 40), w = 2 * juce::MathConstants<double>::pi * f / sr, s = std::sin (w), c = std::cos (w), al = .5 * s * std::sqrt (2.0), k = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) - (A - 1) * c + k), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - k), (A + 1) + (A - 1) * c + k, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - k);
    }
    void highShelf (double sr, double f, double dB)
    {
        const double A = std::pow (10.0, dB / 40), w = 2 * juce::MathConstants<double>::pi * f / sr, s = std::sin (w), c = std::cos (w), al = .5 * s * std::sqrt (2.0), k = 2 * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * c + k), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - k), (A + 1) - (A - 1) * c + k, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - k);
    }
    void peaking (double sr, double f, double Q, double dB)
    {
        const double A = std::pow (10.0, dB / 40), w = 2 * juce::MathConstants<double>::pi * f / sr, al = std::sin (w) / (2 * Q), c = std::cos (w);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowPass (double sr, double f, double qDb)
    {
        f = juce::jlimit (10.0, sr * .4999, f); const double w = 2 * juce::MathConstants<double>::pi * f / sr, s = std::sin (w), c = std::cos (w), al = s / (2 * std::pow (10.0, qDb / 20));
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highPass (double sr, double f, double qDb)
    {
        f = juce::jlimit (5.0, sr * .4999, f); const double w = 2 * juce::MathConstants<double>::pi * f / sr, s = std::sin (w), c = std::cos (w), al = s / (2 * std::pow (10.0, qDb / 20));
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
};

// the settings of one layer's strip (written by the message thread, read by the audio thread)
struct Strip
{
    std::atomic<float> eq[3] { { 0.f }, { 0.f }, { 0.f } };   // LOW, MID, HIGH in dB
    std::atomic<float> flt { 0.f };                           // -100..+100
    std::atomic<float> sendD { 0.f }, sendR { 0.f };          // 0..1
    std::atomic<float> peak { 0.f };                          // after the fader, max since the editor last read it
};

inline void filterFreqs (float v, double sr, double& lp, double& hp)
{
    const double t = std::abs (v) / 100.0, ny = juce::jmin (20000.0, sr / 2);
    lp = v < 0 ? 20000.0 * std::pow (150.0 / 20000.0, t) : ny; hp = v > 0 ? 20.0 * std::pow (6000.0 / 20.0, t) : 10.0;
}

// the EQ + filter of one layer (state per layer)
struct StripDsp
{
    Biquad eq[3], lp, hp; float eqSet[3] { 1e9f, 1e9f, 1e9f }; double lpF = -1, hpF = -1; bool flat = true;
    void reset() { for (auto& b : eq) b.reset(); lp.reset(); hp.reset(); for (auto& e : eqSet) e = 1e9f; lpF = hpF = -1; }
    // in place on [0, n); glide = false jumps straight to the filter setting (offline)
    void process (const Strip& st, double sr, float* L, float* R, int n, bool glide = true)
    {
        bool any = false;
        for (int k = 0; k < 3; ++k)
        {
            const float g = st.eq[k].load (std::memory_order_relaxed);
            if (g != eqSet[k]) { eqSet[k] = g; if (k == 0) eq[0].lowShelf (sr, 100, g); else if (k == 1) eq[1].peaking (sr, 900, .7, g); else eq[2].highShelf (sr, 5000, g); }
            any = any || g != 0.0f;
        }
        double tl, th; filterFreqs (st.flt.load (std::memory_order_relaxed), sr, tl, th);
        if (lpF < 0 || ! glide) { lpF = tl; hpF = th; }
        else { const double a = 1.0 - std::exp (-n / (sr * .02)); lpF = std::exp (std::log (lpF) + (std::log (tl) - std::log (lpF)) * a); hpF = std::exp (std::log (hpF) + (std::log (th) - std::log (hpF)) * a); }
        const double qDb = 1.0 + 17.0 * std::pow (std::abs (st.flt.load (std::memory_order_relaxed)) / 100.0, 0.8);      // owner 14 Dec: the DJ filter screams (resonance 1 -> 18 dB as it is pushed), same as the page
        lp.lowPass (sr, lpF, qDb); hp.highPass (sr, hpF, qDb);
        const bool fOn = lpF < 19000.0 || hpF > 12.0;
        if (! any && ! fOn) { if (! flat) { for (auto& b : eq) b.reset(); lp.reset(); hp.reset(); flat = true; } return; }
        flat = false;
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            for (int k = 0; k < 3; ++k) { l = eq[k].run (l, 0); r = eq[k].run (r, 1); }
            l = hp.run (lp.run (l, 0), 0); r = hp.run (lp.run (r, 1), 1);
            L[i] = l; R[i] = r;
        }
    }
};

// the loops' own reverb impulse (index.html lpIR): TYPE sets the base decay + colour, SIZE stretches it, TONE brightens it (owner 15 Dec); scaled like WebAudio's ConvolverNode (normalize = true) scales it
inline juce::AudioBuffer<float> makeIR (double sr, int type = 0, float size = .5f, float tone = .5f, float damp = 0.0f)
{
    struct Ty { double t, c0, c1, at; };
    static const Ty ty[5] = { { 2.6, .55, .4, .012 }, { 1.6, .35, .3, .004 }, { 3.4, .45, .45, .02 }, { .9, .35, .25, .006 }, { 5.5, .3, .5, .03 } };
    const Ty& y = ty[juce::jlimit (0, 4, type)];
    const double f = .4 + 1.2 * juce::jlimit (0.0f, 1.0f, size), br = .4 + 1.2 * juce::jlimit (0.0f, 1.0f, tone), t60 = juce::jmin (6.0, y.t * f), a = 6.9 / t60;
    const int len = juce::jmax (64, (int) std::floor (sr * juce::jmin (6.0, t60 * .92))); juce::AudioBuffer<float> b (2, len);
    uint32_t seed = 4242; auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (double) seed / 4294967296.0 * 2.0 - 1.0; };
    const double span = len / sr;
    for (int ch = 0; ch < 2; ++ch)
    {
        float* d = b.getWritePointer (ch); double lpS = 0;
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr, env = std::exp (-t * a) * (t < y.at ? t / y.at : 1.0);
            lpS += (rnd() - lpS) * juce::jmin (.95, (y.c0 - (y.c0 - y.c1) * juce::jmin (1.0, t / span)) * br * (1.0 - juce::jlimit (0.0f, 1.0f, damp) * .75 * juce::jmin (1.0, t / span))); d[i] = (float) (lpS * env);
        }
    }
    double power = 0; for (int c = 0; c < 2; ++c) { auto* d = b.getReadPointer (c); for (int i = 0; i < len; ++i) power += (double) d[i] * d[i]; }
    power = std::sqrt (power / (2.0 * len)); if (! std::isfinite (power) || power < .000125) power = .000125;      // Chromium Reverb::CalculateNormalizationScale
    b.applyGain ((float) ((1 / power) * std::pow (10.0, -58.0 / 20.0) * (44100.0 / sr)));
    return b;
}

// the shared send effects: tape delay (feeds the reverb a little) + reverb
struct SendFx
{
    double sr = 48000; bool loaded = false;
    DubDelay dd; DubDelay::Settings ds; std::vector<float> yL, yR;      // owner 14 Dec: the loop delay is a copy of the synth's dub delay (same settings, set every block)
    juce::dsp::Convolution conv { juce::dsp::Convolution::NonUniform { 512 } };
    std::vector<float> rv[2];
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> pre { 8192 };      // the reverb's PRE-DELAY
    std::vector<float> pvL, pvR; int lastN = 0;      // last block of the reverb return, fed back into the echo (REVERB -> DELAY send)
    float eOut = 1.0f, rOut = 1.0f;      // solo masks: a return not soloed is silent at the output (its feed into the other stays)
    float d2r = .25f, r2d = 0.0f, rret = 1.0f, preMs = 0.0f;      // echo -> reverb, reverb -> echo, REVERB return level, pre-delay
    std::atomic<float> epk { 0.0f }, rpk { 0.0f };      // return meters (peaks since the last read)
    void setRev (int type, float size, float tone, float damp) { conv.loadImpulseResponse (makeIR (sr, type, size, tone, damp), sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no); }
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate; ds.mix = 1.0f; dd.prepare (sr, ds); yL.assign ((size_t) juce::jmax (1, maxBlock), 0.0f); yR.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        for (auto& v : rv) v.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        pre.setMaximumDelayInSamples ((int) (sr * .12) + 4); pre.prepare ({ sr, (juce::uint32) juce::jmax (1, maxBlock), 2 }); pre.reset(); pvL.assign ((size_t) juce::jmax (1, maxBlock), 0.0f); pvR.assign ((size_t) juce::jmax (1, maxBlock), 0.0f); lastN = 0;
        conv.reset(); conv.prepare ({ sr, (juce::uint32) juce::jmax (1, maxBlock), 2 });
        conv.loadImpulseResponse (makeIR (sr), sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }
    void reset() { dd.prepare (sr, ds); conv.reset(); }
    void setDelay (const DubDelay::Settings& s, bool thr) { ds = s; ds.mix = 1.0f; if (thr) ds.fb = std::max (ds.fb, .88f); dd.set (ds); }      // the strip sends are the send; THROW: feedback up like the synth's
    float ret = 1.0f;      // ECHO return level (audio thread sets it before process)
    int irLength() const { return conv.getCurrentIRSize(); }
    // dIn / rIn: the send buses; the effect returns are ADDED to L / R. n <= maxBlock.
    void process (float* dL, float* dR, float* rL, float* rR, float* L, float* R, int n, double)
    {
        if (r2d > 0) { const int m = juce::jmin (n, lastN); for (int i = 0; i < m; ++i) { dL[i] += r2d * pvL[(size_t) i]; dR[i] += r2d * pvR[(size_t) i]; } }      // the reverb back into the echo
        dd.process (dL, dR, yL.data(), yR.data(), n);
        float e = 0;
        for (int i = 0; i < n; ++i)
        {
            const float a = ret * yL[(size_t) i], b = ret * yR[(size_t) i];
            L[i] += eOut * a; R[i] += eOut * b; e = juce::jmax (e, std::abs (a), std::abs (b));      // the repeats, at the ECHO strip's RETURN
            rL[i] += d2r * a; rR[i] += d2r * b;      // and some of them into the reverb (dub wash)
        }
        if (e > epk.load (std::memory_order_relaxed)) epk.store (e, std::memory_order_relaxed);
        float* ch[2] = { rL, rR };
        juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n);
        pre.setDelay ((float) (preMs * .001 * sr)); pre.process (juce::dsp::ProcessContextReplacing<float> (blk));
        conv.process (juce::dsp::ProcessContextReplacing<float> (blk));
        float r = 0;
        for (int i = 0; i < n; ++i) { const float a = rret * rL[i], b = rret * rR[i]; L[i] += rOut * a; R[i] += rOut * b; pvL[(size_t) i] = a; pvR[(size_t) i] = b; r = juce::jmax (r, std::abs (a), std::abs (b)); }
        lastN = n; if (r > rpk.load (std::memory_order_relaxed)) rpk.store (r, std::memory_order_relaxed);
    }
};
}
