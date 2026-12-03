// Juno fit: for each built-in preset, find the Juno-view settings (one ADSR for filter + amp, cutoff, env amount, level, VCA Env/Gate)
// that sound closest to the original patch, by rendering both with the plugin's own engine and comparing loudness per frequency band over time
// (a short 0.25 s hit and a held 1.2 s chord, each with its release). Delay and reverb are off on both sides (the Juno view keeps them as they are).
// Usage: JunoFit <in.json from the page export> <out.json> [shard] [shards]
#include "../../Source/PluginProcessor.h"
#include <juce_dsp/juce_dsp.h>
#include <cstdio>
#include <cmath>
using namespace juce;

static constexpr double SR = 48000.0; static constexpr int BLK = 480, HOP = 480, NFFT = 2048, NB = 24;
using Spec = std::vector<std::array<float, NB>>;

static void applyMap (DubChordsProcessor& p, const var& m)
{
    if (auto* o = m.getDynamicObject())
        for (auto& kv : o->getProperties())
        {
            auto* prm = p.apvts.getParameter (kv.name.toString()); if (! prm) continue;
            if (auto* ch = dynamic_cast<AudioParameterChoice*> (prm)) { const int i = ch->choices.indexOf (kv.value.toString()); if (i >= 0) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i)); }
            else if (dynamic_cast<AudioParameterBool*> (prm)) prm->setValueNotifyingHost ((bool) kv.value ? 1.0f : 0.0f);
            else if (auto* r = dynamic_cast<RangedAudioParameter*> (prm)) prm->setValueNotifyingHost (r->convertTo0to1 ((float) (double) kv.value));
        }
}

static DubChordsProcessor* gProc = nullptr;      // one instance, reset by prepareToPlay before every render (a new one per render was far too slow)
static Spec render (const var& params, double hold)
{
    auto& p = *gProc;
    applyMap (p, params);
    for (auto* k : { "dMix", "rMix", "seqOn", "arpOn" }) if (auto* prm = p.apvts.getParameter (k)) prm->setValueNotifyingHost (0.0f);
    p.setPlayConfigDetails (0, 2, SR, BLK); p.prepareToPlay (SR, BLK);
    AudioBuffer<float> buf (2, BLK); MidiBuffer midi;
    const int total = (int) ((hold + 0.8) * SR), offAt = (int) (hold * SR);
    std::vector<float> mono; mono.reserve ((size_t) total + NFFT);
    for (int i = 0; i < 4; ++i) { buf.clear(); midi.clear(); p.processBlock (buf, midi); }      // let smoothed values settle
    for (int pos = 0; pos < total; pos += BLK)
    {
        buf.clear(); midi.clear();
        if (pos == 0) midi.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 0);
        if (offAt >= pos && offAt < pos + BLK) midi.addEvent (MidiMessage::noteOff (1, 60), offAt - pos);
        p.processBlock (buf, midi);
        for (int i = 0; i < BLK; ++i) mono.push_back (0.5f * (buf.getSample (0, i) + buf.getSample (1, i)));
    }
    static thread_local dsp::FFT fft (11); static thread_local std::vector<float> win;
    if (win.empty()) { win.resize (NFFT); for (int i = 0; i < NFFT; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2 * MathConstants<float>::pi * i / NFFT); }
    static thread_local std::array<int, NB + 1> edge {};
    if (edge[NB] == 0) for (int b = 0; b <= NB; ++b) edge[(size_t) b] = (int) std::lround (40.0 * std::pow (16000.0 / 40.0, b / (double) NB) * NFFT / SR);
    Spec out; std::vector<float> f ((size_t) NFFT * 2);
    for (int s = 0; s + NFFT <= (int) mono.size(); s += HOP)
    {
        std::fill (f.begin(), f.end(), 0.0f);
        for (int i = 0; i < NFFT; ++i) f[(size_t) i] = mono[(size_t) (s + i)] * win[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (f.data());
        std::array<float, NB> e {};
        for (int b = 0; b < NB; ++b) { double sum = 1e-12; for (int k = edge[(size_t) b]; k < std::max (edge[(size_t) b] + 1, edge[(size_t) b + 1]); ++k) sum += (double) f[(size_t) k] * f[(size_t) k]; e[(size_t) b] = (float) (10 * std::log10 (sum)); }
        out.push_back (e);
    }
    return out;
}

