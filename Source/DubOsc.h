#pragma once
// One band-limited oscillator with WebAudio phase conventions (all waves start at 0, rising, like
// OscillatorNode). Square = Juno pulse made as saw(t) - saw(t - width*period) (makeVoice L2191-2199).
#include <cmath>
#include <algorithm>

// Chromium normalises its band-limited saw / square tables to peak 1 after Gibbs overshoot (1.179 for a step of 2): x 0.848 (step 6 measurement: -1.4 dB)
constexpr double kBandLimitScale = 1.0 / 1.17898;

enum class Wave { Saw = 0, Square = 1, Tri = 2, Sine = 3 };

namespace osc
{
inline double frac (double x) { return x - std::floor (x); }

inline double polyBlep (double t, double dt)          // residual of a -2 step at t = 0
{
    if (t < dt)      { const double x = t / dt;         return x + x - x * x - 1.0; }
    if (t > 1 - dt)  { const double x = (t - 1.0) / dt; return x * x + x + x + 1.0; }
    return 0.0;
}

inline double polyBlamp (double t, double dt)         // residual of a +1/sample slope change at t = 0
{
    if (t < dt)      { const double x = 1.0 - t / dt;         return x * x * x / 6.0; }
    if (t > 1 - dt)  { const double x = 1.0 - (1.0 - t) / dt; return x * x * x / 6.0; }
    return 0.0;
}

// WebAudio sawtooth at phase p (0 at p = 0, wrap at p = .5)
inline double saw (double p, double dt)
{
    const double t = frac (p + 0.5);
    return 2.0 * t - 1.0 - polyBlep (t, dt);
}

inline double square (double p, double dt)           // real square (sub osc): +1 first half
{
    double v = p < 0.5 ? 1.0 : -1.0;
    return v + polyBlep (p, dt) - polyBlep (frac (p + 0.5), dt);
}

inline double triangle (double p, double dt)         // 0 rising at p = 0, corners at p = .25 / .75
{
    const double q = frac (p + 0.25);
    double v = q < 0.5 ? 4.0 * q - 1.0 : 3.0 - 4.0 * q;
    return v + 8.0 * dt * (polyBlamp (q, dt) - polyBlamp (frac (q + 0.5), dt));
}
} // namespace osc

struct DubOsc
{
    Wave wave = Wave::Saw;
    double p = 0;         // phase 0..1
    double run = 0;       // phase travelled since start: the delayed saw is silent for its first `width` (delay line starts empty)

    void start (Wave w) { wave = w; p = 0; run = 0; }

    // inc = f / sr, width = pulse width as a fraction of the period
    double tick (double inc, double width)
    {
        double y;
        const double dt = std::max (std::abs (inc), 1e-9);    // poly-mod FM can drive inc negative (WebAudio then runs the wave backwards)
        switch (wave)
        {
            case Wave::Saw:    y = osc::saw (p, dt); break;
            case Wave::Square:
                y = osc::saw (p, dt);
                if (run >= width) y -= osc::saw (osc::frac (p - width), dt);
                break;
            case Wave::Tri:    y = osc::triangle (p, dt); break;
            default:           y = std::sin (2.0 * 3.14159265358979323846 * p); break;
        }
        p += inc; if (p >= 1.0 || p < 0.0) p -= std::floor (p);
        if (run < 4.0) run += dt;
        return wave == Wave::Saw || wave == Wave::Square ? y * kBandLimitScale : y;
    }
};

struct SubOsc        // sub: real WebAudio square / sine / triangle
{
    int wave = 0;    // 0 square, 1 sine, 2 triangle (subW order)
    double p = 0;
    void start (int w) { wave = w; p = 0; }
    double tick (double inc)
    {
        double y = wave == 0 ? osc::square (p, inc) * kBandLimitScale
                 : wave == 1 ? std::sin (2.0 * 3.14159265358979323846 * p)
                             : osc::triangle (p, inc);
        p += inc; if (p >= 1.0) p -= std::floor (p);
        return y;
    }
};
