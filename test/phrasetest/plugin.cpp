// The plugin with the DAW stopped: loop and sequencer run on their own; the DAW takes over when it plays.
#include "../../Source/PluginProcessor.h"
#include <cstdio>
using namespace juce;
struct Head : AudioPlayHead
{
    bool playing = false; double ppq = 0;
    Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setIsPlaying (playing); p.setBpm (120.0); p.setPpqPosition (ppq); return p; }
};
int pluginChecks()
{
    setvbuf (stdout, nullptr, _IONBF, 0); ScopedJuceInitialiser_GUI gui; int bad = 0; std::printf ("start\n");
    auto check = [&] (const char* name, bool ok) { bad += ! ok; std::printf ("%s plugin: %s\n", ok ? "PASS" : "FAIL", name); };
    std::printf ("gui ok\n"); auto pp = std::make_unique<DubChordsProcessor>(); auto& p = *pp; std::printf ("proc ok\n"); Head h; p.setPlayHead (&h); p.setPlayConfigDetails (0, 2, 48000, 512); p.prepareToPlay (48000, 512);
    AudioBuffer<float> b (2, 512); MidiBuffer m;
    auto run = [&] (double secs) { for (int i = 0; i < (int) (secs * 48000 / 512); ++i) { b.clear(); m.clear(); p.processBlock (b, m); if (h.playing) h.ppq += 512 * 2.0 / 48000; } };
    auto seq = [&] (bool on) { p.apvts.getParameter ("seqOn")->setValueNotifyingHost (on ? 1.0f : 0.0f); };
    auto notes = [&] { return p.notesPlayed(); };

    run (.2); auto n = notes(); seq (true); run (4);
    check ("DAW stopped: sequencer PLAY runs", notes() > n);
    p.looper.request (1, false); run (10);
    check ("DAW stopped: LOOP records a take", p.looper.count.load() == 1);
    h.playing = true; run (3);
    check ("DAW plays: loop plays along", p.looper.playing.load() && p.looper.count.load() == 1);
    h.playing = false; run (.2); n = notes(); run (4);
    check ("DAW stops: loop stops", ! p.looper.playing.load());
    check ("DAW stops: sequencer stays quiet", notes() == n);
    h.playing = true; run (1);
    check ("DAW plays again: the loop comes back", p.looper.playing.load());
    p.looper.request (1, true); run (.3); h.playing = false; run (.3);
    check ("DAW stopped during a take: take cancelled", p.looper.state.load() == HostLooper::Idle && p.looper.count.load() == 1);
    p.looper.userPlay (true); run (.3);
    check ("DAW stopped: loop PLAY runs it", p.looper.wantsClock());
    { auto q = std::make_unique<DubChordsProcessor>(); check ("opening sound: new instance", q->isOpeningSound());
      MemoryBlock st; q->getStateInformation (st);
      auto r = std::make_unique<DubChordsProcessor>(); r->setStateInformation (st.getData(), (int) st.getSize()); check ("opening sound: a restored song keeps its own", ! r->isOpeningSound());
      auto* f1 = q->apvts.getParameter ("dFb"); f1->setValueNotifyingHost (f1->getValue() > .5f ? .1f : .9f); check ("opening sound: not after a knob moved", ! q->isOpeningSound()); }
    {   // ❄ FREEZE: the hidden copy renders the pattern faster than real time, and it sounds like the engine itself
        auto q = std::make_unique<DubChordsProcessor> (true); q->setPlayConfigDetails (0, 2, 48000, 512); q->prepareToPlay (48000, 512);
        std::vector<float> L, R; double beats = 0, tempo = 0;
        const double t0 = Time::getMillisecondCounterHiRes();
        auto c = q->freezeCopy(); const bool ok = c->renderFreeze (0, L, R, beats, tempo);
        const double ms = Time::getMillisecondCounterHiRes() - t0, secsOfSound = 2 * beats * 60.0 / tempo;
        std::printf ("freeze: %.2f beats at %.1f BPM, %.0f ms for %.1f s of sound (%.0fx real time)\n", beats, tempo, ms, secsOfSound, secsOfSound * 1000.0 / ms);
        check ("freeze: renders the pattern", ok && beats > 0 && (int) L.size() == (int) std::lround (beats * 48000 * 60.0 / tempo));
        check ("freeze: faster than real time", ms < secsOfSound * 1000.0);
        auto rms = [] (const float* x, size_t n) { double e = 0; for (size_t i = 0; i < n; ++i) e += x[i] * x[i]; return std::sqrt (e / (double) juce::jmax ((size_t) 1, n)); };
        {   // the same pattern played live by the engine itself (2nd pass), as LOOP would record it
            auto z = q->freezeCopy(); AudioBuffer<float> bb (2, 512); MidiBuffer mm; std::vector<float> lv;
            const size_t N = L.size(); while (lv.size() < 2 * N + 48000) { bb.clear(); z->processBlock (bb, mm); lv.insert (lv.end(), bb.getReadPointer (0), bb.getReadPointer (0) + 512); }
            const double a = rms (L.data(), N), b = rms (lv.data() + N, N), db = 20 * std::log10 (a / juce::jmax (1e-9, b));
            std::printf ("freeze vs live: %.2f dB\n", db); check ("freeze: same loudness as live (within 1 dB)", std::abs (db) < 1.0);
        }
        HostLooper& lo = q->looper; const int N = (int) L.size();
        check ("freeze: first layer sets the loop", lo.addFrozen (L, R, beats, tempo, -1) == 1 && lo.count.load() == 1 && std::abs (lo.loopLength() - beats) < 1e-9);
        std::vector<float> L2 (2 * L.size(), .1f), R2 = L2;
        check ("freeze: a 2x longer pattern grows the loop", lo.addFrozen (L2, R2, 2 * beats, tempo, -1) == 2 && lo.count.load() == 2 && std::abs (lo.loopLength() - 2 * beats) < 1e-9);
        check ("freeze: old layer repeats twice", lo.layer (0)->N == 2 * N && lo.layer (0)->d[0][(size_t) N + 1000] == lo.layer (0)->d[0][1000]);
        const auto* second = lo.layer (1);
        check ("freeze: a frozen layer goes back in its slot", lo.addFrozen (L2, R2, 2 * beats, tempo, 0) == 1 && lo.count.load() == 3 && lo.layer (1)->d[0][5] == L[5]);
        check ("⋯ DELETE removes that layer", lo.removeAt (2) && lo.count.load() == 2);
        lo.undo(); check ("UNDO brings the deleted layer back in its place", lo.count.load() == 3 && lo.layer (2) == second);
        lo.undo(); check ("UNDO again removes the last layer", lo.count.load() == 2);
    }
    return bad;
}