// average band-level difference in dB over the frames where either sound is within 50 dB of the louder one's peak; quiet bands are floored 60 dB under the frame's peak
static double dist (const Spec& a, const Spec& b)
{
    float pk = -300; for (auto& fr : a) for (float v : fr) pk = std::max (pk, v); for (auto& fr : b) for (float v : fr) pk = std::max (pk, v);
    double d = 0; int n = 0;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
    {
        float ma = -300, mb = -300; for (int k = 0; k < NB; ++k) { ma = std::max (ma, a[i][(size_t) k]); mb = std::max (mb, b[i][(size_t) k]); }
        if (std::max (ma, mb) < pk - 50) continue;
        const float fl = std::max (ma, mb) - 60; double s = 0;
        for (int k = 0; k < NB; ++k) s += std::abs (std::max (a[i][(size_t) k], fl) - std::max (b[i][(size_t) k], fl));
        d += s / NB; ++n;
    }
    return n ? d / n : 999.0;
}

struct Fit { double aA, aD, aS, aR, fc, famt, g; bool gate; };
static var withFit (const var& juno, const Fit& f)
{
    auto* o = juno.getDynamicObject()->clone().release(); var v (o);
    for (auto [k, x] : { std::pair<const char*, double> { "aA", f.aA }, { "aD", f.aD }, { "aS", f.aS }, { "aR", f.aR } }) { o->setProperty (k, x); o->setProperty (String ("f") + String (k).substring (1), x); }
    o->setProperty ("fc", f.fc); o->setProperty ("famt", f.famt); o->setProperty ("vcaMode", f.gate ? "Gate" : "Env");
    for (auto* k : { "o1l", "o2l", "subL" }) o->setProperty (k, jlimit (0.0, 1.0, (double) juno.getProperty (k, 0.0) * f.g));
    return v;
}
static std::array<double, 7> toX (const Fit& f) { return { std::log (f.aA), std::log (f.aD), f.aS, std::log (f.aR), std::log (f.fc), f.famt, std::log (f.g) }; }
static Fit fromX (const std::array<double, 7>& x, bool gate)
{ return { jlimit (.001, 3.0, std::exp (x[0])), jlimit (.01, 4.0, std::exp (x[1])), jlimit (0.0, 1.0, x[2]), jlimit (.01, 5.0, std::exp (x[3])), jlimit (40.0, 16000.0, std::exp (x[4])), jlimit (-6.0, 6.0, x[5]), jlimit (.3, 2.0, std::exp (x[6])), gate }; }

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc < 3) { printf ("usage: JunoFit in.json out.json [shard shards]\n"); return 2; }
    const int shard = argc > 3 ? atoi (argv[3]) : 0, shards = argc > 4 ? atoi (argv[4]) : 1, iters = getenv ("JUNOFIT_ITERS") ? atoi (getenv ("JUNOFIT_ITERS")) : 150;      // JUNOFIT_ITERS=0: only measure ("before")
    const var all = JSON::parse (File (argv[1]));
    auto proc = std::make_unique<DubChordsProcessor>(); gProc = proc.get();      // on the heap: the processor is too big for the main thread stack
    if (getenv ("JUNOFIT_TIME")) { const auto t0 = Time::getMillisecondCounterHiRes(); for (int i = 0; i < 10; ++i) render (all[0]["normal"], 1.2); printf ("one 2 s render: %.1f ms\n", (Time::getMillisecondCounterHiRes() - t0) / 10); return 0; }
    Array<var> results;
    for (int idx = shard; idx < all.size(); idx += shards)
    {
        const var e = all[idx], normal = e["normal"], juno = e["juno"];
        const Spec r1 = render (normal, .25), r2 = render (normal, 1.2);
        auto cost = [&] (const var& prm) { return 0.5 * (dist (r1, render (prm, .25)) + dist (r2, render (prm, 1.2))); };
        const double base = cost (juno);
        Fit best { (double) juno["aA"], (double) juno["aD"], (double) juno["aS"], (double) juno["aR"], (double) juno["fc"], (double) juno["famt"], 1.0, juno["vcaMode"].toString() == "Gate" };
        double bestC = base;
        const Fit starts[2] = { best, { (double) normal["fA"], (double) normal["fD"], (double) normal["fS"], (double) normal["fR"], (double) juno["fc"], (double) normal["famt"], 1.0, true } };
        for (int si = 0; si < 2; ++si)       // Nelder-Mead from the current translation (its own VCA mode) and from the Juno trick (filter env, VCA Gate)
        {
            const bool gate = starts[si].gate; const std::array<double, 7> step { .7, .5, .2, .5, .35, 1.0, .25 };
            std::vector<std::array<double, 7>> sx (8); std::vector<double> sc (8);
            sx[0] = toX (starts[si]); for (int k = 0; k < 7; ++k) { sx[(size_t) k + 1] = sx[0]; sx[(size_t) k + 1][(size_t) k] += step[(size_t) k]; }
            auto ev = [&] (const std::array<double, 7>& x) { const Fit f = fromX (x, gate); const double c = cost (withFit (juno, f)); if (c < bestC) { bestC = c; best = f; } return c; };
            for (int k = 0; k < 8; ++k) sc[(size_t) k] = ev (sx[(size_t) k]);
            for (int it = 0; it < iters; ++it)
            {
                std::vector<int> o (8); for (int k = 0; k < 8; ++k) o[(size_t) k] = k; std::sort (o.begin(), o.end(), [&] (int a, int b) { return sc[(size_t) a] < sc[(size_t) b]; });
                const int hi = o[7], nh = o[6], lo = o[0]; std::array<double, 7> c {};
                for (int k = 0; k < 7; ++k) { double s = 0; for (int j = 0; j < 7; ++j) s += sx[(size_t) o[(size_t) j]][(size_t) k]; c[(size_t) k] = s / 7; }
                auto lerp = [&] (double t) { std::array<double, 7> x {}; for (int k = 0; k < 7; ++k) x[(size_t) k] = c[(size_t) k] + t * (sx[(size_t) hi][(size_t) k] - c[(size_t) k]); return x; };
                auto xr = lerp (-1); double cr = ev (xr);
                if (cr < sc[(size_t) lo]) { auto xe = lerp (-2); double ce = ev (xe); if (ce < cr) { sx[(size_t) hi] = xe; sc[(size_t) hi] = ce; } else { sx[(size_t) hi] = xr; sc[(size_t) hi] = cr; } }
                else if (cr < sc[(size_t) nh]) { sx[(size_t) hi] = xr; sc[(size_t) hi] = cr; }
                else { auto xc = lerp (.5); double cc = ev (xc);
                       if (cc < sc[(size_t) hi]) { sx[(size_t) hi] = xc; sc[(size_t) hi] = cc; }
                       else for (int k = 1; k < 8; ++k) { auto& x = sx[(size_t) o[(size_t) k]]; for (int j = 0; j < 7; ++j) x[(size_t) j] = sx[(size_t) lo][(size_t) j] + .5 * (x[(size_t) j] - sx[(size_t) lo][(size_t) j]); sc[(size_t) o[(size_t) k]] = ev (x); } }
            }
        }
        auto* o = new DynamicObject(); o->setProperty ("key", e["key"]); o->setProperty ("name", e["name"]); o->setProperty ("bank", e["bank"]);
        o->setProperty ("before", base); o->setProperty ("after", bestC);
        auto* f = new DynamicObject(); f->setProperty ("aA", best.aA); f->setProperty ("aD", best.aD); f->setProperty ("aS", best.aS); f->setProperty ("aR", best.aR);
        f->setProperty ("fc", best.fc); f->setProperty ("famt", best.famt); f->setProperty ("vcaMode", best.gate ? "Gate" : "Env"); f->setProperty ("g", best.g);
        o->setProperty ("fit", var (f)); results.add (var (o));
        printf ("%-4s %-30s %5.2f -> %5.2f dB %s\n", e["bank"].toString().toRawUTF8(), e["name"].toString().substring (0, 30).toRawUTF8(), base, bestC, best.gate ? "Gate" : "Env"); fflush (stdout);
        File (argv[2]).replaceWithText (JSON::toString (var (results)));
    }
    return 0;
}
