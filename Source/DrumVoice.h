#pragma once
// DRUM VOICE + KITS: a port of the web app's voiceHit() / kitHit() (index.html, "DRUM VOICE").
// One parametric Roland-style voice: TONE oscillators (own HPF + envelope each, summed, then optional tanh drive), NOISE slots (HPF -> LP/BP,
// optional clap bursts), METAL (6 squares or the cowbell pair -> BPF -> HPF), CLICK (pulse + noise tick) and a SAMPLE path (cymbals / hats, CC0).
// The page sends what to play as data ('drumProg' JSON: one voice, or a kit's 12 pads with their trims); it is kept in the song's state.
// Output: mid into the synth's mono bus + side (L - R)/2 for panned pads, added after the chorus.
#include "DubDrums.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <DubSamples.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace dvoice
{
using drums::Auto; using drums::Biquad; using drums::Osc;

// ---------------- the 20 samples (Resources/drum-samples/s<id>.mp3, embedded), decoded once in the background ----------------
inline const char* const kSampleIds[] = { "761434","696239","93907","171489","117003","844857","493688","93912","93913","696258",
                                          "93909","93908","317093","112491","93910","93911","614391","696210","696226","315630" };
constexpr int kNumSamples = (int) (sizeof (kSampleIds) / sizeof (kSampleIds[0]));
inline int sampleIndex (const juce::String& id) { for (int i = 0; i < kNumSamples; ++i) if (id == kSampleIds[i]) return i; return -1; }

struct SampleBank
{
    std::vector<float> data[kNumSamples]; double rate[kNumSamples] {};
    std::atomic<bool> ready { false };
    // the 20 samples resampled (windowed sinc, like the browser's decode at the context rate) to one engine sample rate
    struct AtRate { double sr = 0; std::vector<float> d[kNumSamples]; };
    std::shared_ptr<const AtRate> atRate (double sr) const { auto a = std::atomic_load (&cur); return a && a->sr == sr ? a : nullptr; }
    void requestRate (double sr)      // message / prepare thread: builds the set in the background, then swaps it in
    {
        if (auto a = std::atomic_load (&cur); a && a->sr == sr) return;
        std::thread ([this, sr] {
            while (! ready.load()) std::this_thread::sleep_for (std::chrono::milliseconds (5));
            auto a = std::make_shared<AtRate>(); a->sr = sr;
            for (int i = 0; i < kNumSamples; ++i)
            {
                const auto& src = data[i]; if (src.empty()) continue;
                const double ratio = rate[i] / sr;
                if (std::abs (ratio - 1.0) < 1e-9) { a->d[i] = src; continue; }
                juce::WindowedSincInterpolator ip; const int lat = (int) std::lround (ip.getBaseLatency() / ratio);
                const int outN = (int) std::ceil (src.size() / ratio);
                std::vector<float> in (src); in.resize (src.size() + (size_t) std::ceil ((outN + lat + 8) * ratio) + 256, 0.0f);   // the interpolator reads ~ratio input samples per output sample
                std::vector<float> out ((size_t) (outN + lat + 8), 0.0f);
                ip.process (ratio, in.data(), out.data(), (int) out.size());
                a->d[i].assign (out.begin() + lat, out.begin() + lat + outN);
            }
            std::atomic_store (&cur, std::shared_ptr<const AtRate> (a));
        }).detach();
    }
    static SampleBank& get()
    {
        static SampleBank b;
        static std::once_flag once;
        std::call_once (once, [] { std::thread ([] { b.load(); b.ready.store (true); }).detach(); });
        return b;
    }
private:
    std::shared_ptr<const AtRate> cur;
    void load()
    {
        juce::AudioFormatManager fm; fm.registerFormat (new juce::MP3AudioFormat(), true);
        for (int i = 0; i < kNumSamples; ++i)
        {
            int size = 0; const auto res = juce::String ("s") + kSampleIds[i] + "_mp3";
            const char* d = DubSamples::getNamedResource (res.toRawUTF8(), size);
            if (d == nullptr || size <= 0) continue;
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (std::make_unique<juce::MemoryInputStream> (d, (size_t) size, false)));
            if (! r) continue;
            const int n = (int) r->lengthInSamples; if (n <= 0) continue;
            juce::AudioBuffer<float> buf ((int) r->numChannels, n);
            r->read (&buf, 0, n, 0, true, true);
            // gapless: drop the encoder delay at the start and the padding at the end (the LAME / Lavc tag in the first frame), as browsers do
            int skip = 0, tail = 0;
            for (int k = 0; k + 24 < std::min (size, 4096); ++k)
                if ((d[k] == 'L' && d[k + 1] == 'A' && d[k + 2] == 'M' && d[k + 3] == 'E') || (d[k] == 'L' && d[k + 1] == 'a' && d[k + 2] == 'v' && d[k + 3] == 'c'))
                { const auto* u = reinterpret_cast<const unsigned char*> (d + k + 21); skip = ((u[0] << 4) | (u[1] >> 4)) + 529; tail = std::max (0, (((u[1] & 15) << 8) | u[2]) - 529); break; }   // + the decoder's 529 (checked against Chrome's decode)
            if (skip + tail >= n) skip = tail = 0;
            const int m = n - skip - tail;
            data[i].resize ((size_t) m);
            for (int k = 0; k < m; ++k)
                data[i][(size_t) k] = buf.getNumChannels() > 1 ? .5f * (buf.getSample (0, skip + k) + buf.getSample (1, skip + k)) : buf.getSample (0, skip + k);
            rate[i] = r->sampleRate;
        }
    }
};

