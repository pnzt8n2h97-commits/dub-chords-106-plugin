// Offline check of DrumVoice.h against the web app: reads cases (JSON lines {name, prog, midi}), renders 3 s at 48 kHz, prints dB per 10 ms window.
#include "../../Source/DrumVoice.h"
#include <iostream>
#include <thread>
int main (int argc, char** argv)
{
    auto& bank = dvoice::SampleBank::get();
    while (! bank.ready.load()) std::this_thread::sleep_for (std::chrono::milliseconds (10));
    bank.requestRate (48000); while (! bank.atRate (48000)) std::this_thread::sleep_for (std::chrono::milliseconds (10));
    for (int i = 0; i < dvoice::kNumSamples; ++i) std::cerr << dvoice::kSampleIds[i] << " " << bank.data[i].size() << " first " << bank.data[i][0] << " " << bank.data[i][1] << " " << bank.data[i][2] << "\n";
    if (argc > 2) { juce::String o; for (int k = 0; k < 4000; ++k) o << bank.atRate (48000)->d[0][(size_t) k] << "\n"; juce::File (argv[2]).replaceWithText (o); }   // DUMP
    if (argc < 2)      // self-check: a kit pad's ECHO / REVERB send = the hit x ds / rs on the send buses, 0 = nothing
    {
        auto prog = dvoice::parseProgram (R"({"kit":true,"pads":[{"v":{"tone":[{"w":"sine","lvl":1,"atk":0.001,"tau":0.2,"p":[200,200,0.05,0,0]}]},"ds":0.5,"rs":0},{"v":{"tone":[{"w":"sine","lvl":1,"atk":0.001,"tau":0.2,"p":[200,200,0.05,0,0]}]}}]})");
        for (int pad = 0; pad < 2; ++pad)
        {
            dvoice::Engine e; e.prepare (48000); const int N = 24000;
            std::vector<float> mid (N, 0), side (N, 0), d (N, 0), r (N, 0);
            e.trigger (prog->pads[pad].v, 60, .9, dvoice::Macro(), &prog->pads[pad], 0);
            e.render (mid.data(), side.data(), N, d.data(), r.data());
            double sm = 0, sd = 0, sr = 0; for (int i = 0; i < N; ++i) { sm += std::abs (mid[(size_t) i]); sd += std::abs (d[(size_t) i]); sr += std::abs (r[(size_t) i]); }
            const bool ok = sm > 1 && (pad == 0 ? std::abs (sd / sm - .5) < 1e-3 : sd == 0) && sr == 0;
            std::cout << "pad " << pad << " mid " << sm << " echo " << sd << " reverb " << sr << (ok ? " OK" : " FAIL") << "\n";
            if (! ok) return 1;
        }
        return 0;
    }
    const juce::StringArray lines = juce::StringArray::fromLines (juce::File (argv[1]).loadFileAsString());
    juce::Array<juce::var> out;
    for (auto& ln : lines)
    {
        if (ln.trim().isEmpty()) continue;
        const auto c = juce::JSON::parse (ln);
        auto prog = dvoice::parseProgram (juce::JSON::toString (c.getProperty ("prog", {})));
        const int midi = c.getProperty ("midi", 60);
        dvoice::Engine e; const double sr = 48000; e.prepare (sr);
        const int N = (int) (sr * 3), off = (int) (.05 * sr);
        std::vector<float> mid ((size_t) N, 0), side ((size_t) N, 0);
        const dvoice::Macro m;
        if (prog->kit) { auto& p = prog->pads[midi % 12]; if (p.has && p.on) e.trigger (p.v, 60, std::max (0.0, .9 + (.9 - .9) * p.vs), m, &p, off); }
        else e.trigger (prog->one, midi, .9, m, nullptr, off);
        for (int a = 0; a < N; a += 512) e.render (mid.data() + a, side.data() + a, std::min (512, N - a));
        juce::Array<juce::var> w;
        for (int a = off; a + 480 < N; a += 480) { double s = 0; for (int i = a; i < a + 480; ++i) { const double v = mid[(size_t) i]; s += v * v; } w.add (10 * std::log10 (s / 480 + 1e-14)); }
        auto* o = new juce::DynamicObject(); o->setProperty ("name", c.getProperty ("name", {})); o->setProperty ("w", w); out.add (juce::var (o));
    }
    std::cout << juce::JSON::toString (out, true) << std::endl;
    return 0;
}
