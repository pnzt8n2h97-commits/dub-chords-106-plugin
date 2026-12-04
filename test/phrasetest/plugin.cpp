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
    return bad;
}
