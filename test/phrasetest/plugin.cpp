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
    {   // owner 25 Dec: a finished take stops the pattern, the loop plays on, and the handover sounds like the loop alone (nothing doubled, no hole). The page sets seqOn off (seqStopOut).
        for (int kind = 0; kind < 4; ++kind)
        {
            const bool drums = kind & 1, lay = kind & 2; auto q = std::make_unique<DubChordsProcessor>(); q->setPlayConfigDetails (0, 2, 48000, 512); q->prepareToPlay (48000, 512);
            auto set = [&] (const char* id, float v) { q->apvts.getParameter (id)->setValueNotifyingHost (q->apvts.getParameter (id)->convertTo0to1 (v)); };
            AudioBuffer<float> x (2, 512); MidiBuffer mm; std::vector<float> o; auto go = [&] (double secs) { for (int i = 0; i < (int) (secs * 48000 / 512); ++i) { x.clear(); mm.clear(); q->processBlock (x, mm); o.insert (o.end(), x.getReadPointer (0), x.getReadPointer (0) + 512); } };
            q->manualBpm.store (120.0); set ("drum", drums ? 1.0f : 0.0f); go (.1); q->apvts.getParameter ("seqOn")->setValueNotifyingHost (1.0f); go (2);
            for (int take = 0; take <= (lay ? 1 : 0); ++take)
            {
                if (take) { q->apvts.getParameter ("seqOn")->setValueNotifyingHost (0.0f); q->seqStopOut = false; go (.1); q->apvts.getParameter ("seqOn")->setValueNotifyingHost (1.0f); go (2); }
                q->looper.request (1, take > 0); for (int i = 0; i < 2000 && q->looper.count.load() <= take; ++i) go (.011);
            }
            const auto n1 = q->notesPlayed(); const size_t end = o.size(); go (6.2); const size_t P = 96000; double worst = 0;
            for (size_t w = end + 512; w + 4800 < end + P; w += 4800) { double a = 0, c = 0; for (size_t i = w; i < w + 4800; ++i) { a += o[i] * o[i]; c += o[i + 2 * P] * o[i + 2 * P]; } if (c > 1e-3) worst = std::max (worst, std::abs (10 * std::log10 (a / c))); }
            std::printf ("take over (%s, %s): at most %.2f dB from the loop alone\n", drums ? "drums" : "synth", lay ? "+ LAYER" : "LOOP", worst);
            check ("a finished take stops the pattern", q->notesPlayed() == n1 && q->seqStopOut.load()); check ("... the loop plays on", q->looper.playing.load() && q->looper.count.load() == (lay ? 2 : 1)); check ("... and nothing is doubled or missing", worst < .5);
            q->apvts.getParameter ("seqOn")->setValueNotifyingHost (0.0f); go (.1); q->apvts.getParameter ("seqOn")->setValueNotifyingHost (1.0f); go (4); check ("... PLAY brings the pattern back", q->notesPlayed() > n1);
        }
    }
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
    {   // MASTER (24 Dec): the synth alone goes through it, also stopped and without loops; flat = untouched; recording, FREEZE before it; WAV after it; SONGS put loops aside
        auto tone = [] (std::vector<float>& a, std::vector<float>& b, int& ph, float hz) { for (size_t i = 0; i < a.size(); ++i, ++ph) a[i] = b[i] = .3f * std::sin (6.2831853f * hz * (float) ph / 48000.0f); };
        auto rms = [] (const std::vector<float>& v) { double e = 0; for (float x : v) e += x * x; return std::sqrt (e / (double) v.size()); };
        auto set = [] (HostLooper& h, const char* j) { h.setMaster (JSON::parse (j)); };
        auto h = std::make_unique<HostLooper>(); h->prepare (48000, 512); Thread::sleep (400);
        int ph = 0; std::vector<float> a (512), b (512), in; bool same = true;
        auto run = [&] (int blocks, float hz) { for (int k = 0; k < blocks; ++k) { tone (a, b, ph, hz); in = a; h->process (a.data(), b.data(), 512, 0, 120, 4, false); same = same && a == in; } return rms (a) / rms (in); };
        run (50, 2000); check ("MASTER flat: the synth is untouched, bit for bit", same);
        set (*h, R"({"vol":0.5})"); check ("MASTER fader works on the synth, no loop, stopped", std::abs (run (50, 2000) - .5) < .02);
        set (*h, R"({"mute":true})"); check ("MASTER mute silences the synth", run (50, 2000) < 1e-3);
        set (*h, R"({"flt":-80})"); check ("MASTER filter darkens the synth", run (80, 2000) < .4);
        set (*h, R"({"fx":[100,0,0]})"); run (150, 2000); set (*h, "{}"); double tail = 0; for (int k = 0; k < 40; ++k) { std::fill (a.begin(), a.end(), 0.f); b = a; h->process (a.data(), b.data(), 512, 0, 120, 4, false); tail = jmax (tail, rms (a)); }
        std::printf ("master echo tail %.4f\n", tail); check ("MASTER DELAY send: the synth's echo rings on", tail > .005);
        set (*h, R"({"eq":["x",99,1e99],"fx":[-5,900,0],"vol":77})"); check ("MASTER wild numbers are held back", h->mst.eq[1].load() == 12 && h->mst.sendR.load() == 1 && h->mstVol.load() == 1.25f && h->mst.sendD.load() == 0);

        set (*h, "{}"); std::vector<float> L (96000), R; for (size_t i = 0; i < L.size(); ++i) L[i] = .3f * std::sin (6.2831853f * 2000.0f * (float) i / 48000.0f); R = L;
        h->addFrozen (L, R, 4, 120, -1); std::vector<float> x, y, dx, dy; h->renderMix (x, y);
        auto low = [] (const std::vector<float>& v) { double e = 0, o = 0; float z = 0; for (float s : v) { z += .02f * (s - z); e += z * z; o += s * s; } return e / o; };
        std::vector<float> mixL (96000), mixR; for (size_t i = 0; i < mixL.size(); ++i) mixL[i] = .2f * std::sin (6.2831853f * 2000.0f * (float) i / 48000.0f) + .2f * std::sin (6.2831853f * 100.0f * (float) i / 48000.0f); mixR = mixL;
        h->addFrozen (mixL, mixR, 4, 120, -1); h->renderMix (x, y); set (*h, R"({"flt":-70})"); h->renderMix (dx, dy);
        std::printf ("wav low share %.3f -> %.3f\n", low (x), low (dx)); check ("LOOPS WAV goes through MASTER", low (dx) > 2 * low (x));
        set (*h, "{}");
        const auto* first = h->layer (0); auto shelf = h->shelve(); check ("SONGS: put aside", shelf.owned.size() == 2);
        check ("SONGS: no loops", h->unshelve ({}) && h->count.load() == 0 && h->loopLength() == 0);
        h->addFrozen (L, R, 8, 90, -1); check ("SONGS: your loops come back as they were", h->unshelve (shelf) && h->count.load() == 2 && h->layer (0) == first && h->loopLength() == 4 && h->bpm0.load() == 120);
        {   // AUTOSAVE (24 Dec): packed off the message thread, put back into a fresh app; the page's MUTE wins over a mute that only comes from SOLO
            h->setLayer (0, .4f, true); const auto text = JSON::toString (HostLooper::dumpShelf (h->shelve(), 48000, JSON::parse (R"([{"tag":"BASS","mute":false,"solo":false},{"mute":false,"solo":true}])")), true);
            const auto o = JSON::parse (text); auto h2 = std::make_unique<HostLooper>(); h2->prepare (48000, 512); h2->userPlay (false);
            check ("AUTOSAVE: names and switches are kept", o["layers"][0]["tag"] == "BASS" && ! (bool) o["layers"][0]["mute"] && (bool) o["layers"][1]["solo"]);
            check ("AUTOSAVE: the loops come back", h2->loadLoops (o) && h2->count.load() == 2 && h2->loopLength() == 4 && h2->bpm0.load() == 120 && h2->layer (0)->N == h->layer (0)->N && std::abs (h2->layer (0)->d[0][1000] - h->layer (0)->d[0][1000]) < 1e-4f && h2->layer (0)->vol.load() == .4f);
            std::vector<float> u (512), w (512); double e2 = 0; for (int k = 0; k < 100; ++k) { std::fill (u.begin(), u.end(), 0.f); w = u; h2->process (u.data(), w.data(), 512, k * 512 / 24000.0, 120, 4, true); e2 += rms (u); } check ("AUTOSAVE: silent until PLAY", e2 == 0 && ! h2->playing.load());
        }

        auto q = std::make_unique<DubChordsProcessor> (true); q->setPlayConfigDetails (0, 2, 48000, 512); q->prepareToPlay (48000, 512);
        std::vector<float> p1, p2, s1, s2; double be = 0, te = 0; q->freezeCopy()->renderFreeze (0, p1, s1, be, te);
        q->setMaster (R"({"vol":0.25,"flt":-60})"); q->songMine = "{\"a\":1}"; q->freezeCopy()->renderFreeze (0, p2, s2, be, te);
        std::printf ("freeze %.4f, with MASTER down %.4f\n", rms (p1), rms (p2)); check ("FREEZE takes the sound before MASTER", std::abs (rms (p2) / rms (p1) - 1) < .05);
        MemoryBlock st; q->getStateInformation (st); auto z = std::make_unique<DubChordsProcessor> (true); z->setStateInformation (st.getData(), (int) st.getSize());
        check ("MASTER and your own song are saved with the DAW song", z->looper.mstVol.load() == .25f && z->looper.mst.flt.load() == -60 && z->songMine == q->songMine);
    }
    {   // HAPTIC > KICK (24 Dec): a tap when a kick sounds, at its own sample; no tap for other drums or a muted kick
        auto q = std::make_unique<DubChordsProcessor> (true); q->setPlayConfigDetails (0, 2, 48000, 512); q->prepareToPlay (48000, 512);
        auto* d = q->apvts.getParameter ("drum"); AudioBuffer<float> b (2, 512); MidiBuffer m;
        auto hit = [&] (int note) { b.clear(); m.clear(); m.addEvent (MidiMessage::noteOn (1, note, (uint8) 100), 200); q->processBlock (b, m); const int at = q->kickAt(); b.clear(); m.clear(); m.addEvent (MidiMessage::noteOff (1, note), 0); q->processBlock (b, m); return at; };
        q->apvts.getParameter ("chordOn")->setValueNotifyingHost (0.0f);      // one key = one drum
        d->setValueNotifyingHost (d->convertTo0to1 ((float) drums::kVoiceKit));
        const auto kit = [&] (const char* p0, const char* p1) { q->setDrumProgJson (String (R"({"kit":true,"pads":[)") + p0 + "," + p1 + "]}"); b.clear(); m.clear(); q->processBlock (b, m); };
        const char* v = R"("v":{"level":1,"tone":[{"w":"sine","p":[50],"lvl":1,"tau":0.1}]})";
        kit ((String ("{\"kick\":true,") + v + "}").toRawUTF8(), (String ("{\"kick\":false,") + v + "}").toRawUTF8());
        const int k = hit (60), s = hit (61); std::printf ("kick at %d, snare %d\n", k, s); check ("HAPTIC KICK: the kick taps at its own time, another drum does not", k == 200 && s == -1);
        kit ((String ("{\"on\":false,") + v + "}").toRawUTF8(), (String ("{") + v + "}").toRawUTF8()); check ("HAPTIC KICK: a muted kick does not tap", hit (60) == -1);
        d->setValueNotifyingHost (0.0f); check ("HAPTIC KICK: a synth note does not tap", hit (60) == -1);
        HapticBeat h; h.at (200, 512, 48000, 1000); check ("HAPTIC: the tap waits for the sound", std::abs (h.dueMs.load() - (1000 + 712 / 48.0)) < .01 && h.count.load() == 1);
    }
    return bad;
}
