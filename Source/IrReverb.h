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
        double power = 0;
        for (int c = 0; c < 2; ++c)
        {
            auto* d = ir.getWritePointer (c);
            double lp = 0;
            for (int i = 0; i < len; ++i)
            {
                const double x = (double) i / len, cutoff = damp * (1 - .85 * x), a = std::exp (-2 * juce::MathConstants<double>::pi * cutoff / sr);
                const double env = std::pow (1 - x, 2.5) * std::min (1.0, i / (sr * .01));
                lp = (rnd.nextDouble() * 2 - 1) * env * (1 - a) + lp * a;
                d[i] = (float) lp;
                power += (double) d[i] * d[i];
            }
        }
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
