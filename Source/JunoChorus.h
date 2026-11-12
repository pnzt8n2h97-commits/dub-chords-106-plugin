#pragma once
// DC high-pass 20 Hz + Juno chorus I / II / I+II (index.html L1808, buildChorus/updChorus L1850-1881).
// Mono in, stereo out: dry (gain 1, centre) + the three engines' wet pairs. All LFOs run all the time,
// the mode only fades each engine's wet gain.
#include "WebAudioDsp.h"
#include <vector>

class JunoChorus
{
public:
    void prepare (double sampleRate, int mode, float mix, float depth, float rate)
    {
        sr = sampleRate;
        dc.highpass (20, .707, sr); dc.reset();
        lp.lowpass (7500, .6, sr);  lp.reset();
        int size = 1; while (size < (int) (sr * .05) + 4) size <<= 1;
        buf.assign ((size_t) size, 0.0f); mask = size - 1; w = 0;
        for (int e = 0; e < 3; ++e)
        {
            eng[e].ph = 0;
            eng[e].gain.setTau (.001, sr);      // updChorus(true): instant
            eng[e].rate.setTau (.05, sr);
            eng[e].depth.setTau (.05, sr);
        }
        set (mode, mix, depth, rate);
        for (auto& e : eng) { e.gain.snap (e.gain.target); e.rate.snap (e.rate.target); e.depth.snap (e.depth.target); e.gain.setTau (.03, sr); }
    }

    // mode: 0 Off, 1 I, 2 II, 3 I+II
    void set (int mode, float mix, float depth, float rate)
    {
        for (int e = 0; e < 3; ++e)
        {
            eng[e].gain.target  = (mode == e + 1) ? mix * (e == 2 ? .7 : 1.0) : 0.0;
            eng[e].rate.target  = kEng[e].rate * rate;
            eng[e].depth.target = kEng[e].depth * depth;
        }
    }

    void process (const float* in, float* outL, float* outR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double x = dc.process (in[i]);
            buf[(size_t) w] = (float) lp.process (x);
            double l = x, r = x;                       // dry, gain 1, mono up-mixed to both sides
            for (int e = 0; e < 3; ++e)
            {
                auto& E = eng[e];
                const double g = E.gain.tick(), rt = E.rate.tick(), dp = E.depth.tick();
                const double lfo = wa::tri (E.ph);
                E.ph += rt / sr; E.ph -= std::floor (E.ph);
                if (g == 0.0) continue;
                const double a = read ((kEng[e].base + dp * lfo) * sr);
                const double b = read ((kEng[e].base - dp * lfo) * sr);
                double al, ar, bl, br;
                wa::panMono (a, -kEng[e].pan, al, ar);
                wa::panMono (b,  kEng[e].pan, bl, br);
                l += g * (al + bl); r += g * (ar + br);
            }
            outL[i] = (float) l; outR[i] = (float) r;
            w = (w + 1) & mask;
        }
    }

private:
    struct EngDef { double rate, base, depth, pan; };
    static constexpr EngDef kEng[3] = { { .513, .003505, .001845, .95 },
                                        { .863, .003505, .001845, .95 },
                                        { 9.75, .0035,   .0002,   0 } };
    struct Eng { double ph = 0; wa::SetTarget gain, rate, depth; };

    double read (double d) const      // linear-interpolated read, d samples behind the write head
    {
        double rp = (double) w - d;
        while (rp < 0) rp += (double) (mask + 1);
        const int i0 = (int) rp; const double f = rp - i0;
        const float a = buf[(size_t) (i0 & mask)], b = buf[(size_t) ((i0 + 1) & mask)];
        return a + (b - a) * f;
    }

    double sr = 48000;
    wa::RbjBiquad dc, lp;
    std::vector<float> buf;
    int mask = 0, w = 0;
    Eng eng[3];
};
