#pragma once
// Reverb SHINE (web 4053b28): Shimmer = octave-up pitch shifter on the reverb output, fed back into the reverb input;
// Lush = three slowly drifting delay taps per side on the reverb output. Ports of the web worklets DubShimmer / DubLush.
#include <cmath>
#include <vector>

struct ShimmerShift      // two read heads sweep a 2048-sample window at twice the write speed (one octave up), sin^2 crossfade
{
    static constexpr int W = 2048, N = 8192;
    std::vector<float> buf[2];
    int w = 0, ph = 0;
    double hp[2] {}, hx[2] {}, lp[2] {}, a = 0, b = 0;

    void prepare (double sr)
    {
        for (auto& x : buf) x.assign (N, 0.0f);
        w = ph = 0; hp[0] = hp[1] = hx[0] = hx[1] = lp[0] = lp[1] = 0;
        a = std::exp (-2 * 3.14159265358979323846 * 300 / sr);
        b = std::exp (-2 * 3.14159265358979323846 * 8000 / sr);
    }

    // in: L/R reverb output; out: shifted L/R
    void process (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const float* in[2] = { inL, inR }; float* out[2] = { outL, outR };
        int w0 = w, ph0 = ph;
        for (int c = 0; c < 2; ++c)
        {
            auto& B = buf[c]; int ww = w0, pp = ph0; double h = hp[c], x1 = hx[c], l = lp[c];
            for (int i = 0; i < n; ++i)
            {
                const double v = in[c][i]; h = a * (h + v - x1); x1 = v;      // high-pass 300 Hz: no low build-up in the loop
                B[(size_t) ww] = (float) h;
                double s = 0;
                for (int k = 0; k < 2; ++k)
                {
                    const int p = (pp + k * W / 2) % W; const double d = W - p;
                    double r = ww - d; if (r < 0) r += N;
                    const int r0 = (int) r; const double f = r - r0;
                    const double s0 = B[(size_t) r0], s1 = B[(size_t) ((r0 + 1) % N)];
                    const double g = std::sin (3.14159265358979323846 * p / W);
                    s += (s0 + (s1 - s0) * f) * g * g;
                }
                l = s + (l - s) * b;
                out[c][i] = (float) (std::tanh (l * 1.5) / 1.5);            // soft ceiling, darker top
                ww = (ww + 1) % N; pp = (pp + 1) % W;
            }
            hp[c] = h; hx[c] = x1; lp[c] = l;
            if (c == 1) { w = ww; ph = pp; }
        }
    }
};

struct LushTaps          // three slowly drifting delay taps per side (different on L and R)
{
    static constexpr int N = 8192;       // web 4096 at 48 kHz; room for 96 kHz
    std::vector<float> buf[2];
    int w = 0; double t = 0, sr = 48000;
    static constexpr double taps[2][3][2] = { { { 11, .13 }, { 17, .21 }, { 23, .34 } }, { { 13, .17 }, { 19, .27 }, { 29, .11 } } };

    void prepare (double rate) { sr = rate; for (auto& x : buf) x.assign (N, 0.0f); w = 0; t = 0; }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const float* in[2] = { inL, inR }; float* out[2] = { outL, outR };
        const double dep = .0015 * sr, twoPi = 2 * 3.14159265358979323846;
        int w0 = w;
        for (int c = 0; c < 2; ++c)
        {
            auto& B = buf[c]; int ww = w0;
            for (int i = 0; i < n; ++i)
            {
                B[(size_t) ww] = in[c][i];
                const double tt = (t + i) / sr; double s = 0;
                for (auto& tp : taps[c])
                {
                    const double d = tp[0] * .001 * sr + dep * std::sin (twoPi * tp[1] * tt + tp[0]);
                    double r = ww - d; if (r < 0) r += N;
                    const int r0 = (int) r; const double f = r - r0;
                    const double s0 = B[(size_t) r0], s1 = B[(size_t) ((r0 + 1) % N)];
                    s += s0 + (s1 - s0) * f;
                }
                out[c][i] = (float) (s / 3); ww = (ww + 1) % N;
            }
            if (c == 1) w = ww;
        }
        t += n;
    }
};
