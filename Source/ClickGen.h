#pragma once
// Count-in + metronome (web recClick): a short sine blip, 1500 Hz on the accent, 1000 Hz otherwise; 2 ms exponential attack, decay to silence by 70 ms.
// Mixed AFTER the looper, so it is heard but never recorded.
#include <cmath>
#include <array>
#include <algorithm>

class ClickGen
{
public:
    void prepare (double sampleRate) { sr = sampleRate; for (auto& v : vs) v.on = false; }

    void start (int offset, double freq, double level)
    {
        Voice* slot = nullptr;
        for (auto& v : vs) if (! v.on) { slot = &v; break; }
        if (! slot) slot = &vs[0];
        *slot = { true, offset, 0, freq, level, 0.0 };
    }

    // beats (host ppq) that fall inside [ppq0, ppq0 + n*pps): call start() for each, then process
    template <class F> void forBeats (double ppq0, double pps, int n, double from, double step, F&& f) const
    {
        const double end = ppq0 + n * pps;
        double b = from + std::ceil ((ppq0 - from) / step - 1e-9) * step;
        for (; b < end - 1e-9; b += step) f (b, std::max (0, (int) std::lround ((b - ppq0) / pps)));
    }

    void process (float* L, float* R, int n)
    {
        const int att = (int) (.002 * sr), tot = (int) (.09 * sr), dec = (int) (.068 * sr);
        for (auto& v : vs)
        {
            if (! v.on) continue;
            for (int i = std::max (0, v.delay); i < n; ++i)
            {
                if (v.age >= tot) { v.on = false; break; }
                const double g = v.age < att ? .0001 * std::pow (v.lv / .0001, (double) v.age / att)
                                             : v.lv * std::pow (.0001 / v.lv, std::min (1.0, (double) (v.age - att) / dec));
                v.ph += 2 * 3.141592653589793 * v.f / sr;
                const float s = (float) (std::sin (v.ph) * (v.age >= att + dec ? 0.0 : g));
                L[i] += s; R[i] += s; ++v.age;
            }
            v.delay -= n;
        }
    }

private:
    struct Voice { bool on = false; int delay = 0, age = 0; double f = 1000, lv = .2, ph = 0; };
    std::array<Voice, 12> vs {};
    double sr = 48000;
};
