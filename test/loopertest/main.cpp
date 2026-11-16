// Offline test of HostLooper's tempo follow (time stretch): record a 1-bar loop at 120 BPM, drop the host tempo to 100, let the worker stretch,
// then check the loop plays in time (kick on every beat) and at the same pitch (tone stays 220 Hz, not 183 Hz).
#include <juce_core/juce_core.h>
#include "../../Source/HostLooper.h"
#include "../../Source/ClickGen.h"
#include <cstdio>
#include <random>
using namespace juce;
static const double SR = 48000; static const int BLK = 512;

static double inStart = 0;
static void gen (float* L, float* R, int n, double ppq0, double bpm)    // the "instrument": 220 Hz tone + a 80 Hz kick on every beat
{
    for (int i = 0; i < n; ++i)
    {
        const double beats = ppq0 + i * bpm / 60.0 / SR - inStart, t = (beats - std::floor (beats)) * 60.0 / bpm, ts = beats * 60.0 / bpm;
        const float v = (float) (0.2 * std::sin (2 * MathConstants<double>::pi * 220 * ts) + 0.8 * std::exp (-t * 30) * std::sin (2 * MathConstants<double>::pi * 80 * t));
        L[i] = R[i] = (beats >= 0 && beats < 4.0) ? v : 0.0f;      // the music stops after the loop (the real plugin folds the tail only when no new notes start)
    }
}
int main()
{
    {   // ClickGen: 4 count-in clicks at 120 BPM, 1 beat = 24000 samples; click lands on the right sample, peak = level, silent after 90 ms
        ClickGen c; c.prepare (SR); std::vector<float> a (48000, 0.0f), b (48000, 0.0f);
        c.start (1000, 1500, .22); c.process (a.data(), b.data(), 24000); c.start (0, 1000, .22); c.process (a.data() + 24000, b.data() + 24000, 24000);
        auto firstAbove = [&] (int from) { for (int i = from; i < 48000; ++i) if (std::abs (a[(size_t) i]) > .01f) return i; return -1; };
        float pk = 0; for (int i = 1000; i < 1000 + 4500; ++i) pk = std::max (pk, std::abs (a[(size_t) i]));
        float late = 0; for (int i = 1000 + 4500; i < 24000; ++i) late = std::max (late, std::abs (a[(size_t) i]));
        const int f1 = firstAbove (0), f2 = firstAbove (24000);
        printf ("click test: first at %d (expect ~1000+), second at %d (expect ~24000+), peak %.3f (expect ~.22), after 94 ms %.5f  %s\n", f1, f2, pk, late,
                (f1 >= 1000 && f1 < 1200 && f2 >= 24000 && f2 < 24200 && pk > .15 && pk < .25 && late < 1e-4) ? "PASS" : "FAIL");
    }

    HostLooper lp; lp.prepare (SR);
    double ppq = 0, bpm = 120; std::vector<float> L (BLK), R (BLK);
    auto run = [&] (double sec, bool input, std::vector<float>* rec = nullptr)
    {
        for (int a = 0; a < (int) (sec * SR); a += BLK)
        {
            if (input) gen (L.data(), R.data(), BLK, ppq, bpm); else { std::fill (L.begin(), L.end(), 0.0f); std::fill (R.begin(), R.end(), 0.0f); }
            lp.process (L.data(), R.data(), BLK, ppq, bpm, 4.0, true);
            if (rec) rec->insert (rec->end(), L.begin(), L.end());
            ppq += BLK / SR * bpm / 60.0;
        }
    };
    lp.process (L.data(), R.data(), 1, 0, bpm, 4.0, true);                  // publish the host's tempo
    if (! lp.request (1, false)) { printf ("FAIL: request refused\n"); return 1; }
    inStart = 8;                                                            // a full count-in (>= 4.1 beats) first: recording starts at beat 8
    run (6.1, true);
    run (0.0, true);
    printf ("recorded: state %d layers %d\n", lp.state.load(), lp.count.load());
    if (lp.count.load() != 1) { printf ("FAIL: no layer\n"); return 1; }

    auto analyse = [&] (const char* label, double tempo, double expectHz)
    {
        const double p0 = ppq; std::vector<float> y; run (4 * 60.0 / tempo * 3, false, &y);          // three bars of the loop alone; y[0] is at host beat p0
        const double spb = 60.0 / tempo * SR; const int b0 = (int) std::ceil (p0) + 4;               // use whole beats from the second bar on
        printf ("  %s: kick offsets (ms):", label);
        double worst = 0;
        for (int k = b0; k < b0 + 4; ++k) { const int s = (int) ((k - p0) * spb); int f = -99999; for (int i = s - 2880; i < s + 2880 && i + 1 < (int) y.size(); ++i) if (std::abs (y[(size_t) i]) > 0.3f) { f = i; break; } const double ms = (f - s) * 1000.0 / SR; printf (" %.1f", ms); worst = std::max (worst, std::abs (ms)); }
        const int a = (int) ((b0 - p0) * spb + 0.55 * spb), b = (int) ((b0 - p0) * spb + 0.95 * spb); int zc = 0; for (int i = a + 1; i < b; ++i) if (y[(size_t) i - 1] <= 0 && y[(size_t) i] > 0) ++zc;
        const double hz = zc / ((b - a) / SR);
        printf ("\n  %s: tone %.1f Hz (expected %.0f)  worst kick offset %.1f ms  %s\n", label, hz, expectHz, worst, (std::abs (hz - expectHz) < 12 && worst < 8) ? "PASS" : "FAIL");
    };
    analyse ("at recorded tempo 120", 120, 220);
    bpm = 100;                                                              // tempo change: right after it the loop is varispeed
    { std::vector<float> y; run (0.6, false, &y); }
    for (int w = 0; w < 6; ++w) { Thread::sleep (300); run (0.2, false); }  // real time for the worker (0.5 s settle + stretch)
    analyse ("after stretch to 100", 100, 220);
    bpm = 120;
    for (int w = 0; w < 6; ++w) { Thread::sleep (300); run (0.2, false); }
    analyse ("back to 120 (original)", 120, 220);
    bpm = 140;
    for (int w = 0; w < 6; ++w) { Thread::sleep (300); run (0.2, false); }
    analyse ("stretched to 140", 140, 220);

    // a second layer recorded at a different host tempo than the first (100 vs 120)
    bpm = 100;
    for (int w = 0; w < 6; ++w) { Thread::sleep (300); run (0.2, false); }
    inStart = std::ceil ((ppq + 4.1) / 4) * 4;
    if (! lp.request (1, true)) { printf ("FAIL: layer request refused\n"); return 1; }
    for (int i = 0; i < 40 && lp.state.load() != HostLooper::Idle; ++i) run (0.5, true);
    printf ("layer 2 recorded at 100 BPM: state %d layers %d\n", lp.state.load(), lp.count.load());
    inStart = -1000;
    for (int w = 0; w < 6; ++w) { Thread::sleep (300); run (0.2, false); }
    analyse ("2 layers at 100", 100, 220);
    bpm = 120;
    for (int w = 0; w < 8; ++w) { Thread::sleep (300); run (0.2, false); }
    analyse ("2 layers at 120", 120, 220);
    
    // ---- stress: 8 bars of noisy pad + hats, host tempo DRAGGED from 120 to 90 in 0.5 BPM steps, GarageBand-style 64-sample chunks ----
    {
        HostLooper h; h.prepare (SR); double pq = 0, bp = 120; std::vector<float> a (64), b (64); std::mt19937 rng (3); std::normal_distribution<float> nd (0, 1);
        auto blk = [&] (bool input, double& rmsOut, bool& bad)
        {
            for (int i = 0; i < 64; ++i) { const double t = (pq + i * bp / 60.0 / SR) * 60.0 / bp, f = std::fmod (t, 0.25); a[i] = b[i] = input ? (float) (0.2 * std::sin (6.28318 * 110 * t) + 0.3 * std::exp (-f * 40) * nd (rng)) : 0.0f; }
            h.process (a.data(), b.data(), 64, pq, bp, 4.0, true); pq += 64 / SR * bp / 60.0;
            double e = 0; for (int i = 0; i < 64; ++i) { if (! std::isfinite (a[i])) bad = true; e += a[i] * a[i]; } rmsOut += e;
        };
        double r = 0; bool bad = false;
        h.process (a.data(), b.data(), 1, 0, bp, 4.0, true);
        h.request (8, false);
        for (int i = 0; i < (int) (8 * 2.0 * SR / 64) + (int) (1.2 * SR / 64) + 50; ++i) blk (true, r, bad);
        printf ("stress: recorded state %d layers %d\n", h.state.load(), h.count.load());
        h.request (8, true); pq = std::ceil (pq / 32) * 32;
        for (int i = 0; i < 40 * 750 && h.state.load() != HostLooper::Idle; ++i) blk (true, r, bad);
        printf ("stress: layer 2 state %d layers %d\n", h.state.load(), h.count.load());
        for (int step = 0; step <= 60; ++step)                              // drag: 0.5 BPM every 33 ms of audio
        {
            bp = 120 - step * 0.5; double e = 0; for (int i = 0; i < (int) (0.033 * SR / 64); ++i) blk (false, e, bad);
            Thread::sleep (33);
        }
        for (int sec = 0; sec < 6; ++sec)
        {
            double e = 0; for (int i = 0; i < (int) (SR / 64); ++i) blk (false, e, bad);
            Thread::sleep (700);
            printf ("stress: t+%ds  loop rms %.1f dB  %s\n", sec, 10 * std::log10 (e / SR + 1e-15), bad ? "NaN/Inf!" : "ok");
        }
    }
    return 0;
}
