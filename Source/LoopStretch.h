#pragma once
// WSOLA time stretch of a LOOP, anchored on its hits: a C++ port of lpStretch() in the web app (index.html, commit 90a3c35).
// The loop is cut at its hits (onsets). Each hit lands exactly where it belongs at the new tempo and is copied once, untouched;
// between hits, overlapping 45 ms grains are each placed where they line up best with the one before, so the pitch stays.
// A section never reads past the next hit, and sections join with a 3 ms crossfade just before each hit.
// Input and output both wrap round (the loop's join stays seamless). No JUCE, no allocation outside this call; runs on a worker thread.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace loopstretch
{
    // Lin / Rin: N frames. outL / outR: resized to exactly N2 frames. Returns false if aborted.
    inline bool stretch (const float* Lin, const float* Rin, int N, int N2, double sr,
                         std::vector<float>& outL, std::vector<float>& outR, const std::atomic<bool>* abort = nullptr)
    {
        auto wrapN = [N] (long i) { long m = i % N; return (int) (m < 0 ? m + N : m); };
        const int W = 2 * (int) std::lround (sr * .0225), H = W / 2, XF = (int) std::lround (sr * .003), PRE = (int) std::lround (sr * .002), MARGIN = (int) std::lround (sr * .001);
        const int D = 4, DL = (int) std::lround (sr * .006 / D), TOL = (int) std::lround (sr * .0015);
        outL.assign ((size_t) N2, 0.0f); outR.assign ((size_t) N2, 0.0f);
        if (N < 16 || N2 < 16) return true;

        std::vector<float> mono ((size_t) N), dd ((size_t) N);
        for (int i = 0; i < N; ++i) mono[(size_t) i] = Lin[i] + Rin[i];
        for (int i = 0; i < N; ++i) dd[(size_t) i] = mono[(size_t) i] - mono[(size_t) ((i - 1 + N) % N)];
        auto at = [&] (long i) { return mono[(size_t) wrapN (i)]; };

        // hits: 5 ms frames whose energy jumps 6 dB over the 15 ms before, in the signal itself or in its sample-to-sample change, within 30 dB of the loudest frame
        const int FR = std::max (1, (int) std::lround (sr * .005)), F = N / FR;
        std::vector<double> en ((size_t) F, 0.0), ed ((size_t) F, 0.0); double emax = 0, dmax = 0;
        for (int f = 0; f < F; ++f)
        {
            double e = 0, d = 0;
            for (int i = f * FR; i < (f + 1) * FR; ++i) { e += (double) mono[(size_t) i] * mono[(size_t) i]; d += (double) dd[(size_t) i] * dd[(size_t) i]; }
            en[(size_t) f] = e; ed[(size_t) f] = d; emax = std::max (emax, e); dmax = std::max (dmax, d);
        }
        std::vector<long> P; const long GAP = W + 2 * XF;
        auto jump = [&] (const std::vector<double>& a, int f, double mx)
        {
            if (F < 4) return false;
            return a[(size_t) f] > mx * 1e-3 && a[(size_t) f] > 4 * (a[(size_t) ((f - 1 + F) % F)] + a[(size_t) ((f - 2 + F) % F)] + a[(size_t) ((f - 3 + F) % F)]) / 3 + 1e-12
                   && a[(size_t) f] >= a[(size_t) ((f + 1) % F)] * .5;
        };
        for (int f = 0; f < F; ++f)
        {
            if (jump (en, f, emax) || jump (ed, f, dmax))
            {
                float pk = 0; for (int i = f * FR; i < (f + 1) * FR; ++i) pk = std::max (pk, std::abs (dd[(size_t) i]));
                long p = (long) f * FR;
                for (long i = (long) f * FR - FR; i < (long) (f + 1) * FR; ++i) if (std::abs (dd[(size_t) wrapN (i)]) >= .3f * pk) { p = i; break; }
                p -= PRE;
                if (P.empty() || p - P.back() >= GAP) P.push_back (p);
            }
        }
        if (P.size() > 1 && P[0] + N - P.back() < GAP) P.pop_back();
        if (P.empty()) P.push_back (0);
        for (auto& p : P) p = wrapN (p);
        std::sort (P.begin(), P.end());

        const double r = (double) N2 / (double) N;
        std::vector<long> O; for (long p : P) O.push_back ((long) std::llround ((double) p * r));
        std::vector<float> win ((size_t) W); for (int i = 0; i < W; ++i) win[(size_t) i] = (float) (.5 - .5 * std::cos (2 * 3.14159265358979323846 * i / W));
        auto wrapN2 = [N2] (long i) { long m = i % N2; return (int) (m < 0 ? m + N2 : m); };

        std::vector<float> sL, sR, nrm;
        for (size_t j = 0; j < P.size(); ++j)
        {
            if (abort && abort->load()) return false;
            const long Pa = P[j], Pb = j + 1 < P.size() ? P[j + 1] : P[0] + N, Oa = O[j], Ob = j + 1 < O.size() ? O[j + 1] : O[0] + N2;
            const long Lseg = Ob - Oa + XF;
            if (Lseg <= XF || Ob - Oa <= 0) continue;
            const double rho = (double) (Pb - Pa) / (double) (Ob - Oa); const long lim = Pb - MARGIN;
            sL.assign ((size_t) (Lseg + W), 0.0f); sR.assign ((size_t) (Lseg + W), 0.0f); nrm.assign ((size_t) (Lseg + W), 0.0f);
            auto put = [&] (long q, long u, bool first)
            {
                for (int i = 0; i < W && u + i < Lseg + W; ++i)
                {
                    const float w = first && i < H ? 1.0f : win[(size_t) i]; const int k = wrapN (q + i);
                    sL[(size_t) (u + i)] += Lin[k] * w; sR[(size_t) (u + i)] += Rin[k] * w; nrm[(size_t) (u + i)] += w;
                }
            };
            auto ideal = [&] (long u) -> double { return u < XF ? (double) (Pa - XF + u) : (double) Pa + (double) (u - XF) * rho; };
            long q = Pa - XF; put (q, 0, true);
            for (long u = H; u < Lseg; u += H)
            {
                if (abort && (u & 0xFFFF) < H && abort->load()) return false;
                const long c = q + H, a = (long) std::llround (ideal (u)), hi = lim - std::min<long> (W, Lseg - u);
                long nq;
                if (std::labs (c - a) <= TOL && c <= hi) nq = c;
                else
                {
                    long lo2 = a - (long) DL * D, hi2 = std::min (a + (long) DL * D, hi);
                    if (hi2 < lo2) { hi2 = hi; lo2 = hi - 2L * DL * D; }
                    double best = -1e300; long bq = hi2;
                    for (long s = lo2; s <= hi2; s += D)
                    {
                        double x = 0, e = 1e-9; for (int i = 0; i < H; i += D) { const double v = at (s + i); x += at (c + i) * v; e += v * v; }
                        const double v = x / std::sqrt (e); if (v > best) { best = v; bq = s; }
                    }
                    double bf = -1e300; nq = bq;
                    for (long s = std::max (lo2, bq - D); s <= std::min (hi2, bq + D); ++s)
                    {
                        double x = 0, e = 1e-9; for (int i = 0; i < H; i += 2) { const double v = at (s + i); x += at (c + i) * v; e += v * v; }
                        const double v = x / std::sqrt (e); if (v > bf) { bf = v; nq = s; }
                    }
                }
                q = nq; put (q, u, false);
            }
            for (long u = 0; u < Lseg; ++u)
            {
                const float g = nrm[(size_t) u] > 1e-3f ? 1.0f / nrm[(size_t) u] : 0.0f;
                float f = 1.0f;
                if (u < XF) f = (float) (.5 - .5 * std::cos (3.14159265358979323846 * (double) u / XF));
                else if (u >= Lseg - XF) f = (float) (.5 + .5 * std::cos (3.14159265358979323846 * (double) (u - (Lseg - XF)) / XF));
                const int o = wrapN2 (Oa - XF + u);
                outL[(size_t) o] += sL[(size_t) u] * g * f; outR[(size_t) o] += sR[(size_t) u] * g * f;
            }
        }
        return true;
    }
}