// ---------------- the voice, as data ----------------
struct Tone   { int w = drums::Sine; double p[5] {}; double lvl = 0, atk = .001, tau = .05, hpf = 0; };
struct Noise  { double hpf = 0; int f2 = -1; double f2hz = 0, f2q = .7, lvl = 0, atk = .001, tau = .05;
                bool burst = false; int bn = 0; double bsp = .006, btau = .006, bfloor = .3, btail = .85; };
struct Metal  { bool on = false, cow = false; double mult = 1, bpf = 10000, bq = .9, hpf = 0, lvl = 0, atk = .001, tau = .05;
                bool s2 = false; double s2lvl = 0, s2at = 0, s2tau = 0; };
struct Click  { bool on = false; double pulse = 0, phz = 400, ptau = .001, tick = 0, ttau = .003; };
struct Sample { int idx = -1; double lvl = 0, atk = .001, tau = 1.5, hpf = 0, lpf = 0, rate = 1; };
struct Voice  { double level = 1, drive = 0; bool key = false; int nt = 0, nn = 0; Tone tone[32]; Noise noise[4]; Metal metal; Click click; Sample sample; int choke = 0; };
struct Pad    { Voice v; bool has = false, on = true, kick = false; double lvl = 1, tune = 0, decay = 1, tone = 0, pan = 0, vs = 1, ds = 0, rs = 0; int choke = 0; };      // ds / rs: the pad's own ECHO / REVERB send
struct Program { bool kit = false, kickOne = false; Voice one; Pad pads[12]; };
struct Macro  { double tune = 0, decay = 1, tone = 0, snap = 1, drive = 0, level = 1; };

inline double num (const juce::var& o, const char* k, double d) { const auto v = o.getProperty (k, {}); return v.isVoid() || v.isUndefined() ? d : (double) v; }
inline int waveOf (const juce::String& w) { return w == "square" ? drums::Square : w == "triangle" ? drums::Triangle : drums::Sine; }
inline int filtOf (const juce::String& f) { return f == "lowpass" ? drums::LP : f == "bandpass" ? drums::BP : f == "highpass" ? drums::HP : -1; }
inline int chokeOf (const juce::var& c) { const auto s = c.toString(); return s.isEmpty() ? 0 : s == "hat" ? 1 : 2 + (int) (s.hashCode() & 0xffff); }

