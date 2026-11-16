#pragma once
// DRUMS tab: one-shot 808 / 909 drums, a line-by-line port of the web app's drumHit() (index.html, "DRUMS tab").
// Each hit is a few chains: oscillators and/or white noise -> up to two biquads -> a gain with WebAudio-style automation
// (setValueAtTime / linearRamp / exponentialRamp / setTargetAtTime) -> optional tanh shaper -> the hit's level.
// Mono out, added into the synth signal before the effects (the web sends drums into nodes.synth).
#include "WebAudioDsp.h"
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <cstring>

namespace drums
{
// the web DRUMS list, in order (the plugin's 'drum' parameter is "Off" followed by these)
inline const char* const kNames[] = { "808 Kick","808 Kick (Long)","808 Snare","808 Clap","808 Rimshot","808 Closed Hat","808 Open Hat","808 Cymbal","808 Cowbell","808 Clave","808 Maracas",
    "808 Low Tom","808 Mid Tom","808 High Tom","808 Low Conga","808 Mid Conga","808 High Conga",
    "909 Kick","909 Kick (Hard)","909 Snare","909 Snare (Snappy)","909 Clap","909 Rimshot","909 Closed Hat","909 Open Hat","909 Crash","909 Ride",
    "909 Low Tom","909 Mid Tom","909 High Tom","Bongo Low","Bongo High","Tambourine" };
constexpr int kCount = (int) (sizeof (kNames) / sizeof (kNames[0]));

// DRUMS as synth patches (web DRUM_PATCH): the plugin's own voice plays them, the page loads their knobs. Choice numbers kCount+1 ...
// Per drum, fixed here (not knobs): the settled note (base), whether the key transposes it, how far the pitch starts above it (sweep, semitones),
// how long the note is held (hold, s) and a level factor.  Same formulas as the web's dTone().
inline const char* const kPatchNames[] = { "808 Kick (synth)","808 Kick Long (synth)","909 Kick (synth)",
    "808 Low Tom (synth)","808 Mid Tom (synth)","808 High Tom (synth)","808 Low Conga (synth)","808 Mid Conga (synth)","808 High Conga (synth)",
    "909 Low Tom (synth)","909 Mid Tom (synth)","909 High Tom (synth)","Bongo Low (synth)","Bongo High (synth)","808 Clave (synth)",
    "808 Maracas (synth)","808 Closed Hat (synth)","808 Open Hat (synth)","909 Closed Hat (synth)","909 Open Hat (synth)","Tambourine (synth)",
    "808 Snare (synth)","909 Snare (synth)","909 Snare Snappy (synth)",
    "808 Clap (synth)","808 Clap Short (synth)","808 Clap Long (synth)","909 Clap (synth)","909 Clap Short (synth)","909 Clap Long (synth)" };
constexpr int kPatchCount = (int) (sizeof (kPatchNames) / sizeof (kPatchNames[0]));
struct Burst { double at, hold, lvl; };
struct Patch { int base; bool key; double sweep, hold, lvl; int nb = 0; Burst b[4] {}; };      // nb > 0: a clap, one short note per burst
inline Patch mkPatch (double fEnd, double fStart, double dec, double lvl, bool key)
{ return { (int) std::lround (69.0 + 12.0 * std::log2 (fEnd / 440.0)), key, 12.0 * std::log2 (fStart / fEnd), dec + .05, lvl * 2.05 }; }
// noise percussion: no pitch, held 3 x dec (web dHiss);  snare: settled tone f1, starting `sweep` semitones high (web dSnare). lvl is the raw factor (no x2.05).
inline Patch hiss (double dec, double lvl) { return { 60, false, 0.0, dec * 3 + .05, lvl }; }
inline Patch snare (double f1, double sweep, double dec, double lvl)
{ return { (int) std::lround (69.0 + 12.0 * std::log2 (f1 / 440.0)), false, sweep, dec * 3 + .05, lvl }; }
inline Patch clap (double tail, double lvl)      // web dClap: three quick bursts (0, 6, 12 ms; were 11 ms apart until the web 15 Nov fix), then the tail
{ Patch p { 60, false, 0.0, 0.0, lvl }; p.nb = 4; p.b[0] = { 0, .005, .55 }; p.b[1] = { .006, .005, .55 }; p.b[2] = { .012, .005, .55 }; p.b[3] = { .018, tail * 3, 1.25 }; return p; }
inline const Patch& patch (int i)
{
    static const Patch t[kPatchCount] = {
        mkPatch (49, 72, 1.1, 1, false), mkPatch (45, 66, 2.6, 1, false), mkPatch (52, 240, .65, 1.3, false),
        mkPatch (80, 90, .45 * 1.725, 1, true), mkPatch (120, 135, .35 * 1.725, 1, true), mkPatch (165, 185, .28 * 1.725, 1, true),
        mkPatch (165, 175, .22 * 1.725, 1, true), mkPatch (250, 260, .18 * 1.725, 1, true), mkPatch (370, 380, .14 * 1.725, 1, true),
        mkPatch (95, 150, .4 * 1.725, 1, true), mkPatch (135, 200, .33 * 1.725, 1, true), mkPatch (190, 280, .27 * 1.725, 1, true),
        mkPatch (300, 320, .13 * 1.725, 1, true), mkPatch (450, 480, .09 * 1.725, 1, true), mkPatch (2500, 2500, .025 * 1.725, 1, true),
        hiss (.03, 3), hiss (.045, 1.8), hiss (.32, 1.8), hiss (.05, 1.6), hiss (.35, 1.35), hiss (.12, 2.5),
        snare (238, 0, .16, 7), snare (180, 3.5, .18, 6.7), snare (185, 3.2, .26, 5.2),
        clap (.18, 3.6), clap (.09, 3.6), clap (.38, 3.6), clap (.22, 3.9), clap (.11, 3.9), clap (.45, 3.9) };
    return t[i];
}
constexpr int kVoiceKit = kCount + kPatchCount + 1;     // last choice: play the Voice drum / kit the page sent (DrumVoice.h)
inline juce::String choiceList() { juce::String s ("Off"); for (auto* n : kNames) s << "|" << n; for (auto* n : kPatchNames) s << "|" << n; s << "|Voice / Kit"; return s; }

// WebAudio AudioParam automation, evaluated per sample (times in seconds from the hit's start)
struct Auto
{
    enum Kind { Set, Lin, Exp, Target };
    struct Ev { Kind k; double v, t, tau; };
    std::array<Ev, 20> ev {}; int n = 0;      // 20 events: a clap of up to 8 bursts (Drum view) needs 19
    double cur = 0; int next = 0;
    enum Mode { Hold, Ramp, ExpRamp, Approach } mode = Hold;
    double r0 = 0, rt0 = 0, r1 = 0, rt1 = 1, tgt = 0, coef = 0, sr = 48000;

