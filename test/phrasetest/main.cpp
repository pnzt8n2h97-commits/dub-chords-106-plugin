// The sequencer started while a loop plays must put step 1 where the loop comes round (web seqTick).
#include "../../Source/DubSynth.h"
#include <cstdio>
#include "../../Source/HostLooper.h"
#include <memory>
static double firstNote (double startPpq, double loopOrg, double loopBeats)
{
    auto s = std::make_unique<DubSynth>(); DubParams::Settings set; set.v[DubParams::seqOn] = 1; s->prepare (48000, set);
    ArpPattern a; auto p = std::make_unique<SeqPattern>(); auto sl = std::make_unique<SeqSlots>(); s->setPatterns (a, *p, *sl);
    float o[64], sd[64]; const double bpm = 120, inc = 64 * bpm / 60.0 / 48000;
    for (double q = startPpq; q < startPpq + 40; q += inc)
    {
        s->setLoop (loopOrg, loopBeats); s->setTransport (q, bpm, true, 4); s->render (o, sd, 64);
        if (s->notesStarted.load() > 0) return q;
    }
    return -1;
}
// loop recorder in the app on its own, against the web: returns the loop origin
static void run (HostLooper& l, double& q, double until, bool play)
{
    float L[512] {}, R[512] {}; const double inc = 512 * 120 / 60.0 / 48000;
    for (; q < until; q += inc) { for (int i = 0; i < 512; ++i) L[i] = R[i] = .2f; l.process (L, R, 512, q, 120, 4, play); }
}
int pluginChecks();
int main()
{
    int bad = 0;
    auto check = [&] (const char* name, double got, double want) { const bool ok = std::abs (got - want) < .01; bad += ! ok; std::printf ("%s %s: first note at %.3f, want %.3f\n", ok ? "PASS" : "FAIL", name, got, want); };
    check ("loop playing, started in bar 2", firstNote (5.0, 0, 16), 16);
    check ("loop playing, origin not 0", firstNote (9.0, 4, 16), 20);
    check ("started on the loop start", firstNote (16.0, 0, 16), 16);
    check ("no loop: from the bar line as before", firstNote (4.0, 0, 0), 4);
    {
        auto l = std::make_unique<HostLooper>(); l->prepare (48000); l->freeClock.store (true);
        double q = 5.0; l->setPattern (0, 8);                      // a 2-bar pattern is running
        l->request (1, false); run (*l, q, 30, true);
        double org = 0; const double len = l->playingLoop (org);
        check ("first loop starts on the pattern's step 1", len > 0 ? org : -1, 16);
        run (*l, q, 31, false); q = 37.0; run (*l, q, 38, true);   // loop STOP, then PLAY, the pattern kept running
        l->playingLoop (org); check ("loop STOP then PLAY keeps its place", org, 16);
        run (*l, q, 39, false); l->clockReset(); q = 0; run (*l, q, 1, true);
        l->playingLoop (org); check ("both stopped, then PLAY: from the top", org, 0);
    }
    bad += pluginChecks();
    return bad;
}
