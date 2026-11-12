#pragma once
// Master bus (index.html L1792-1800): vol -> compressor -> safety limiter.
// Compressor: WebAudio DynamicsCompressorNode settings (threshold -10, ratio 6, attack 5 ms, release 200 ms,
// knee 30). Emulates the Chromium kernel's static knee curve, its automatic make-up gain ((1/curve(1))^0.6)
// and its 6 ms look-ahead; detector, 32-frame gain steps, attack and 4-zone adaptive release follow dynamics_compressor_kernel.cc (step 6).
// Limiter: x .5 -> soft curve (WaveShaper, 2x oversampled) -> x 2.
#include "WebAudioDsp.h"
#include <juce_dsp/juce_dsp.h>
#include <vector>

class MasterBus
{
public:
    void prepare (double sampleRate, int maxBlock, float vol)
    {
        sr = sampleRate;
        volS.setTau (.02, sr); volS.snap (vol);
        initCurve (-10, 30, 6);
        int size = 1; while (size < (int) (sr * .006) + 4) size <<= 1;
        for (auto& b : la) b.assign ((size_t) size, 0.0f);
        laMask = size - 1; laW = 0; laD = (int) std::round (sr * .006);
        detAvg = 1; compGain = 1; envRate = 1; maxAttackDb = -1; divCount = 0; scaledDesiredHold = 1;
        attackFrames = .005 * sr; satReleaseFrames = .0025 * sr;
        {   // adaptive release polynomial (zones .09 .16 .42 .98 of the 200 ms release)
            const double rf = sr * .2, y1 = rf * .09, y2 = rf * .16, y3 = rf * .42, y4 = rf * .98;
            kA = 0.9999999999999998 * y1 + 1.8432219684323923e-16 * y2 - 1.9373394351676423e-16 * y3 + 8.824516011816245e-18 * y4;
            kB = -1.5788320352845888 * y1 + 2.3305837032074286 * y2 - 0.9141194204840429 * y3 + 0.1623677525612032 * y4;
            kC = 0.5334142869106424 * y1 - 1.272736789213631 * y2 + 0.9258856042207512 * y3 - 0.18656310191776226 * y4;
            kD = 0.08783463138207234 * y1 - 0.1694162967925622 * y2 + 0.08588057951595272 * y3 - 0.00429891410546283 * y4;
            kE = -0.042416883008123074 * y1 + 0.1115693827987602 * y2 - 0.09764676325265872 * y3 + 0.028494263462021576 * y4;
        }
        os.reset (new juce::dsp::Oversampling<float> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false));
        os->initProcessing ((size_t) juce::jmax (1, maxBlock));
        os->reset();
    }

    void setVol (float v) { volS.target = v; }

    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double g = volS.tick();
            const double l = L[i] * g, r = R[i] * g;
            // Chromium DynamicsCompressorKernel::Process: the gain target is read every 32 frames,
            // the detector runs per sample on the un-delayed signal, the gain is applied to the 6 ms delayed one.
            if (divCount == 0)
            {
                const double scaledDesired = std::asin (std::min (1.0, detAvg)) / (.5 * juce::MathConstants<double>::pi);
                const bool releasing = scaledDesired > compGain;
                double diffDb = wa_db (compGain / scaledDesired);
                if (releasing)
                {
                    maxAttackDb = -1;
                    if (! std::isfinite (diffDb)) diffDb = -1;
                    const double x = .25 * (std::max (-12.0, std::min (0.0, diffDb)) + 12);
                    const double relFrames = kA + x * (kB + x * (kC + x * (kD + x * kE)));
                    envRate = wa_lin (5.0 / relFrames);
                }
                else
                {
                    if (! std::isfinite (diffDb)) diffDb = 1;
                    if (maxAttackDb == -1 || maxAttackDb < diffDb) maxAttackDb = diffDb;
                    const double eff = std::max (.5, maxAttackDb);
                    envRate = 1 - std::pow (.25 / eff, 1.0 / attackFrames);
                }
                scaledDesiredHold = scaledDesired;
            }
            divCount = (divCount + 1) & 31;

            const double x = std::max (std::abs (l), std::abs (r));
            const double atten = x <= .0001 ? 1.0 : saturate (x) / x;
            const double attenDb = std::max (2.0, -wa_db (atten));
            const double satRate = wa_lin (attenDb / satReleaseFrames) - 1;
            detAvg += (atten - detAvg) * (atten > detAvg ? satRate : 1.0);
            detAvg = std::min (1.0, detAvg);

            if (envRate < 1) compGain += (scaledDesiredHold - compGain) * envRate;
            else { compGain *= envRate; compGain = std::min (1.0, compGain); }
            const double warped = std::sin (.5 * juce::MathConstants<double>::pi * compGain);
            const double gain = makeup * warped;

            const int rd = (laW - laD) & laMask;
            const double dl = la[0][(size_t) rd], dr = la[1][(size_t) rd];
            la[0][(size_t) laW] = (float) l; la[1][(size_t) laW] = (float) r;
            laW = (laW + 1) & laMask;
            L[i] = (float) (dl * gain); R[i] = (float) (dr * gain);
        }
        // limiter, 2x oversampled
        float* ch[2] = { L, R };
        juce::dsp::AudioBlock<float> block (ch, 2, (size_t) n);
        auto up = os->processSamplesUp (block);
        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            auto* d = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i) d[i] = limit (d[i]);
        }
        os->processSamplesDown (block);
    }

    static float limit (float x)
    {
        double a = std::abs (x) * .5; if (a > 1) a = 1;          // WaveShaper clamps its input to +-1
        const double k = .45, top = .5;
        const double y = a <= k ? a : k + (top - k) * std::tanh ((a - k) / (top - k));
        return (float) (2 * (x < 0 ? -y : y));
    }