inline Voice parseVoice (const juce::var& o)
{
    Voice v;
    v.level = num (o, "level", 1); v.drive = num (o, "drive", 0); v.key = (bool) o.getProperty ("key", false); v.choke = chokeOf (o.getProperty ("choke", {}));
    if (auto* a = o.getProperty ("tone", {}).getArray())
        for (auto& t : *a) { if (v.nt >= 32) break; auto& T = v.tone[v.nt++];
            T.w = waveOf (t.getProperty ("w", "sine").toString()); T.lvl = num (t, "lvl", 0); T.atk = num (t, "atk", .001); T.tau = num (t, "tau", .05); T.hpf = num (t, "hpf", 0);
            if (auto* p = t.getProperty ("p", {}).getArray()) for (int k = 0; k < 5 && k < p->size(); ++k) T.p[k] = (double) (*p)[k]; }
    if (auto* a = o.getProperty ("noise", {}).getArray())
        for (auto& n : *a) { if (v.nn >= 4) break; auto& N = v.noise[v.nn++];
            N.hpf = num (n, "hpf", 0); N.f2 = filtOf (n.getProperty ("f2", "off").toString()); N.f2hz = num (n, "f2hz", 0); N.f2q = num (n, "f2q", .7);
            N.lvl = num (n, "lvl", 0); N.atk = num (n, "atk", .001); N.tau = num (n, "tau", .05);
            const auto b = n.getProperty ("burst", {});
            if (b.isObject()) { N.burst = true; N.bn = juce::jlimit (1, 8, (int) num (b, "n", 3)); N.bsp = num (b, "sp", .006); N.btau = num (b, "tau", .006); N.bfloor = num (b, "floor", .3); N.btail = num (b, "tail", .85); } }
    const auto m = o.getProperty ("metal", {});
    if (m.isObject()) { auto& M = v.metal; M.on = true; M.cow = m.getProperty ("set", "808").toString() == "cow";
        M.mult = num (m, "mult", 1); M.bpf = num (m, "bpf", 10000); M.bq = num (m, "bq", .9); M.hpf = num (m, "hpf", 0); M.lvl = num (m, "lvl", 0); M.atk = num (m, "atk", .001); M.tau = num (m, "tau", .05);
        const auto s2 = m.getProperty ("s2", {}); if (s2.isObject()) { M.s2 = true; M.s2lvl = num (s2, "lvl", 0); M.s2at = num (s2, "at", 0); M.s2tau = num (s2, "tau", .05); } }
    const auto c = o.getProperty ("click", {});
    if (c.isObject()) { auto& C = v.click; C.on = true; C.pulse = num (c, "pulse", 0); C.phz = num (c, "phz", 400); C.ptau = num (c, "ptau", .001); C.tick = num (c, "tick", 0); C.ttau = num (c, "ttau", .003); }
    const auto s = o.getProperty ("sample", {});
    const bool synthy = v.nt > 0 || v.nn > 0 || v.metal.on || v.click.on;   // owner 13 Dec: never a sample under a synth drum (old saved kits had Ride K Istanbul under the kick)
    if (s.isObject() && ! synthy) { auto& S = v.sample; S.idx = sampleIndex (s.getProperty ("id", {}).toString());
        S.lvl = num (s, "lvl", 0); S.atk = num (s, "atk", .001); S.tau = num (s, "tau", 1.5); S.hpf = num (s, "hpf", 0); S.lpf = num (s, "lpf", 0); S.rate = num (s, "rate", 1); }
    return v;
}
inline std::unique_ptr<Program> parseProgram (const juce::String& json)
{
    const auto o = juce::JSON::parse (json);
    if (! o.isObject()) return nullptr;
    auto p = std::make_unique<Program>();
    p->kit = (bool) o.getProperty ("kit", false); p->kickOne = (bool) o.getProperty ("kick", false);
    if (! p->kit) { const auto v = o.getProperty ("v", {}); if (! v.isObject()) return nullptr; p->one = parseVoice (v); return p; }
    if (auto* a = o.getProperty ("pads", {}).getArray())
        for (int i = 0; i < 12 && i < a->size(); ++i)
        {
            const auto& q = (*a)[i]; auto& P = p->pads[i]; const auto v = q.getProperty ("v", {});
            if (! v.isObject()) continue;
            P.has = true; P.v = parseVoice (v); P.on = (bool) q.getProperty ("on", true); P.kick = (bool) q.getProperty ("kick", i == 0);      // older songs do not say: the first pad is the kick
           
            P.lvl = num (q, "lvl", 1); P.tune = num (q, "tune", 0); P.decay = num (q, "decay", 1); P.tone = num (q, "tone", 0); P.pan = num (q, "pan", 0); P.vs = num (q, "vs", 1); P.ds = num (q, "ds", 0); P.rs = num (q, "rs", 0);
            P.choke = chokeOf (q.getProperty ("choke", {}));
        }
    return p;
}

