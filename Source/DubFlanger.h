#pragma once
// Phaser / flanger: the app's AudioWorklet (index.html FL_SRC L2047-2087) line for line, plus the
// dry/wet gains of updFlanger (L2105-2114). Stereo in place. The caller supplies the sweep phase
// (host PPQ when synced and playing, else free-running), which replaces the app's beatAnchor.
#include "WebAudioDsp.h"
#include <vector>
#include <algorithm>

class DubFlanger
{
public:
    void prepare (double sampleRate, float mix)
    {
        sr = sampleRate;
        N = (int) std::ceil (sr * .02);
        b[0].assign ((size_t) N, 0.0f); b[1].assign ((size_t) N, 0.0f);
        clearState();
        dry.setTau (.03, sr); wet.setTau (.03, sr);
        mixNow = mix; on = mix > .001f;
        const double e = std::sqrt ((double) mix);
        dry.snap (on ? 1 - .5 * e : 1); wet.snap (on ? .5 * e : 0);
        running = on;
    }

    // mode: 0 Phaser, 1 Flanger
    void set (int mode, float depth, float fb, float mix)
    {
        phaser = mode == 0; dep = depth; fbk = fb; mixNow = mix;
        const bool nowOn = mix > .001f;
        if (nowOn && ! running) clearState();       // worklet: buffers cleared when it is switched on
        if (nowOn) running = true;
        on = nowOn;
        const double e = std::sqrt ((double) mix);
        dry.target = on ? 1 - .5 * e : 1;
        wet.target = on ? .5 * e : 0;
    }

    // ph0 = sweep phase (cycles) at sample 0, phInc = cycles per sample
    void process (float* L, float* R, int n, double ph0, double phInc)
    {
        if (! running)
        {
            for (int s = 0; s < n; ++s) { const double d = dry.tick(); wet.tick(); L[s] = (float) (L[s] * d); R[s] = (float) (R[s] * d); }
            return;
        }
        const double minD = .0003 * sr, span = (.0005 + .0045 * dep) * sr, fb = fbk;
        const double fLo = 200, oct = 1 + 3.5 * dep, k = wa::kPi / sr, fbp = fb * .85;
        for (int s = 0; s < n; ++s)
        {
            double ph = ph0 + s * phInc; ph -= std::floor (ph);
            const double in[2] = { L[s], R[s] };
            double out[2];
            if (phaser)
            {
                if ((count & 15) == 0)
                    for (int c = 0; c < 2; ++c)
                    {
                        double p = ph + (c ? .12 : 0); p -= std::floor (p);
                        const double sw = .5 - .5 * std::cos (2 * wa::kPi * p);
                        const double t = std::tan (k * fLo * std::pow (2.0, oct * sw));
                        a[c] = (t - 1) / (t + 1);
                    }
                for (int c = 0; c < 2; ++c)
                {
                    const double ac = a[c]; float* st = ap[c];
                    double v = in[c] + fbp * last[c]; v = v > 1.5 ? 1.5 : (v < -1.5 ? -1.5 : v);
                    for (int j = 0; j < 6; ++j)
                    {
                        const double y = ac * v + st[2 * j] - ac * st[2 * j + 1];
                        st[2 * j] = (float) v; st[2 * j + 1] = (float) y; v = y;
                    }
                    last[c] = (float) v; out[c] = (float) v;
                }
            }
            else
            {
                for (int c = 0; c < 2; ++c)
                {
                    double p = ph + (c ? .12 : 0); p -= std::floor (p);
                    const double sw = .5 - .5 * std::cos (2 * wa::kPi * p);
                    double rp = w - (minD + span * sw); if (rp < 0) rp += N;
                    const int i = (int) rp; const double f = rp - i;
                    auto& bc = b[c];
                    const float y = (float) (bc[(size_t) i] + (bc[(size_t) ((i + 1) % N)] - bc[(size_t) i]) * f);
                    const double v = in[c] + fb * y;
                    bc[(size_t) w] = (float) (v > 1.5 ? 1.5 : (v < -1.5 ? -1.5 : v));
                    out[c] = y;
                }
                w = w + 1 < N ? w + 1 : 0;
            }
            ++count;
            const double d = dry.tick(), g = wet.tick();
            L[s] = (float) (in[0] * d + out[0] * g);
            R[s] = (float) (in[1] * d + out[1] * g);
        }
        if (! on && wet.v < 1e-6) running = false;   // wet faded out: the worklet rests
    }

private:
    void clearState()
    {
        std::fill (b[0].begin(), b[0].end(), 0.0f); std::fill (b[1].begin(), b[1].end(), 0.0f);
        std::fill (std::begin (ap[0]), std::end (ap[0]), 0.0f); std::fill (std::begin (ap[1]), std::end (ap[1]), 0.0f);
        last[0] = last[1] = 0; a[0] = a[1] = 0; w = 0; count = 0;
    }

    double sr = 48000;
    int N = 960, w = 0;
    unsigned count = 0;
    std::vector<float> b[2];
    float ap[2][12] {};
    float last[2] {};
    double a[2] {};
    bool phaser = true, on = false, running = false;
    float dep = .8f, fbk = .45f, mixNow = 0;
    wa::SetTarget dry, wet;
};
