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

// the 2.4 s send-reverb IR (index.html lpIR), scaled like WebAudio's ConvolverNode (normalize = true) scales it
inline juce::AudioBuffer<float> makeIR (double sr)
{
    const int len = (int) std::floor (sr * 2.4); juce::AudioBuffer<float> b (2, len);
    uint32_t seed = 4242; auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (double) seed / 4294967296.0 * 2.0 - 1.0; };
    for (int ch = 0; ch < 2; ++ch)
    {
        float* d = b.getWritePointer (ch); double lpS = 0;
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr, env = std::exp (-t * 2.6) * (t < .012 ? t / .012 : 1.0);
            lpS += (rnd() - lpS) * (.55 - .4 * juce::jmin (1.0, t / 2.4)); d[i] = (float) (lpS * env);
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
    double sr = 48000; std::vector<float> dl[2]; int w = 0; double dT = .5;
    Biquad hp, tone; bool loaded = false;
    juce::dsp::Convolution conv { juce::dsp::Convolution::NonUniform { 512 } };
    std::vector<float> rv[2];
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate; for (auto& v : dl) v.assign ((size_t) (sr * 2.0) + 4, 0.0f); w = 0;
        hp.highPass (sr, 180, 1.0); tone.lowPass (sr, 2600, 1.0); hp.reset(); tone.reset();
        for (auto& v : rv) v.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        conv.reset(); conv.prepare ({ sr, (juce::uint32) juce::jmax (1, maxBlock), 2 });
        conv.loadImpulseResponse (makeIR (sr), sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }
    void reset() { for (auto& v : dl) std::fill (v.begin(), v.end(), 0.0f); hp.reset(); tone.reset(); conv.reset(); }
    int irLength() const { return conv.getCurrentIRSize(); }
    static double delayTime (double bpm) { return juce::jmin (1.9, .75 * 60.0 / juce::jmax (20.0, bpm)); }
    // dIn / rIn: the send buses (replaced by nothing useful); the effect returns are ADDED to L / R. n <= maxBlock.
    void process (float* dL, float* dR, float* rL, float* rR, float* L, float* R, int n, double bpm)
    {
        const double target = delayTime (bpm); const int sz = (int) dl[0].size();
        for (int i = 0; i < n; ++i)
        {
            dT += (target - dT) * .0005;                                  // tempo changes slide the delay time
            double rp = w - dT * sr; while (rp < 0) rp += sz; const int i0 = (int) rp, i1 = (i0 + 1) % sz; const float f = (float) (rp - i0);
            const float yl = tone.run (dl[0][(size_t) i0] + (dl[0][(size_t) i1] - dl[0][(size_t) i0]) * f, 0),
                        yr = tone.run (dl[1][(size_t) i0] + (dl[1][(size_t) i1] - dl[1][(size_t) i0]) * f, 1);
            dl[0][(size_t) w] = hp.run (dL[i], 0) + .48f * yl; dl[1][(size_t) w] = hp.run (dR[i], 1) + .48f * yr; w = (w + 1) % sz;
            L[i] += yl; R[i] += yr;                                       // the repeats
            rL[i] += .25f * yl; rR[i] += .25f * yr;                       // and a quarter of them into the reverb (dub wash)
        }
        float* ch[2] = { rL, rR };
        juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n);
        conv.process (juce::dsp::ProcessContextReplacing<float> (blk));
        for (int i = 0; i < n; ++i) { L[i] += rL[i]; R[i] += rR[i]; }
    }
};
}