private:
    static double wa_db (double lin) { return 20 * std::log10 (lin); }
    static double wa_lin (double db) { return std::pow (10.0, db / 20); }

    // Chromium DynamicsCompressorKernel static curve
    double kneeCurve (double x, double k) const
    {
        if (x < linThresh) return x;
        return linThresh + (1 - std::exp (-k * (x - linThresh))) / k;
    }
    double saturate (double x) const { return saturate (x, K); }
    double saturate (double x, double k) const
    {
        if (x < kneeThresh) return kneeCurve (x, k);
        return wa_lin (yKneeDb + slope * (wa_db (x) - kneeThreshDb));
    }
    double slopeAt (double x, double k) const
    {
        if (x < linThresh) return 1;
        const double x2 = x * 1.001;
        return (wa_db (kneeCurve (x2, k)) - wa_db (kneeCurve (x, k))) / (wa_db (x2) - wa_db (x));
    }
    void initCurve (double threshDb, double kneeDb, double ratio)
    {
        linThresh = wa_lin (threshDb); slope = 1 / ratio;
        const double x = wa_lin (threshDb + kneeDb);
        double minK = .1, maxK = 10000, k = 5;
        for (int i = 0; i < 15; ++i)
        {
            if (slopeAt (x, k) < slope) maxK = k; else minK = k;
            k = std::sqrt (minK * maxK);
        }
        K = k;
        kneeThreshDb = threshDb + kneeDb; kneeThresh = wa_lin (kneeThreshDb);
        yKneeDb = wa_db (kneeCurve (kneeThresh, K));
        makeup = std::pow (1 / saturate (1.0, K), .6);
    }

    double sr = 48000;
    wa::SetTarget volS;
    double linThresh = 1, slope = 1, K = 5, kneeThresh = 1, kneeThreshDb = 0, yKneeDb = 0, makeup = 1;
    double detAvg = 1, compGain = 1, envRate = 1, maxAttackDb = -1, scaledDesiredHold = 1, attackFrames = 1, satReleaseFrames = 1;
    double kA = 0, kB = 0, kC = 0, kD = 0, kE = 0;
    int divCount = 0;
    std::vector<float> la[2];
    int laMask = 0, laW = 0, laD = 0;
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
};
