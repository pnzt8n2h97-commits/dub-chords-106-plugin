#pragma once
// Envelopes with the exact WebAudio segment shapes of makeVoice (L2150-2164) and release/kill (L2239-2253).
#include <algorithm>
#include <cmath>

// Cutoff in Hz relative to VREF: exponential ramp base -> peak, then setTarget to sus; release setTarget back to base.
struct FilterEnv
{
    enum Stage { Attack, Decay, Release };
    Stage stage = Attack;
    double v = 1000, base = 1000, peak = 1000, sus = 1000, step = 1, c = 1;
    long n = 0;

    void start (double b, double pk, double s, double fA, double fD, double sr)
    {
        base = b; peak = pk; sus = s; v = base;
        n = std::max (1L, (long) std::lround (std::max (fA, 0.002) * sr));
        step = std::pow (peak / base, 1.0 / (double) n);
        c = 1.0 - std::exp (-1.0 / (std::max (fD, 0.01) / 3.0 * sr));
        stage = Attack;
    }

    void release (double fR, double sr)       // hold the current value, then setTarget(base, fR/3)
    {
        stage = Release;
        c = 1.0 - std::exp (-1.0 / (std::max (fR, 0.01) / 3.0 * sr));
    }

    double tick()       // returns the value at this sample, then advances
    {
        const double out = v;
        switch (stage)
        {
            case Attack:  if (--n <= 0) { v = peak; stage = Decay; } else v *= step; break;
            case Decay:   v += (sus - v) * c; break;
            case Release: v += (base - v) * c; break;
        }
        return out;
    }
};

// Amp: Env = linear 0 -> peak, setTarget peak*aS; Gate = linear 0 -> peak over 4 ms.
struct AmpEnv
{
    enum Stage { Attack, Decay, Hold, Release };
    Stage stage = Attack;
    double v = 0, peak = 0.55, target = 0, inc = 0, c = 1;
    long n = 0;

    void start (double pk, double aA, double aD, double aS, bool gate, double sr)
    {
        peak = pk; v = 0; stage = Attack;
        const double a = gate ? 0.004 : std::max (aA, 0.002);
        n = std::max (1L, (long) std::lround (a * sr));
        inc = peak / (double) n;
        if (gate) target = peak;
        else
        {
            target = peak * aS;
            c = 1.0 - std::exp (-1.0 / (std::max (aD, 0.01) / 3.0 * sr));
        }
        gateMode = gate;
    }

    void releaseTau (double tau, double sr)       // hold current value, setTarget(0, tau)
    {
        stage = Release; target = 0;
        c = 1.0 - std::exp (-1.0 / (tau * sr));
    }

    double tick()
    {
        const double out = v;
        switch (stage)
        {
            case Attack:
                if (--n <= 0) { v = peak; stage = gateMode ? Hold : Decay; } else v += inc;
                break;
            case Decay:
            case Release: v += (target - v) * c; break;
            case Hold: break;
        }
        return out;
    }

    bool gateMode = false;
};