    void reset (double v0, double sampleRate) { n = 0; next = 0; cur = v0; mode = Hold; sr = sampleRate; }
    void add (Kind k, double v, double t, double tau = 0) { if (n < (int) ev.size()) ev[(size_t) n++] = { k, v, t, tau }; }
    void peek (double now)       // a ramp starts at the previous event: set it up as soon as that one is done
    {
        if (next < n && (ev[(size_t) next].k == Lin || ev[(size_t) next].k == Exp))
        { mode = ev[(size_t) next].k == Lin ? Ramp : ExpRamp; r0 = cur; rt0 = now; r1 = ev[(size_t) next].v; rt1 = ev[(size_t) next].t; }
    }
    void start() { peek (0); }
    double tick (double t)
    {
        while (next < n && ev[(size_t) next].t <= t)
        {
            const auto& e = ev[(size_t) next++];
            if (e.k == Set) { cur = e.v; mode = Hold; }
            else if (e.k == Lin || e.k == Exp) { cur = e.v; mode = Hold; }
            else { tgt = e.v; coef = e.tau > 0 ? 1.0 - std::exp (-1.0 / (e.tau * sr)) : 1.0; mode = Approach; }
            peek (e.t);
        }
        if (mode == Ramp) { const double span = rt1 - rt0; cur = span > 0 ? r0 + (r1 - r0) * (t - rt0) / span : r1; }
        else if (mode == ExpRamp) { const double span = rt1 - rt0; cur = (span > 0 && r0 > 0 && r1 > 0) ? r0 * std::pow (r1 / r0, (t - rt0) / span) : r1; }
        else if (mode == Approach) cur += (tgt - cur) * coef;
        return cur;
    }
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    // WebAudio conventions: lowpass / highpass Q in dB, bandpass Q linear (constant 0 dB peak)
    void make (int type, double f, double q, double sr)
    {
        wa::RbjBiquad r;
        if (type == 0) { r.lowpass (f, q, sr); b0 = r.b0; b1 = r.b1; b2 = r.b2; a1 = r.a1; a2 = r.a2; }
        else if (type == 1) { r.highpass (f, q, sr); b0 = r.b0; b1 = r.b1; b2 = r.b2; a1 = r.a1; a2 = r.a2; }
        else
        {
            const double w0 = 2 * wa::kPi * wa::clampd (f, 1.0, sr * .4999) / sr, alpha = std::sin (w0) / (2 * std::max (q, 1e-4)), a0 = 1 + alpha;
            b0 = alpha / a0; b1 = 0; b2 = -alpha / a0; a1 = -2 * std::cos (w0) / a0; a2 = (1 - alpha) / a0;
        }
        x1 = x2 = y1 = y2 = 0;
    }
    double process (double x) { const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
};
enum { LP = 0, HP = 1, BP = 2 };
enum Wave { Sine, Square, Triangle };

struct Osc
{
    Wave w = Sine; double ph = 0, end = 0; Auto f;
    static double blep (double t, double dt)
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1; }
        if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
        return 0;
    }
    double tick (double t, double sr)
    {
        const double hz = f.tick (t), dt = hz / sr;
        double y;
        if (w == Sine) y = std::sin (2 * wa::kPi * ph);
        else if (w == Triangle) y = wa::tri (ph);
        else { y = ph < .5 ? 1 : -1; y += blep (ph, dt); double p2 = ph + .5; if (p2 >= 1) p2 -= 1; y -= blep (p2, dt); }   // band-limited, like OscillatorNode
        ph += dt; ph -= std::floor (ph);
        return y;
    }
};

