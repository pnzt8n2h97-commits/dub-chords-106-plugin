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
    {   // IN SCALE: C major snaps C# down to C and leaves E; off or drums = untouched; a saved song keeps it
        auto s = std::make_unique<DubSynth>(); DubParams::Settings set; set.v[DubParams::chordOn] = 0; set.v[DubParams::scale] = 7; set.v[DubParams::rootKey] = 0; s->prepare (48000, set);
        check ("IN SCALE off: C# stays", s->snapNote (61) == 61); s->inScale.store (true);
        check ("IN SCALE on: C# plays C, F# plays F, E stays", s->snapNote (61) == 60 && s->snapNote (66) == 65 && s->snapNote (64) == 64);
        set.v[DubParams::drum] = 1; s->setSettings (set); check ("IN SCALE: drums untouched", s->snapNote (61) == 61);
        auto q = std::make_unique<DubChordsProcessor>(), r = std::make_unique<DubChordsProcessor>(); q->setInScale (true); MemoryBlock st; q->getStateInformation (st);
        r->setStateInformation (st.getData(), (int) st.getSize()); check ("IN SCALE: saved with the song", r->getInScale());
    }
    {   // loop ECHO, dotted 1/8 at 120 BPM: STEREO answers after .375 s left and .5 s right; without a partner time both ears are the same
        auto firstEcho = [] (double rBeats, int ear)
        {
            auto d = std::make_unique<DubDelay>(); DubDelay::Settings s; s.mode = 1; s.div = 2; s.rBeats = rBeats; s.width = 1; s.mix = 1; s.tone = 8000; s.bpm = 120; d->prepare (48000, s);
            std::vector<float> in (48000, 0.0f), l (48000), r (48000); in[0] = 1; d->process (in.data(), in.data(), l.data(), r.data(), 48000);
            auto& o = ear == 0 ? l : r; float top = 0; for (float x : o) top = juce::jmax (top, std::abs (x));
            for (size_t k = 0; k < o.size(); ++k) if (std::abs (o[k]) > top * .5f) return (double) k / 48000; return -1.0;
        };
        std::printf ("loop echo: left %.3f s, right %.3f s\n", firstEcho (1.0, 0), firstEcho (1.0, 1));
        check ("loop ECHO STEREO: left .375 s, right .5 s", std::abs (firstEcho (1.0, 0) - .375) < .005 && std::abs (firstEcho (1.0, 1) - .5) < .005);
        check ("loop ECHO: no partner = same time in both ears", std::abs (firstEcho (0, 0) - firstEcho (0, 1)) < .001);
    }
    {   // ARRANGE: a 1-bar loop of constant .2, song of 4 bars; in = silence, so what comes out is the loop
        for (bool host : { false, true })
        {
            auto l = std::make_unique<HostLooper>(); l->prepare (48000); l->freeClock.store (! host);
            std::vector<float> a (96000, .2f), b (96000, .4f); double q = 0; std::vector<float> out;      // 1 bar at 120 BPM = 2 s
            auto run = [&] (double beats) { float L[256], R[256]; for (double e = q + beats - 1e-9; q < e; q += 256 * 2.0 / 48000) { std::fill (L, L + 256, 0.0f); std::fill (R, R + 256, 0.0f); l->process (L, R, 256, q, 120, 4, true); out.insert (out.end(), L, L + 256); } };
            run (.1); l->addFrozen (a, a, 4, 120, -1); l->addFrozen (b, b, 4, 120, -1); run (4); 
            l->setSong (4, 1, { "1100", "0110" }); l->seekSong (0); if (host) while (l->songPos.load() < 0 || l->songPos.load() > .05f) run (.02);
            else run (.05);
            const double p0 = l->songPos.load() + 256.0 / 96000; out.clear(); run (17);      // songPos = where the last block began
            auto at = [&] (double bar) { return out[(size_t) ((bar - p0) * 96000)]; };
            std::printf ("arrange %s: bars %.2f %.2f %.2f %.2f, again %.2f; 10 ms before / 1 ms after bar 2: %.2f %.2f\n", host ? "in a DAW" : "app", at (.5), at (1.5), at (2.5), at (3.5), at (4.05), at (.995), at (1.0008));
            check (host ? "ARRANGE in a DAW: every loop only on its bars" : "ARRANGE in the app: every loop only on its bars", std::abs (at (.5) - .2) < .01 && std::abs (at (1.5) - .6) < .01 && std::abs (at (2.5) - .4) < .01 && std::abs (at (3.5)) < .001 && std::abs (at (4.05) - .2) < .01);
            check ("ARRANGE: a loop is fully on when its bar starts", std::abs (at (.995) - .2) < .01 && std::abs (at (1.0008) - .6) < .02);
            l->seekSong (2); run (host ? 3.2 : .1); const float s = l->songPos.load(); check ("ARRANGE: a click on bar 3 plays from bar 3", s >= 2 && s < 2.1f);
            std::vector<float> wl, wr; const bool okS = l->renderSong ({ "1100", "0110" }, 1, wl, wr); auto w = [&] (double x) { return wl[(size_t) (x * 96000)]; };
            check ("WAV of the song: 3 bars, every loop on its bars", okS && std::abs ((double) wl.size() / 96000 - 3) < .02 && std::abs (w (.001) - .2) < .02 && std::abs (w (.5) - .2) < .01 && std::abs (w (1.001) - .6) < .02 && std::abs (w (1.5) - .6) < .01 && std::abs (w (2.5) - .4) < .01);
            l->setStrip (1, 0, 0, 0, 0, .5f, 0); l->renderSong ({ "1100", "0110" }, 1, wl, wr); std::printf ("song with echo: %.2f bars\n", (double) wl.size() / 96000);
            check ("WAV of the song: the echo rings on after the end", wl.size() > 96000 * 3.2); l->setStrip (1, 0, 0, 0, 0, 0, 0);
            check ("WAV of the loops: still one loop", l->renderMix (wl, wr) && wl.size() == 96000);
            l->setSong (0, 1, {}); run (.1); check ("ARRANGE closed: all loops play again", std::abs (out.back() - .6f) < .01);
        }
    }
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
