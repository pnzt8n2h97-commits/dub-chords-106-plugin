// Offline test of HostLooper's tempo follow (time stretch): record a 1-bar loop at 120 BPM, drop the host tempo to 100, let the worker stretch,
// then check the loop plays in time (kick on every beat) and at the same pitch (tone stays 220 Hz, not 183 Hz).
#include <juce_core/juce_core.h>
#include "../../Source/HostLooper.h"
#include "../../Source/ClickGen.h"
#include "../../Source/UpdateCheck.h"
#include <cstdio>
#include <random>
#include <functional>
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
    {   // UpdateCheck::isNewer: only a real higher version shows the link
        using UpdateCheck::isNewer;
        const bool ok = isNewer ("0.2.0", "0.1.0") && isNewer ("0.1.1\n", "0.1.0") && isNewer ("1.0", "0.9.9") && ! isNewer ("0.1.0", "0.1.0")
                     && ! isNewer ("0.0.9", "0.1.0") && ! isNewer ("", "0.1.0") && ! isNewer ("<!DOCTYPE html>", "0.1.0") && ! isNewer ("0.1", "0.1.0");
        std::printf ("UpdateCheck isNewer: %s\n", ok ? "PASS" : "FAIL"); if (! ok) return 1;
    }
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
    {   // mixer waveform (4 Dec): 200 peaks of the recorded layer, none for a missing one; the playhead moves through 0..1 while the loop plays
        run (1.0, false); const auto w = lp.wave (0), none = lp.wave (5); const float ph1 = lp.playPos.load(); run (0.25, false); const float ph2 = lp.playPos.load();
        float mx = 0, mn = 1; for (float v : w) { mx = std::max (mx, v); mn = std::min (mn, v); } float z = 0; for (float v : none) z = std::max (z, v);
        const bool ok = w.size() == 200 && mx > .3f && mx <= 1.0f && mn < mx && z == 0 && ph1 >= 0 && ph1 < 1 && ph2 >= 0 && ph2 < 1 && std::abs (ph2 - ph1) > .01f;
        printf ("waveform: %zu peaks, max %.2f min %.2f, missing layer %.0f, playhead %.3f -> %.3f  %s\n", w.size(), mx, mn, z, ph1, ph2, ok ? "PASS" : "FAIL"); if (! ok) return 1;
    }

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

    // ---- host cycle (18 Nov, owner: a layer came out "mid measure" in GarageBand) ----
    // The host jumps back at the cycle end like GarageBand. Loop 1 = a kick on every downbeat; the layer = a click 1.5 beats into every bar
    // (played in time with the host position). Afterwards the loop alone must have hits ONLY at bar positions 0 and 1.5, in every bar.
    auto cycleTest = [&] (const char* name, double c0, double c1, int loopBars, bool cycleForLoop1, double fOrg, double fLen, bool playCycle) -> bool
    {
        HostLooper h; h.prepare (SR); double pq = 0; const double bp = 120, pps = bp / 60.0 / SR; std::vector<float> a (BLK), b (BLK);
        bool cycOn = cycleForLoop1; int mode = 1;                       // 1 = downbeat kicks, 2 = clicks at 1.5, 0 = silence
        std::vector<double> yb;                                         // host beat of every played-back sample
        auto blk = [&] (std::vector<float>* out)
        {
            for (int i = 0; i < BLK; ++i)
            {
                double bt = pq + i * pps; if (cycOn && bt >= c1) bt -= (c1 - c0);
                double inBar = std::fmod (bt - fOrg, fLen); if (inBar < 0) inBar += fLen;      // position in the pattern frame
                if (out) yb.push_back (bt);
                float v = 0;
                if (mode == 1 && inBar < 0.25) v = (float) (0.8 * std::exp (-inBar * 0.5 * 30) * std::sin (6.28318 * 80 * inBar * 0.5));
                if (mode == 2 && inBar >= 1.5 && inBar < 1.75) { const double t = (inBar - 1.5) * 0.5; v = (float) (0.8 * std::exp (-t * 30) * std::sin (6.28318 * 300 * t)); }
                a[i] = b[i] = v;
            }
            h.process (a.data(), b.data(), BLK, pq, bp, 4.0, true, cycOn, c0, c1);
            if (out) out->insert (out->end(), a.begin(), a.end());
            pq += BLK * pps; if (cycOn && pq >= c1 - 1e-9) pq -= (c1 - c0);
        };
        pq = c0 + 1.0;                                                  // start inside the cycle, off the bar line
        h.process (a.data(), b.data(), 1, pq, bp, 4.0, true, cycOn, c0, c1);
        if (! h.request (loopBars, false)) { printf ("%s: FAIL request\n", name); return false; }
        for (int i = 0; i < 4000 && h.state.load() != HostLooper::Idle; ++i) blk (nullptr);
        const bool okLen = h.count.load() == 1;
        cycOn = true; mode = 2;                                          // cycle on (for test B it is turned on only now)
        if (! h.request (loopBars, true)) { printf ("%s: FAIL layer request\n", name); return false; }
        for (int i = 0; i < 8000 && h.state.load() != HostLooper::Idle; ++i) blk (nullptr);
        const bool okLayer = h.count.load() == 2;
        mode = 0; cycOn = playCycle; pq = playCycle ? c0 : 64.0;        // play the loop alone (with the cycle on, like listening in GarageBand)
        std::vector<float> y; for (int i = 0; i < (int) (8 * 4 * 0.5 * SR / BLK); ++i) blk (&y);
        // hits: an envelope above 0.3; record where (in beats, mod 4) each one starts
        int good = 0, bad = 0; double worstMs = 0; bool armed = true;
        for (size_t i = 0; i < y.size(); ++i)
        {
            const float v = std::abs (y[i]);
            if (armed && v > 0.3f)
            {
                double inBar = std::fmod (yb[i] - fOrg, fLen); if (inBar < 0) inBar += fLen;
                const double d0 = std::min (inBar, fLen - inBar), d15 = std::abs (inBar - 1.5), d = std::min (d0, d15) * 500.0;     // ms at 120 BPM
                if (d < 10) ++good; else ++bad; worstMs = std::max (worstMs, d < 10 ? d : 0.0); armed = false;
                if (d >= 10 && bad < 4) printf ("    stray hit at bar position %.3f beats\n", inBar);
            }
            if (! armed && v < 0.05f) { bool quiet = true; for (size_t k = i; k < std::min (y.size(), i + 2000); ++k) if (std::abs (y[k]) > 0.05f) { quiet = false; break; } if (quiet) armed = true; }
        }
        const bool ok = okLen && okLayer && bad == 0 && good >= 4;
        printf ("%s: layers %d, loop %s, hits in place %d, stray %d, worst %.1f ms  %s\n", name, h.count.load(), okLen ? "ok" : "MISSING", good, bad, worstMs, ok ? "PASS" : "FAIL");
        return ok;
    };
    bool allCyc = true;
    allCyc &= cycleTest ("cycle A: 3-bar cycle from bar 3, LOOP set to 4 bars -> follows the cycle", 8.0, 20.0, 4, true, 8.0, 12.0, true);
    allCyc &= cycleTest ("cycle B: 4-bar loop, then a 2-bar cycle while layering", 0.0, 8.0, 4, false, 0.0, 4.0, false);
    allCyc &= cycleTest ("no cycle: 2-bar loop, layer started off the bar line", 0.0, 1.0e9, 2, false, 0.0, 4.0, false);
    printf ("cycle tests: %s\n", allCyc ? "ALL PASS" : "FAIL");

    // ---- PLAY ALWAYS GOES BACK TO 1 (owner 18 Nov) ----
    // 2-bar phrase: a kick on phrase beat 0 only. Stop, play from beat 37 (inside bar 10): silence until beat 40, then the kick AT 40 (phrase start).
    // Then a layer: a click 5.5 beats into the phrase. Stop, play from 0: hits only at phrase positions 0 and 5.5 (mod 8) from beat 0.
    {
        HostLooper h; h.prepare (SR); double pq = 0; const double bp = 120, pps = bp / 60.0 / SR; std::vector<float> a (BLK), b (BLK); bool playing = true; int mode = 1;
        std::vector<float> y; std::vector<double> yb;
        auto blk = [&] (bool keep)
        {
            const double org = h.recOrigin.load();
            for (int i = 0; i < BLK; ++i)
            {
                const double bt = pq + i * pps; double ph = std::fmod (bt - org, 8.0); if (ph < 0) ph += 8.0; float v = 0;
                if (h.state.load() != HostLooper::Idle && mode == 1 && ph < 0.25) v = (float) (0.8 * std::exp (-ph * 15) * std::sin (6.28318 * 40 * ph));
                if (h.state.load() != HostLooper::Idle && mode == 2 && ph >= 5.5 && ph < 5.75) { const double t = (ph - 5.5) * 0.5; v = (float) (0.8 * std::exp (-t * 30) * std::sin (6.28318 * 300 * t)); }
                a[i] = b[i] = v; if (keep) yb.push_back (bt);
            }
            h.process (a.data(), b.data(), BLK, pq, bp, 4.0, playing);
            if (keep) y.insert (y.end(), a.begin(), a.end());
            if (playing) pq += BLK * pps;
        };
        auto firstHits = [&] (int maxN) { std::vector<double> o; bool armed = true; for (size_t i = 0; i < y.size() && (int) o.size() < maxN; ++i) { const float v = std::abs (y[i]);
            if (armed && v > 0.3f) { o.push_back (yb[i]); armed = false; } if (! armed && v < 0.05f) { bool q = true; for (size_t k = i; k < std::min (y.size(), i + 2000); ++k) if (std::abs (y[k]) > 0.05f) { q = false; break; } if (q) armed = true; } } return o; };
        h.process (a.data(), b.data(), 1, 0, bp, 4.0, true);
        h.request (2, false);
        for (int i = 0; i < 4000 && h.state.load() != HostLooper::Idle; ++i) blk (false);
        playing = false; for (int i = 0; i < 20; ++i) blk (false);                          // stop
        pq = 37.0; playing = true; y.clear(); yb.clear();
        for (int i = 0; i < (int) (20 * 0.5 * SR / BLK); ++i) blk (true);                  // play from beat 37 for 20 beats
        auto h1 = firstHits (3);
        const bool okD1 = h1.size() >= 2 && std::abs (h1[0] - 40.0) < 0.02 && std::abs (h1[1] - 48.0) < 0.02;
        printf ("play from beat 37: first hits at %s (expect 40, 48: the phrase starts at the next bar line)  %s\n",
                h1.empty() ? "none" : (String (h1[0], 3) + (h1.size() > 1 ? ", " + String (h1[1], 3) : String())).toRawUTF8(), okD1 ? "PASS" : "FAIL");
        mode = 2; h.request (2, true);
        for (int i = 0; i < 4000 && h.state.load() != HostLooper::Idle; ++i) blk (false);
        const bool okL = h.count.load() == 2;
        playing = false; for (int i = 0; i < 20; ++i) blk (false);
        pq = 0.0; playing = true; y.clear(); yb.clear(); mode = 0;
        for (int i = 0; i < (int) (24 * 0.5 * SR / BLK); ++i) blk (true);
        int good = 0, bad = 0; for (double t : firstHits (100)) { const double ph = std::fmod (t, 8.0); const double d = std::min ({ ph, 8.0 - ph, std::abs (ph - 5.5) }); if (d < 0.02) ++good; else { ++bad; printf ("    stray hit at phrase position %.3f\n", ph); } }
        const bool okD2 = okL && good >= 5 && bad == 0;
        printf ("layer, then play from 0: layers %d, hits in place %d, stray %d  %s\n", h.count.load(), good, bad, okD2 ? "PASS" : "FAIL");
        allCyc &= okD1 && okD2;
    }
    printf ("all looper position tests: %s\n", allCyc ? "ALL PASS" : "FAIL");

    // ---- MIXER (21 Nov): EQ / FILTER / sends / strip meter / WAV mix, on a 1-bar layer at 120 BPM ----
    bool allMix = true;
    {
        auto goertzel = [] (const std::vector<float>& y, size_t a, size_t n, double hz) { double s1 = 0, s2 = 0; const double c = 2 * std::cos (2 * MathConstants<double>::pi * hz / SR);
            for (size_t i = a; i < a + n && i < y.size(); ++i) { const double s0 = y[i] + c * s1 - s2; s2 = s1; s1 = s0; } return std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) * 2.0 / (double) n; };
        auto makeLayer = [&] (HostLooper& h, double& pq, std::function<float (double)> src)       // records one bar of src(beat in bar) as the first loop
        {
            const double bt = 120; std::vector<float> a (BLK), b (BLK);
            h.process (a.data(), b.data(), 1, 0, bt, 4.0, true); h.request (1, false);
            for (int k = 0; k < 2000 && h.count.load() == 0; ++k)
            {
                const double ps = bt / 60.0 / SR; const double st = h.recOrigin.load();
                for (int i = 0; i < BLK; ++i) { const double bb = pq + i * ps; a[(size_t) i] = b[(size_t) i] = (h.state.load() >= 1 && bb >= 8.0 && bb < 12.0) ? src (bb - 8.0) : 0.0f; }
                (void) st; h.process (a.data(), b.data(), BLK, pq, bt, 4.0, true); pq += BLK * ps;
            }
            for (int k = 0; k < 200 && h.state.load() != 0; ++k) { std::fill (a.begin(), a.end(), 0.0f); std::fill (b.begin(), b.end(), 0.0f); h.process (a.data(), b.data(), BLK, pq, bt, 4.0, true); pq += BLK * bt / 60.0 / SR; }
            return h.count.load() == 1;
        };
        auto play = [&] (HostLooper& h, double& pq, double sec) { std::vector<float> a (BLK), b (BLK), y; for (int k = 0; k < (int) (sec * SR / BLK); ++k) { std::fill (a.begin(), a.end(), 0.0f); std::fill (b.begin(), b.end(), 0.0f); h.process (a.data(), b.data(), BLK, pq, 120, 4.0, true); y.insert (y.end(), a.begin(), a.end()); pq += BLK * 2.0 / SR; } return y; };
        {   // FILTER: left kills 8 kHz, right kills 60 Hz; the strip meter reports the layer's peak
            HostLooper h; h.prepare (SR, 4096); double pq = 0;
            const bool made = makeLayer (h, pq, [] (double bb) { const double t = bb * 0.5; return (float) (0.3 * std::sin (2 * MathConstants<double>::pi * 60 * t) + 0.3 * std::sin (2 * MathConstants<double>::pi * 8000 * t)); });
            auto y0 = play (h, pq, 1.0); const double lo0 = goertzel (y0, 24000, 24000, 60), hi0 = goertzel (y0, 24000, 24000, 8000); const float pk = h.takePeak (0);
            h.setStrip (0, 0, 0, 0, -100, 0, 0); play (h, pq, 0.3); auto y1 = play (h, pq, 1.0); const double lo1 = goertzel (y1, 0, 24000, 60), hi1 = goertzel (y1, 0, 24000, 8000);
            h.setStrip (0, 0, 0, 0, 100, 0, 0); play (h, pq, 0.3); auto y2 = play (h, pq, 1.0); const double lo2 = goertzel (y2, 0, 24000, 60), hi2 = goertzel (y2, 0, 24000, 8000);
            h.setStrip (0, -12, 0, 0, 0, 0, 0); play (h, pq, 0.3); auto y3 = play (h, pq, 1.0); const double lo3 = goertzel (y3, 0, 24000, 60);
            const bool ok = made && lo0 > .2 && hi0 > .2 && hi1 < .01 && lo1 > .2 && lo2 < .01 && hi2 > .2 && lo3 < lo0 * .5 && pk > .3f && pk < .7f;
            printf ("mixer filter: made %d  off 60Hz %.3f 8k %.3f | left 60Hz %.3f 8k %.4f | right 60Hz %.4f 8k %.3f | LOW -12 60Hz %.3f | meter peak %.2f  %s\n", made, lo0, hi0, lo1, hi1, lo2, hi2, lo3, pk, ok ? "PASS" : "FAIL");
            allMix = allMix && ok;
            std::vector<float> mL, mR; h.setStrip (0, 0, 0, 0, -100, 0, 0); const bool r = h.renderMix (mL, mR);
            const double mlo = goertzel (mL, 24000, 24000, 60), mhi = goertzel (mL, 24000, 24000, 8000); const bool okM = r && mL.size() == 96000 && mlo > .2 && mhi < .01;
            printf ("mixer WAV mix (FILTER left): rendered %d, %d samples, 60Hz %.3f 8k %.4f  %s\n", r, (int) mL.size(), mlo, mhi, okM ? "PASS" : "FAIL");
            allMix = allMix && okM;
        }
        {   // DELAY send: a click on beat 1 comes back 0.75 beats later (dotted 1/8 at 120 = 375 ms); with the send at 0 nothing does
            HostLooper h; h.prepare (SR, 4096); double pq = 0;
            const bool made = makeLayer (h, pq, [] (double bb) { const double t = bb * 0.5; return t < 0.004 ? (float) std::sin (2 * MathConstants<double>::pi * 500 * t) * .8f : 0.0f; });
            auto at = [&] (const std::vector<float>& y, double p0, double beat) { const size_t i = (size_t) ((beat - p0) * 24000); float m = 0; for (size_t k = i; k < i + 1200 && k < y.size(); ++k) m = std::max (m, std::abs (y[k])); return m; };
            const double startDry = pq; auto yd = play (h, pq, 4.0);
            const double c0 = std::ceil (startDry / 4) * 4 + 4;        // a bar line inside what was played
            const float dry = at (yd, startDry, c0 + .75);
            h.setStrip (0, 0, 0, 0, 0, 1.0f, 0); play (h, pq, 0.5); const double p1 = pq; auto yw = play (h, pq, 4.0); const double c1 = std::ceil (p1 / 4) * 4 + 4;
            const float click = at (yw, p1, c1 - .01), echo = at (yw, p1, c1 + .74), between = at (yw, p1, c1 + .4);
            h.setStrip (0, 0, 0, 0, 0, 0, 1.0f); play (h, pq, 4.5); const double p2 = pq; auto yr = play (h, pq, 4.0); const double c2 = std::ceil (p2 / 4) * 4 + 4;
            const float rvTail = at (yr, p2, c2 + .4);
            std::vector<float> mL, mR; h.setStrip (0, 0, 0, 0, 0, 1.0f, 0); h.renderMix (mL, mR); float mEcho = 0; for (size_t k = 18000; k < 19200; ++k) mEcho = std::max (mEcho, std::abs (mL[k]));
            const bool ok = made && click > .5f && dry < .01f && echo > .1f && between < .05f && rvTail > .002f && mEcho > .1f;
            printf ("mixer sends: made %d  click %.2f  echo (DELAY 100) %.3f  dry there %.4f  between %.4f  reverb tail %.4f  WAV-mix echo %.3f  %s\n", made, click, echo, dry, between, rvTail, mEcho, ok ? "PASS" : "FAIL");
            allMix = allMix && ok;
        }
        {   // COMP (owner 15 Dec): the layer's COMP button feeds the New York return; ON off = silent; PRE with the fader at 0 still feeds it; in the WAV mix too
            HostLooper h; h.prepare (SR, 4096); double pq = 0;
            const bool made = makeLayer (h, pq, [] (double bb) { const double t = bb * 0.5; return (float) (0.3 * std::sin (2 * MathConstants<double>::pi * 220 * t)); });
            auto lvl = [] (const std::vector<float>& y) { double e = 0; for (auto v : y) e += (double) v * v; return std::sqrt (e / juce::jmax ((size_t) 1, y.size())); };
            h.setLayer (0, 0.0f, false); h.setStrip (0, 0, 0, 0, 0, 0, 0, 1.0f, false); play (h, pq, 0.3); const double post0 = lvl (play (h, pq, 1.0));      // POST, fader 0: nothing
            h.setStrip (0, 0, 0, 0, 0, 0, 0, 1.0f, true); play (h, pq, 0.3); const double pre0 = lvl (play (h, pq, 1.0));      // PRE, fader 0: only the COMP return
            h.compOn.store (false); play (h, pq, 0.3); const double off = lvl (play (h, pq, 1.0)); h.compOn.store (true);
            h.compRet.store (0.0f); play (h, pq, 0.3); const double ret0 = lvl (play (h, pq, 1.0)); h.compRet.store (.5f);
            std::vector<float> mL, mR; const bool r = h.renderMix (mL, mR); const double mix = lvl (mL);
            const bool ok = made && post0 < 1e-4 && pre0 > .02 && off < 1e-4 && ret0 < 1e-4 && r && mix > .5 * pre0;
            printf ("mixer COMP: made %d  POST fader 0 %.5f  PRE fader 0 %.4f  OFF %.5f  RETURN 0 %.5f  WAV mix %.4f  %s\n", made, post0, pre0, off, ret0, mix, ok ? "PASS" : "FAIL");
            allMix = allMix && ok;
        }
    }
    bool appOk;
    {   // the app on its own (owner 4 Dec): an empty looper never runs the clock; LOOP records without a host's PLAY and runs the clock for the take
        HostLooper h; h.prepare (SR); float a[16] = {}, b[16] = {};
        h.process (a, b, 16, 0, 120, 4.0, false);
        const bool idle = ! h.wantsClock(), refused = ! h.request (1, false);
        h.freeClock.store (true); const bool took = h.request (1, false), runs = h.wantsClock();
        h.cancel(); h.process (a, b, 16, 0, 120, 4.0, true); const bool stops = h.state.load() == HostLooper::Idle && ! h.wantsClock();
        appOk = idle && refused && took && runs && stops;
        printf ("app clock: empty idle %d  host-less take refused in a host %d  taken in the app %d  runs clock %d  cancel stops it %d  %s\n", idle, refused, took, runs, stops, appOk ? "PASS" : "FAIL");
    }
    printf ("mixer tests: %s\n", allMix ? "ALL PASS" : "FAIL");
    return allCyc && allMix && appOk ? 0 : 1;
}