struct Chain
{
    std::array<Osc, 6> osc; int nOsc = 0;
    bool noise = false; double noiseEnd = 0;
    std::array<Biquad, 2> flt; int nF = 0;      // in signal order
    Auto gain; double drive = 0;
    double end = 0;
};

struct Hit
{
    std::array<Chain, 5> ch; int n = 0;
    double level = 1, t = 0, end = 0; bool on = false;
};

class Engine
{
public:
    void prepare (double sampleRate) { sr = sampleRate; for (auto& h : hits) h.on = false; }

    // drum = 1..kCount (0 = off); vel = the web's .9 * noteVel / 110
    void trigger (int drum, int midi, double vel, int offset = 0)
    {
        if (drum < 1 || drum > kCount) return;
        Hit* h = nullptr;
        for (auto& x : hits) if (! x.on) { h = &x; break; }
        if (! h) { h = &hits[0]; for (auto& x : hits) if (x.t > h->t) h = &x; }    // all busy: reuse the oldest
        build (*h, kNames[drum - 1], midi, vel);
        h->t = -offset / sr;
    }

    void render (float* out, int num)       // adds into out
    {
        for (auto& h : hits)
        {
            if (! h.on) continue;
            for (int i = 0; i < num; ++i)
            {
                const double t = h.t; h.t += 1.0 / sr;
                if (t < 0) continue;
                double s = 0;
                for (int c = 0; c < h.n; ++c)
                {
                    auto& C = h.ch[(size_t) c];
                    if (t >= C.end) continue;
                    double x = 0;
                    for (int k = 0; k < C.nOsc; ++k) if (t < C.osc[(size_t) k].end) x += C.osc[(size_t) k].tick (t, sr);
                    if (C.noise && t < C.noiseEnd) x += rng.nextDouble() * 2 - 1;
                    for (int k = 0; k < C.nF; ++k) x = C.flt[(size_t) k].process (x);
                    x *= C.gain.tick (t);
                    if (C.drive > 0) x = std::tanh (wa::clampd (x, -1, 1) * C.drive) / std::tanh (C.drive);   // the WaveShaper curve
                    s += x;
                }
                out[i] += (float) (s * h.level);
                if (t > h.end) { h.on = false; break; }
            }
        }
    }

private:
    double sr = 48000;
    std::array<Hit, 32> hits;
    juce::Random rng { 909 };

    // ---- builders, named like the JS helpers ----
    Chain& chain (Hit& h) { auto& c = h.ch[(size_t) h.n++]; c.nOsc = 0; c.noise = false; c.nF = 0; c.drive = 0; c.end = 0; c.gain.reset (0, sr); return c; }
    Osc& osc (Chain& c, Wave w, double f, double end)
    {
        auto& o = c.osc[(size_t) c.nOsc++]; o.w = w; o.ph = 0; o.end = end; o.f.reset (f, sr); o.f.add (Auto::Set, f, 0); c.end = std::max (c.end, end); return o;
    }
    void noiseSrc (Chain& c, double end) { c.noise = true; c.noiseEnd = end; c.end = std::max (c.end, end); }
    void filt (Chain& c, int type, double f, double q) { c.flt[(size_t) c.nF++].make (type, f, q, sr); }
    static void dEnv (Auto& g, double peak, double dec, double atk = .001)
    { g.add (Auto::Set, 0, 0); g.add (Auto::Lin, peak, atk); g.add (Auto::Target, 0, atk, dec / 4); }
    void done (Chain& c) { c.gain.start(); for (int k = 0; k < c.nOsc; ++k) c.osc[(size_t) k].f.start(); }

