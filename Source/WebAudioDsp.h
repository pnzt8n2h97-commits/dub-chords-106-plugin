#pragma once
// Small DSP blocks that copy WebAudio behaviour (PORT_MAP "Ground rules").
#include <cmath>

namespace wa
{
constexpr double kPi = 3.14159265358979323846;

inline double qFromDb (double qDb) { return std::pow (10.0, qDb / 20.0); }   // Biquad lowpass/highpass Q is in dB
inline double mtof (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
inline double clampd (double x, double lo, double hi) { return x < lo ? lo : (x > hi ? hi : x); }

// setTargetAtTime: one-pole approach in the linear domain
struct SetTarget
{
    double v = 0, target = 0, c = 1;
    void setTau (double tau, double sr) { c = tau > 0 ? 1.0 - std::exp (-1.0 / (tau * sr)) : 1.0; }
    void snap (double x) { v = target = x; }
    double tick() { v += (target - v) * c; return v; }
};

// RBJ cookbook biquad with the WebAudio parameter conventions
struct RbjBiquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;

    void reset() { x1 = x2 = y1 = y2 = 0; }

    void highpass (double f, double qDb, double sr)
    {
        const double w0 = 2 * kPi * clampd (f, 1.0, sr * 0.4999) / sr, cw = std::cos (w0);
        const double alpha = std::sin (w0) / (2 * qFromDb (qDb));
        const double a0 = 1 + alpha;
        b0 = (1 + cw) / 2 / a0; b1 = -(1 + cw) / a0; b2 = b0;
        a1 = -2 * cw / a0;      a2 = (1 - alpha) / a0;
    }

    void lowpass (double f, double qDb, double sr)
    {
        const double w0 = 2 * kPi * clampd (f, 1.0, sr * 0.4999) / sr, cw = std::cos (w0);
        const double alpha = std::sin (w0) / (2 * qFromDb (qDb));
        const double a0 = 1 + alpha;
        b0 = (1 - cw) / 2 / a0; b1 = (1 - cw) / a0; b2 = b0;
        a1 = -2 * cw / a0;      a2 = (1 - alpha) / a0;
    }

    void lowshelf (double f, double gainDb, double sr)      // slope S = 1
    {
        const double A = std::pow (10.0, gainDb / 40.0), w0 = 2 * kPi * f / sr, cw = std::cos (w0);
        const double alpha = std::sin (w0) / 2 * std::sqrt (2.0), sA = 2 * std::sqrt (A) * alpha;
        const double a0 = (A + 1) + (A - 1) * cw + sA;
        b0 = A * ((A + 1) - (A - 1) * cw + sA) / a0;
        b1 = 2 * A * ((A - 1) - (A + 1) * cw) / a0;
        b2 = A * ((A + 1) - (A - 1) * cw - sA) / a0;
        a1 = -2 * ((A - 1) + (A + 1) * cw) / a0;
        a2 = ((A + 1) + (A - 1) * cw - sA) / a0;
    }

    void highshelf (double f, double gainDb, double sr)     // slope S = 1 (WebAudio highshelf)
    {
        const double A = std::pow (10.0, gainDb / 40.0), w0 = 2 * kPi * f / sr, cw = std::cos (w0);
        const double alpha = std::sin (w0) / 2 * std::sqrt (2.0), sA = 2 * std::sqrt (A) * alpha;
        const double a0 = (A + 1) - (A - 1) * cw + sA;
        b0 = A * ((A + 1) + (A - 1) * cw + sA) / a0;
        b1 = -2 * A * ((A - 1) + (A + 1) * cw) / a0;
        b2 = A * ((A + 1) + (A - 1) * cw - sA) / a0;
        a1 = 2 * ((A - 1) - (A + 1) * cw) / a0;
        a2 = ((A + 1) - (A - 1) * cw - sA) / a0;
    }

    double process (double x)
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

// hp1 in the app: 1-pole bilinear high-pass, IIR b=[b,-b], a=[1,(w-1)/(1+w)]
struct OnePoleHP
{
    double b = 1, a1 = 0, x1 = 0, y1 = 0;
    void set (double fc, double sr)
    {
        const double w = std::tan (kPi * fc / sr);
        b = 1 / (1 + w); a1 = (w - 1) / (1 + w);
    }
    void reset() { x1 = y1 = 0; }
    double process (double x)
    {
        const double y = b * x - b * x1 - a1 * y1;
        x1 = x; y1 = y;
        return y;
    }
};
// StereoPannerNode, equal-power law. Mono input:
inline void panMono (double x, double pan, double& l, double& r)
{
    const double t = (clampd (pan, -1, 1) + 1) * 0.5 * kPi * 0.5;
    l = x * std::cos (t); r = x * std::sin (t);
}
// Stereo input (in place): the far side is folded into the near side
inline void panStereo (double& l, double& r, double pan)
{
    pan = clampd (pan, -1, 1);
    if (pan <= 0)
    {
        const double t = (pan + 1) * kPi * 0.5, gl = std::cos (t), gr = std::sin (t);
        l = l + r * gl; r = r * gr;
    }
    else
    {
        const double t = pan * kPi * 0.5, gl = std::cos (t), gr = std::sin (t);
        r = r + l * gr; l = l * gl;
    }
}

// Triangle LFO like OscillatorNode 'triangle': starts at 0 going up, peak +-1
inline double tri (double ph) { return ph < .25 ? 4 * ph : (ph < .75 ? 2 - 4 * ph : 4 * ph - 4); }
} // namespace wa
