#pragma once
// Reverb: generated stereo noise IR (index.html makeIR L1945-1956) in a convolver, normalised the way
// WebAudio's ConvolverNode does (normalize = true). Size / damp changes rebuild the IR on a background
// thread, 200 ms after the last change (queueIR). Fixed seed, so the same settings give the same IR.
#include <juce_dsp/juce_dsp.h>
#include <atomic>

class IrReverb : private juce::Thread
{
public:
    IrReverb() : juce::Thread ("DubChords IR") {}
    ~IrReverb() override { stopThread (2000); }

    void prepare (double sampleRate, int maxBlock, float size, float damp)
    {
        stopThread (2000);
        sr = sampleRate;
        conv.reset();
        conv.prepare ({ sr, (juce::uint32) juce::jmax (1, maxBlock), 2 });
        wantSize = size; wantDamp = damp;
        build (size, damp);
        startThread (juce::Thread::Priority::low);
    }

    // audio thread: note the wanted settings, the thread rebuilds when they settle
    void request (float size, float damp)
    {
        wantSize.store (size, std::memory_order_relaxed);
        wantDamp.store (damp, std::memory_order_relaxed);
    }

    // stereo in place: L with IR L, R with IR R
    void process (float* L, float* R, int n)
    {
        float* ch[2] = { L, R };
        juce::dsp::AudioBlock<float> block (ch, 2, (size_t) n);
        conv.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    // offline use (render harness): true once the convolver has picked up an IR
    int irLength() const { return conv.getCurrentIRSize(); }

private:
    void run() override
    {
        double changedAt = 0; bool pending = false;
        float lastS = builtSize, lastD = builtDamp;
        while (! threadShouldExit())
        {
            wait (20);
            const float s = wantSize.load (std::memory_order_relaxed), d = wantDamp.load (std::memory_order_relaxed);
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (s != lastS || d != lastD) { lastS = s; lastD = d; changedAt = now; pending = true; }
            if (pending && now - changedAt >= 200)
            {
                pending = false;
                if (s != builtSize || d != builtDamp) build (s, d);
            }
        }
    }

    void build (float size, float damp)
    {
        builtSize = size; builtDamp = damp;
        const int len = juce::jmax (1, (int) std::floor (sr * size));
        juce::AudioBuffer<float> ir (2, len);
        juce::Random rnd (0x106);
        // web makeIR (dc65111): early reflections (different per side), a dense tail that builds up over 15-40 ms, exponential decay
        // (-60 dB at 85% of Size), darkening as it fades (Damp), 2-pole smoothing. Each side is scaled to the same energy (the web
        // matches both to its old IR's energy; the convolver's normalisation below then sets the overall level).
        const double pi = juce::MathConstants<double>::pi;
        const double T60 = std::max (.3, size * .85), k = std::log (1000.0) / T60,
                     bld = sr * (.015 + .025 * std::min (1.0, size / 4.0)), erEnd = std::max (.01, std::min (.08, size * .3));
        double chE[2] {};
        for (int c = 0; c < 2; ++c)
        {
            auto* d = ir.getWritePointer (c);
            double l1 = 0, l2 = 0, e0 = 0; int n0 = 0;
            for (int i = 0; i < len; ++i)
            {
                const double x = (double) i / len, a = std::exp (-2 * pi * std::min (sr * .45, 1.4 * damp * (1 - .85 * x)) / sr);
                const double env = std::exp (-k * i / sr) * (1 - std::exp (-i / bld)) * std::min (1.0, (len - i) / (sr * .05));
                l1 = (rnd.nextDouble() * 2 - 1) * (1 - a) + l1 * a; l2 = l1 * (1 - a) + l2 * a;
                d[i] = (float) (l2 * env);
                if (i > bld * 2 && i < bld * 2 + sr * .05) { e0 += (double) d[i] * d[i]; ++n0; }
            }
            const double lvl = std::sqrt (e0 / std::max (1, n0)) * 7;      // early reflections sit clearly above the tail as it starts
            for (int j = 0; j < 12; ++j)
            {
                const int t0 = (int) std::floor ((.003 + rnd.nextDouble() * (erEnd - .003)) * sr);
                const double amp = lvl * (1 - .55 * j / 12) * (.6 + .4 * rnd.nextDouble()) * (rnd.nextDouble() < .5 ? -1 : 1);
                for (int m = 0; m < 10 && t0 + m < len; ++m) d[t0 + m] += (float) (amp * std::exp (-m / 2.5) * (m ? .5 : 1));
            }
            for (int i = 0; i < len; ++i) chE[c] += (double) d[i] * d[i];
        }
        if (chE[0] > 0 && chE[1] > 0) ir.applyGain (1, 0, len, (float) std::sqrt (chE[0] / chE[1]));     // both sides the same energy
        double power = 0;
        for (int c = 0; c < 2; ++c) { auto* d = ir.getReadPointer (c); for (int i = 0; i < len; ++i) power += (double) d[i] * d[i]; }
        // Chromium Reverb::CalculateNormalizationScale
        power = std::sqrt (power / (2.0 * len));
        if (! std::isfinite (power) || power < .000125) power = .000125;
        const double scale = (1 / power) * std::pow (10.0, -58.0 / 20.0) * (44100.0 / sr);
        ir.applyGain ((float) scale);
        conv.loadImpulseResponse (std::move (ir), sr, juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }

    double sr = 48000;
    juce::dsp::Convolution conv { juce::dsp::Convolution::NonUniform { 512 } };
    std::atomic<float> wantSize { 3.5f }, wantDamp { 4000 };
    float builtSize = 0, builtDamp = 0;
};