    void build (Hit& h, const char* name, int midi, double vel)
    {
        h.n = 0; h.on = true;
        const juce::String nm (name);
        h.level = vel * (nm.contains ("Clap") ? 2.6 : (nm.contains ("Hat") || nm.contains ("Ride")) ? 2.0 : nm.contains ("Kick (Hard") ? .75 : 1.0);
        const double tune = std::pow (2.0, juce::jlimit (-24, 24, midi - 60) / 12.0);

        auto kick = [&] (double fMax, double fMid, double s1, double fEnd, double s2, double dec, double click, double drive)
        {
            auto& c = chain (h); auto& o = osc (c, Sine, fMax, dec + .1);
            o.f.add (Auto::Exp, fMid, s1); o.f.add (Auto::Exp, fEnd, s2);
            c.gain.add (Auto::Set, 0, 0); c.gain.add (Auto::Lin, 1, .0015); c.gain.add (Auto::Target, 0, .0015, dec / 6.9);
            c.drive = drive; done (c);
            if (click > 0)
            {
                auto& p = chain (h); osc (p, Square, fMax * 4, .01); filt (p, LP, 3000, .7); dEnv (p.gain, click * .5, .004); done (p);
                if (drive > 0) { auto& n = chain (h); noiseSrc (n, .04); filt (n, HP, 2500, .7); dEnv (n.gain, click * .6, .012); done (n); }
            }
        };
        auto tone = [&] (double f0, double f1, double sweep, double dec, double lvl, Wave w = Sine)
        {
            auto& c = chain (h); auto& o = osc (c, w, f0, dec * 3);
            if (f1 > 0 && f1 != f0) o.f.add (Auto::Exp, f1, sweep);
            dEnv (c.gain, lvl, dec); done (c);
        };
        auto noise = [&] (int type, double f, double q, double dec, double lvl, double atk = .001)
        {
            auto& c = chain (h); noiseSrc (c, dec * 3 + .05); filt (c, type, f, q); dEnv (c.gain, lvl, dec, atk); done (c);
        };
        auto clap = [&] (double f, double tail)
        {
            auto& c = chain (h); noiseSrc (c, tail * 3 + .1); filt (c, BP, f, 1.4);
            auto& g = c.gain; g.add (Auto::Set, 0, 0);
            for (double d : { 0.0, .006, .012 }) { g.add (Auto::Set, 1, d); g.add (Auto::Target, .3, d + .001, .006); }
            g.add (Auto::Set, .85, .018); g.add (Auto::Target, 0, .019, tail / 4); done (c);
        };
        static const double metal[6] = { 205.3, 304.4, 369.6, 522.7, 540, 800 };
        auto hat = [&] (double dec, double lvl, double hp, double bright)
        {
            auto& c = chain (h); for (double f : metal) osc (c, Square, f, dec * 3 + .05);
            filt (c, BP, bright, .9); filt (c, HP, hp, .7); dEnv (c.gain, lvl * .35, dec); done (c);
            auto& n = chain (h); noiseSrc (n, dec * 3 + .05); filt (n, HP, hp + 1500, .7); dEnv (n.gain, lvl * .12, dec * .8); done (n);
        };

        if      (nm == "808 Kick")          kick (72, 52, .012, 49, .09, 1.1, .12, 0);
        else if (nm == "808 Kick (Long)")   kick (66, 47, .012, 45, .1, 2.6, .1, 0);
        else if (nm == "808 Snare")         { tone (238, 238, 0, .11, .55); tone (476, 476, 0, .07, .3); noise (HP, 1800, .7, .16, .5); }
        else if (nm == "808 Clap")          clap (1000, .18);
        else if (nm == "808 Rimshot")       { auto& c = chain (h); osc (c, Sine, 1667, .05); osc (c, Sine, 455, .05); filt (c, HP, 400, .7); dEnv (c.gain, .45, .012); done (c); }
        else if (nm == "808 Closed Hat")    hat (.045, 1, 7000, 10000);
        else if (nm == "808 Open Hat")      hat (.32, .9, 7000, 10000);
        else if (nm == "808 Cymbal")        hat (1.1, .8, 3500, 7000);
        else if (nm == "808 Cowbell")
        {
            auto& c = chain (h); osc (c, Square, 540, .8); osc (c, Square, 800, .8); filt (c, BP, 2640, 1);
            auto& g = c.gain; g.add (Auto::Set, 0, 0); g.add (Auto::Lin, .9, .001); g.add (Auto::Target, .25, .001, .008); g.add (Auto::Target, 0, .03, .08); done (c);
        }
        else if (nm == "808 Clave")         tone (2500, 2500, 0, .025, .8);
        else if (nm == "808 Maracas")       noise (HP, 6000, .7, .03, .7, .004);
        else if (nm == "808 Low Tom")       { tone (90 * tune, 80 * tune, .1, .45, .9);  noise (LP, 500, .7, .05, .05); }
        else if (nm == "808 Mid Tom")       { tone (135 * tune, 120 * tune, .1, .35, .85); noise (LP, 700, .7, .05, .05); }
        else if (nm == "808 High Tom")      { tone (185 * tune, 165 * tune, .1, .28, .8); noise (LP, 900, .7, .05, .05); }
        else if (nm == "808 Low Conga")     tone (175 * tune, 165 * tune, .02, .22, .85);
        else if (nm == "808 Mid Conga")     tone (260 * tune, 250 * tune, .02, .18, .8);
        else if (nm == "808 High Conga")    tone (380 * tune, 370 * tune, .02, .14, .75);
        else if (nm == "909 Kick")          kick (240, 90, .012, 52, .11, .65, .4, 1.4);
        else if (nm == "909 Kick (Hard)")   kick (300, 100, .01, 55, .09, .5, .6, 2.6);
        else if (nm == "909 Snare")         { tone (220, 180, .03, .09, .6, Triangle); tone (370, 330, .03, .06, .3, Triangle); noise (HP, 1200, .7, .18, .45); noise (BP, 5000, .8, .12, .2); }
        else if (nm == "909 Snare (Snappy)") { tone (230, 185, .03, .08, .5, Triangle); tone (380, 335, .03, .05, .25, Triangle); noise (HP, 2000, .7, .26, .7); }
        else if (nm == "909 Clap")          clap (1200, .22);
        else if (nm == "909 Rimshot")       { auto& c = chain (h); osc (c, Triangle, 1700, .05); osc (c, Square, 480, .05); osc (c, Triangle, 220, .05); filt (c, HP, 600, .7); dEnv (c.gain, .38, .01); done (c); }
        else if (nm == "909 Closed Hat")    hat (.05, .9, 9000, 12000);
        else if (nm == "909 Open Hat")      hat (.35, .8, 8500, 11000);
        else if (nm == "909 Crash")         { hat (1.5, .8, 4500, 8000); noise (HP, 5000, .7, 1.2, .15); }
        else if (nm == "909 Ride")
        {
            auto& c = chain (h); for (double f : metal) osc (c, Square, f * 1.5, 4); filt (c, BP, 8000, 2); filt (c, HP, 5000, .7); dEnv (c.gain, .25, 1.4); done (c);
            tone (4400, 4400, 0, .6, .04, Triangle);
        }
        else if (nm == "909 Low Tom")       { tone (150 * tune, 95 * tune, .12, .4, .9);  noise (LP, 1200, .7, .06, .08); }
        else if (nm == "909 Mid Tom")       { tone (200 * tune, 135 * tune, .12, .33, .85); noise (LP, 1500, .7, .06, .08); }
        else if (nm == "909 High Tom")      { tone (280 * tune, 190 * tune, .12, .27, .8); noise (LP, 1800, .7, .06, .08); }
        else if (nm == "Bongo Low")         { tone (320 * tune, 300 * tune, .015, .13, .85); noise (BP, 1800, 2, .02, .08); }
        else if (nm == "Bongo High")        { tone (480 * tune, 450 * tune, .015, .09, .8); noise (BP, 2500, 2, .015, .08); }
        else if (nm == "Tambourine")        { noise (HP, 7000, .7, .12, .5); hat (.1, .4, 6000, 9000); }

        h.end = 0; for (int c = 0; c < h.n; ++c) h.end = std::max (h.end, h.ch[(size_t) c].end);
        h.end += .02;
    }
};
} // namespace drums