// ---------------- the engine ----------------
class Engine
{
public:
    void prepare (double sampleRate) { sr = sampleRate; for (auto& h : hits) h.on = false; SampleBank::get().requestRate (sr); }

    // web voiceHit(v, midi, t, vel, o): pad = a kit pad's trims (or nullptr); m = the 6 macros
    void trigger (const Voice& v, int midi, double vel, const Macro& m0, const Pad* pad, int offset = 0)
    {
        Macro m = m0; int choke = v.choke; double gl = 1, gr = 1, ds = 0, rs = 0;
        if (pad)
        {
            m.tune += pad->tune; m.decay *= pad->decay; m.tone += pad->tone; m.level *= pad->lvl; choke = pad->choke; ds = pad->ds; rs = pad->rs;
            const double pn = juce::jlimit (-1.0, 1.0, pad->pan); gl = std::sqrt (2.0) * std::cos ((pn + 1) * juce::MathConstants<double>::pi / 4); gr = std::sqrt (2.0) * std::sin ((pn + 1) * juce::MathConstants<double>::pi / 4);   // constant power like Logic's mono pan: centre unchanged, hard pan +3 dB
        }
        Hit* h = nullptr;
        for (auto& x : hits) if (! x.on) { h = &x; break; }
        if (! h) { h = &hits[0]; for (auto& x : hits) if (x.order < h->order) h = &x; }
        if (choke)      // CHOKE: the ring of the group's last hit fades in ~6 ms (like closing the hats)
            for (auto& x : hits) if (x.on && &x != h && x.choke == choke && ! x.choked) { x.choked = true; x.chokeIn = offset; }      // starts fading when the new hit starts
        build (*h, v, midi, vel, m);
        h->choke = choke; h->choked = false; h->chokeG = 1; h->gl = gl; h->gr = gr; h->ds = ds; h->rs = rs; h->order = ++order;
        h->t = -offset / sr;
    }

    void render (float* mid, float* side, int num, float* dsend = nullptr, float* rsend = nullptr)       // adds into mid (and side when a pad is panned), and into the echo / reverb send buses
    {
        const double cc = std::exp (-1.0 / (.006 * sr));
        for (auto& h : hits)
        {
            if (! h.on) continue;
            for (int i = 0; i < num; ++i)
            {
                const double t = h.t; h.t += 1.0 / sr;
                if (t < 0) continue;
                double s = 0, tb = 0;
                for (int c = 0; c < h.n; ++c)
                {
                    auto& C = h.ch[(size_t) c];
                    if (t >= C.end) continue;
                    double x = 0;
                    for (int k = 0; k < C.nOsc; ++k) if (t < C.osc[(size_t) k].end) x += C.osc[(size_t) k].tick (t, sr);
                    if (C.noise && t < C.noiseEnd) x += rng.nextDouble() * 2 - 1;
                    if (C.smp && t < C.sEnd)
                    {
                        const int i0 = (int) C.sPos;
                        if (i0 + 1 < C.sLen) { const double f = C.sPos - i0; x += C.smp[i0] + (C.smp[i0 + 1] - C.smp[i0]) * f; }
                        C.sPos += C.sInc;
                    }
                    for (int k = 0; k < C.nF; ++k) x = C.flt[(size_t) k].process (x);
                    x *= C.gain.tick (t);
                    if (C.toneBus) tb += x; else s += x;
                }
                if (h.drive > 0) tb = std::tanh (juce::jlimit (-1.0, 1.0, tb) * h.drive) / std::tanh (h.drive);     // the WaveShaper on the TONE sum
                s = (s + tb) * h.level;
                if (h.choked) { if (h.chokeIn > 0) --h.chokeIn; else h.chokeG *= cc; s *= h.chokeG; }
                mid[i] += (float) (s * .5 * (h.gl + h.gr));
                if (h.gl != h.gr) side[i] += (float) (s * .5 * (h.gl - h.gr));
                if (dsend && h.ds > 0) dsend[i] += (float) (s * h.ds);       // web: the hit's gain -> a gain of ds -> each delay line's input (after the synth's own send)
                if (rsend && h.rs > 0) rsend[i] += (float) (s * h.rs);
                if (t > h.end || (h.choked && h.chokeG < 1e-5)) { h.on = false; break; }
            }
        }
    }

private:
    struct Chain
    {
        std::array<Osc, 6> osc; int nOsc = 0;
        bool noise = false; double noiseEnd = 0;
        const float* smp = nullptr; int sLen = 0; double sPos = 0, sInc = 0, sEnd = 0;
        std::array<Biquad, 2> flt; int nF = 0;
        Auto gain; double end = 0; bool toneBus = false;
    };
    struct Hit
    {
        std::array<Chain, 44> ch; int n = 0;
        double level = 1, t = 0, end = 0, drive = 0, gl = 1, gr = 1, ds = 0, rs = 0, chokeG = 1; int choke = 0, chokeIn = 0; bool on = false, choked = false; uint64_t order = 0;
        std::shared_ptr<const SampleBank::AtRate> hold;      // keeps the resampled set alive while this hit plays it
    };
    double sr = 48000; uint64_t order = 0;
    std::array<Hit, 32> hits;
    juce::Random rng { 808 };

    Chain& chain (Hit& h)
    {
        auto& c = h.ch[(size_t) h.n++]; c.nOsc = 0; c.noise = false; c.smp = nullptr; c.nF = 0; c.end = 0; c.toneBus = false; c.gain.reset (0, sr); return c;
    }
    Osc& osc (Chain& c, int w, double f, double end)
    { auto& o = c.osc[(size_t) c.nOsc++]; o.w = (drums::Wave) w; o.ph = 0; o.end = end; o.f.reset (f, sr); o.f.add (Auto::Set, f, 0); c.end = std::max (c.end, end); return o; }
    void filt (Chain& c, int type, double f, double q) { c.flt[(size_t) c.nF++].make (type, f, q, sr); }
    static void done (Chain& c) { c.gain.start(); for (int k = 0; k < c.nOsc; ++k) c.osc[(size_t) k].f.start(); }

    void build (Hit& h, const Voice& v, int midi, double vel, const Macro& m)
    {
        h.n = 0; h.on = true; h.level = vel * v.level * m.level;
        const double tm = std::pow (2.0, m.tune / 12.0);
        const double fm = tm * (v.key ? std::pow (2.0, juce::jlimit (-24, 24, midi - 60) / 12.0) : 1.0), br = std::pow (2.0, m.tone), ds = m.decay;
        auto F = [&] (double f) { return juce::jlimit (20.0, 20000.0, f * br); };
        auto env = [&] (Auto& g, double peak, double atk, double tau, const Metal* s2)
        {
            g.add (Auto::Set, 0, 0); g.add (Auto::Lin, peak, atk);
            if (s2 && s2->s2) { g.add (Auto::Target, peak * s2->s2lvl, atk, tau * ds); g.add (Auto::Target, 0, s2->s2at, s2->s2tau * ds); }
            else g.add (Auto::Target, 0, atk, tau * ds);
        };
        auto until = [&] (double atk, double tau, const Metal* s2)
        { return std::min (8.0, (s2 && s2->s2) ? s2->s2at + s2->s2tau * ds * 12 : atk + tau * ds * 12) + .01; };

        h.drive = v.nt > 0 ? v.drive + m.drive : 0;
        // TONE
        for (int i = 0; i < v.nt; ++i)
        {
            const auto& o = v.tone[i]; auto& c = chain (h); c.toneBus = true;
            const double end = until (o.atk, o.tau, nullptr);
            auto& os = osc (c, o.w, o.p[0] * fm, end);
            if (o.p[1] > 0 && o.p[1] != o.p[0]) os.f.add (Auto::Exp, o.p[1] * fm, o.p[2]);
            if (o.p[3] > 0) os.f.add (Auto::Exp, o.p[3] * fm, o.p[4]);
            if (o.hpf > 0) filt (c, drums::HP, F (o.hpf), .7);
            env (c.gain, o.lvl, o.atk, o.tau, nullptr); done (c);
        }
        // NOISE: noise -> HPF -> LP/BP -> envelope (or the clap's bursts)
        for (int i = 0; i < v.nn; ++i)
        {
            const auto& n = v.noise[i]; auto& c = chain (h); const double lv = n.lvl * m.snap;
            if (n.hpf > 0) filt (c, drums::HP, F (n.hpf), .7);
            if (n.f2 >= 0) filt (c, n.f2, F (n.f2hz), n.f2q);
            double end;
            if (n.burst)
            {
                auto& g = c.gain; const double t0 = n.bn * n.bsp; g.add (Auto::Set, 0, 0);
                for (int k = 0; k < n.bn; ++k) { g.add (Auto::Set, lv, k * n.bsp); g.add (Auto::Target, lv * n.bfloor, k * n.bsp + .001, n.btau); }
                g.add (Auto::Set, lv * n.btail, t0); g.add (Auto::Target, 0, t0 + .001, n.tau * ds);
                end = std::min (8.0, t0 + n.tau * ds * 12) + .01;
            }
            else { env (c.gain, lv, n.atk, n.tau, nullptr); end = until (n.atk, n.tau, nullptr); }
            c.noise = true; c.noiseEnd = end; c.end = std::max (c.end, end); done (c);
        }
        // METAL: squares -> BPF -> HPF -> envelope (optional second stage)
        if (v.metal.on)
        {
            static const double k808[6] = { 205.3, 304.4, 369.6, 522.7, 540, 800 }, kCow[2] = { 540, 800 };
            const auto& M = v.metal; auto& c = chain (h); const double end = until (M.atk, M.tau, &M);
            const double* fs = M.cow ? kCow : k808; const int nf = M.cow ? 2 : 6;
            for (int k = 0; k < nf; ++k) osc (c, drums::Square, fs[k] * M.mult * tm, end);
            filt (c, drums::BP, F (M.bpf), M.bq);
            if (M.hpf > 0) filt (c, drums::HP, F (M.hpf), .7);
            env (c.gain, M.lvl, M.atk, M.tau, &M); done (c);
        }
        // SAMPLE: recording -> HPF -> LPF -> envelope; Tune = playback speed
        if (v.sample.idx >= 0)
        {
            auto& bank = SampleBank::get(); const auto& S = v.sample;
            if (bank.ready.load() && ! bank.data[S.idx].empty())
            {
                auto& c = chain (h);
                const auto ar = bank.atRate (sr);      // resampled to this rate (falls back to the file's rate while that is still being built)
                if (ar) h.hold = ar;
                const auto& d = ar ? ar->d[S.idx] : bank.data[S.idx];
                c.smp = d.data(); c.sLen = (int) d.size(); c.sPos = 0; c.sInc = (ar ? 1.0 : bank.rate[S.idx] / sr) * fm * (S.rate > 0 ? S.rate : 1);
                const double dur = d.size() / (ar ? sr : bank.rate[S.idx]);      // the buffer's own length (the web's buf.duration, at its decoded rate)
                c.sEnd = std::min (dur, until (S.atk, S.tau, nullptr)); c.end = c.sEnd;
                if (S.hpf > 0) filt (c, drums::HP, F (S.hpf), .7);
                filt (c, drums::LP, F (S.lpf > 0 ? S.lpf : 20000), .7);
                env (c.gain, S.lvl, S.atk, S.tau, nullptr); done (c);
            }
        }
        // CLICK
        if (v.click.on)
        {
            const auto& C = v.click;
            if (C.pulse > 0) { auto& c = chain (h); osc (c, drums::Square, C.phz * tm, .01); filt (c, drums::LP, F (3000), .7); env (c.gain, C.pulse * m.snap, .001, C.ptau, nullptr); done (c); }
            if (C.tick > 0)  { auto& c = chain (h); c.noise = true; c.noiseEnd = .04; c.end = .04; filt (c, drums::HP, F (2500), .7); env (c.gain, C.tick * m.snap, .001, C.ttau, nullptr); done (c); }
        }
        h.end = 0; for (int c = 0; c < h.n; ++c) h.end = std::max (h.end, h.ch[(size_t) c].end);
        h.end += .02;
    }
};
} // namespace dvoice
