// Offline host test: loads the INSTALLED Dub Chords 106 AU (as GarageBand would), drives it with a fake transport,
// renders audio and prints checks. Usage: HostTest   (no GUI; the plugin editor is never opened)
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <cstdio>
#include <CoreFoundation/CoreFoundation.h>

using namespace juce;
static const double SR = 48000; static const int BLK = 512;

struct Head : AudioPlayHead
{
    double bpm = 120, ppq = 0; bool playing = false;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing);
        p.setTimeSignature (TimeSignature { 4, 4 }); p.setTimeInSamples ((int64) (ppq * 60 / bpm * SR));
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4) * 4);
        return p;
    }
};

struct Rig
{
    std::unique_ptr<AudioPluginInstance> pi; Head head;
    AudioProcessorParameter* param (const String& name)
    {
        for (auto* p : pi->getParameters()) if (p->getName (100) == name) return p;
        printf ("  !! no param '%s'\n", name.toRawUTF8()); return nullptr;
    }
    void set (const String& name, float norm) { if (auto* p = param (name)) p->setValueNotifyingHost (norm); }
    String text (const String& name) { auto* p = param (name); return p ? p->getCurrentValueAsText() : String ("?"); }
    int program (const char* utf8)
    {
        const String name (CharPointer_UTF8 (utf8), CharPointer_UTF8 (utf8 + strlen (utf8)));
        for (int i = 0; i < pi->getNumPrograms(); ++i) if (pi->getProgramName (i).contains (name)) { pi->setCurrentProgram (i); return i; }
        printf ("  !! no program '%s'\n", name.toRawUTF8()); return -1;
    }
    void prepare() { pi->releaseResources(); pi->setPlayHead (&head); pi->prepareToPlay (SR, BLK); Thread::sleep (400); }  // IR rebuild settles
    // render `sec` seconds; notes: {sample, midi, on}
    std::vector<float> render (double sec, std::vector<std::tuple<int,int,bool>> notes = {}, bool transport = false)
    {
        const int n = (int) (sec * SR); std::vector<float> out ((size_t) n);
        AudioBuffer<float> buf (2, BLK); MidiBuffer mb;
        head.playing = transport; head.ppq = 0;
        for (int a = 0; a < n; a += BLK)
        {
            const int m = std::min (BLK, n - a); buf.setSize (2, m, false, false, true); buf.clear(); mb.clear();
            for (auto& [s, note, on] : notes) if (s >= a && s < a + m)
                mb.addEvent (on ? MidiMessage::noteOn (1, note, (uint8) 100) : MidiMessage::noteOff (1, note), s - a);
            pi->processBlock (buf, mb);
            for (int i = 0; i < m; ++i) out[(size_t) (a + i)] = .5f * (buf.getSample (0, i) + buf.getSample (1, i));
            head.ppq += m / SR * head.bpm / 60.0;
        }
        return out;
    }
};

static void stats (const char* label, const std::vector<float>& y)
{
    double pk = 0, e = 0; bool bad = false;
    for (float v : y) { if (! std::isfinite (v)) bad = true; pk = std::max (pk, (double) std::abs (v)); e += (double) v * v; }
    printf ("%-34s peak %6.1f dB  rms %6.1f dB%s\n", label, 20 * std::log10 (pk + 1e-12), 10 * std::log10 (e / y.size() + 1e-15), bad ? "  NaN/Inf!" : "");
}
static String peaks (const std::vector<float>& x, double t, int npk = 5)
{
    const int a = (int) (t * SR), n = 4800; std::vector<std::pair<int,double>> M;
    for (int f = 40; f <= 4000; f += 5) { double re = 0, im = 0; for (int i = 0; i < n; ++i) { const double w = .5 - .5 * std::cos (2 * MathConstants<double>::pi * i / (n - 1)), ph = 2 * MathConstants<double>::pi * f * i / SR; re += x[(size_t) (a + i)] * w * std::cos (ph); im -= x[(size_t) (a + i)] * w * std::sin (ph); } M.push_back ({ f, std::hypot (re, im) }); }
    std::vector<std::pair<int,double>> pk; for (size_t i = 1; i + 1 < M.size(); ++i) if (M[i].second > M[i-1].second && M[i].second >= M[i+1].second) pk.push_back (M[i]);
    std::sort (pk.begin(), pk.end(), [] (auto& p, auto& q) { return p.second > q.second; });
    String s; for (int i = 0; i < npk && i < (int) pk.size(); ++i) s << pk[(size_t) i].first << "Hz:" << String (20 * std::log10 (pk[(size_t) i].second / pk[0].second), 0) << " ";
    return s;
}
static double winDb (const std::vector<float>& y, double t0, double t1)
{ double e = 0; int a = (int) (t0 * SR), b = std::min ((int) y.size(), (int) (t1 * SR)); for (int i = a; i < b; ++i) e += (double) y[(size_t) i] * y[(size_t) i]; return 10 * std::log10 (e / std::max (1, b - a) + 1e-15); }

int main()
{
    ScopedJuceInitialiser_GUI init;
    OwnedArray<PluginDescription> found; AudioUnitPluginFormat au;
    au.findAllTypesForFile (found, "AudioUnit:Synths/aumu,Dc06,Dubc");
    if (found.isEmpty()) { printf ("AU not found\n"); return 1; }
    String err; Rig r; r.pi = au.createInstanceFromDescription (*found[0], SR, BLK, err);
    if (! r.pi) { printf ("load failed: %s\n", err.toRawUTF8()); return 1; }
    printf ("loaded %s, %d programs, %d params\n\n", r.pi->getName().toRawUTF8(), r.pi->getNumPrograms(), r.pi->getParameters().size());
    const std::vector<std::tuple<int,int,bool>> c4 = { { 2400, 60, true }, { (int) (.8 * SR), 60, false } };

    printf ("== 1. new presets (C4, chords off, 0.8 s note; spectral peaks at 150 ms, effects included)\n");
    for (auto name : { "House Organ Sine", "Poly-Mod · M1 House Organ", "Poly-Mod · Glass Dub Bell", "Poly-Mod · Tubular Chime", "Poly-Mod · Steel Pan",
                       "Poly-Mod · Metal Clang", "Poly-Mod · Laser Zap Stab", "Poly-Mod · Rubber Swoop", "Poly-Mod · Talking Lead", "Poly-Mod · FM Dub Bass",
                       "Poly-Mod · Tine Keys", "Tape Skank" })
    {
        if (r.program (name) < 0) continue;
        r.set ("Chords", 0); r.prepare();
        auto y = r.render (3, c4); stats (name, y);
        printf ("    %s\n", peaks (y, .15).toRawUTF8());
    }

    printf ("\n== 2. Shimmer / Lush (Glass Dub Bell, reverb send 0.6; tail = 1.2-3 s after the note)\n");
    for (auto [sh, lu] : { std::pair { 0.f, 0.f }, { 1.f, 0.f }, { 0.f, 1.f }, { 1.f, 1.f } })
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Reverb Send", .6f); r.set ("Delay Mix", 0);
        r.set ("Reverb Shimmer", sh); r.set ("Reverb Lush", lu); r.prepare();
        auto y = r.render (4, c4);
        String l; l << "shimmer " << String (sh) << " lush " << String (lu); stats (l.toRawUTF8(), y);
        printf ("    tail %.1f dB, tail peaks: %s\n", winDb (y, 1.2, 3), peaks (y, 1.5).toRawUTF8());
    }

    printf ("\n== 3. Tape delay (Glass Dub Bell, delay mix 1, feedback 0.95, reverb off): peak per second\n");
    for (float mode : { 0.f, 1.f })      // normalized: 0 = Mono, 1 = Tape (last choice)
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Reverb Send", 0); r.set ("Reverb Shimmer", 0); r.set ("Reverb Lush", 0);
        r.set ("Delay Mode", mode); r.set ("Delay Mix", 1); r.set ("Delay Feedback", 1); r.prepare();
        printf ("  mode %-10s fb %s:", r.text ("Delay Mode").toRawUTF8(), r.text ("Delay Feedback").toRawUTF8());
        auto y = r.render (8, c4); bool bad = false;
        for (int s = 0; s < 8; ++s) { double p = 0; for (int i = s * 48000; i < (s + 1) * 48000; ++i) { if (! std::isfinite (y[(size_t) i])) bad = true; p = std::max (p, (double) std::abs (y[(size_t) i])); } printf (" %.3f", p); }
        printf ("%s\n", bad ? " NaN!" : "");
    }

    printf ("\n== 3b. Gated reverb, reverb return only (wet render minus dry render; Glass Dub Bell, send 1, note 0.8 s): dB at 0.05-0.15 / 0.9-1.0 / 1.5-2.5 s\n");
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Delay Mix", 0); r.set ("Reverb Shimmer", 0); r.set ("Reverb Lush", 0);
        r.set ("Reverb Send", 0); r.set ("Reverb Gate", 0); r.prepare();
        auto dry = r.render (4, c4);
        for (float g : { 0.f, .2f, .4f })
        {
            r.set ("Reverb Send", 1); r.set ("Reverb Gate", g / .6f); r.prepare();
            auto y = r.render (4, c4); for (size_t i = 0; i < y.size(); ++i) y[i] -= dry[i];
            printf ("  gate %s: %.1f / %.1f / %.1f dB\n", r.text ("Reverb Gate").toRawUTF8(), winDb (y, .05, .15), winDb (y, .9, 1.0), winDb (y, 1.5, 2.5));
        }
        r.set ("Reverb Gate", 0);
    }

    printf ("\n== 3c. Gated reverb on a drum hit (first one-shot drum, send 1): reverb return dB at 0.05-0.15 / 0.4-0.5 / 0.9-1.0 / 1.5-2.5 s\n");
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Delay Mix", 0); r.set ("Reverb Shimmer", 0); r.set ("Reverb Lush", 0); r.set ("Reverb Size", .5f);
        const std::vector<std::tuple<int,int,bool>> hit = { { 2400, 38, true }, { 2400 + 4800, 38, false } };
        r.set ("Drum", 1.f / 40); r.set ("Reverb Send", 0); r.set ("Reverb Gate", 0); r.prepare();
        printf ("  drum = %s\n", r.text ("Drum").toRawUTF8());
        auto dry = r.render (4, hit);
        for (float g : { 0.f, .2f })
        {
            r.set ("Reverb Send", .8f); r.set ("Reverb Gate", g / .6f); r.prepare();
            auto y = r.render (4, hit); for (size_t i = 0; i < y.size(); ++i) y[i] -= dry[i];
            printf ("  gate %s: %.1f / %.1f / %.1f / %.1f dB\n", r.text ("Reverb Gate").toRawUTF8(), winDb (y, .05, .15), winDb (y, .4, .5), winDb (y, .9, 1.0), winDb (y, 1.5, 2.5));
        }
        r.set ("Drum", 0); r.set ("Reverb Gate", 0);
    }

    printf ("\n== 3e. Filter drums (first one-shot drum = closed hat): hit level at 0-0.2 s, VCF Freq closed (60 Hz) vs open, switch Off vs On\n");
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Delay Mix", 0); r.set ("Reverb Send", 0); r.set ("Reverb Gate", 0);
        const std::vector<std::tuple<int,int,bool>> hit = { { 2400, 42, true } };
        for (int q = 1; q < 40; ++q) { r.set ("Drum", q / 40.f); if (r.text ("Drum").contains ("Closed Hat")) break; }
        printf ("  drum = %s\n", r.text ("Drum").toRawUTF8());
        double lv[4]; int k = 0;
        for (int on : { 0, 1 })
            for (float fcn : { 1.0f, 0.05f })         // normalised VCF Freq: 1 = 16 kHz, .05 = ~100 Hz
            {
                r.set ("Filter Drums", on ? 1.f : 0.f); r.set ("VCF Freq", fcn); r.prepare();
                auto y = r.render (1, hit); lv[k] = winDb (y, .05, .25);
                printf ("  Filter Drums %s, VCF Freq %s: %.1f dB\n", r.text ("Filter Drums").toRawUTF8(), r.text ("VCF Freq").toRawUTF8(), lv[k]); ++k;
            }
        printf ("  expect: Off open == Off closed (+-1.5 dB), On open ~= Off, On closed > 20 dB quieter  -> %s\n",
                (std::abs (lv[0] - lv[1]) < 1.5 && std::abs (lv[2] - lv[0]) < 2.0 && lv[3] < lv[0] - 20) ? "PASS" : "FAIL");
        r.set ("Drum", 0); r.set ("Filter Drums", 0.f); r.set ("VCF Freq", .5f);
    }

    printf ("\n== 3d. Flanger position (Glass Dub Bell, flanger mix 1, delay mix .6, 1/4 echoes): Before vs After delay\n");
    {
        std::vector<float> ys[2];
        for (int pos = 0; pos < 2; ++pos)
        {
            r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Reverb Send", 0); r.set ("Delay Mix", .6f); r.set ("Flanger Mix", 1); r.set ("Flanger Sync", 0);
            r.set ("Flanger Position", (float) pos); r.prepare();
            ys[pos] = r.render (3, c4);
            bool bad = false; for (float v : ys[pos]) if (! std::isfinite (v)) bad = true;
            printf ("  %s: %s, echo-area level %.1f dB%s\n", r.text ("Flanger Position").toRawUTF8(), "ok", winDb (ys[pos], 1.0, 2.5), bad ? " NaN!" : "");
        }
        double d = 0; for (size_t i = 0; i < ys[0].size(); ++i) d += std::abs (ys[0][i] - ys[1][i]);
        printf ("  difference between the two renders: %.2f (must be > 0)\n", d);
        r.set ("Flanger Mix", 0); r.set ("Flanger Position", 0);
    }

    printf ("\n== 4. 256-step sequencer: notes on step 1 (bar 1) and step 193 (bar 13), 1/16 at 120 BPM, host playing\n");
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Delay Mix", 0); r.set ("Reverb Send", 0); r.set ("Delay Mode", 1.f / 3);
        // the AU state is a binary plist; the plugin's own state is the data under "jucePluginState"
        MemoryBlock mbk; r.pi->getStateInformation (mbk);
        CFDataRef cd = CFDataCreate (nullptr, (const UInt8*) mbk.getData(), (CFIndex) mbk.getSize());
        auto plist = (CFMutableDictionaryRef) CFPropertyListCreateWithData (nullptr, cd, kCFPropertyListMutableContainersAndLeaves, nullptr, nullptr);
        auto key = CFSTR ("jucePluginState");
        auto js = plist ? (CFDataRef) CFDictionaryGetValue (plist, key) : nullptr;
        if (! js) { printf ("  no jucePluginState\n"); return 1; }
        auto xml = AudioProcessor::getXmlFromBinary (CFDataGetBytePtr (js), (int) CFDataGetLength (js));
        if (! xml) { printf ("  could not read the plugin state\n"); return 1; }
        String steps; for (int i = 0; i < 256; ++i) steps << (i ? "," : "") << ((i == 0 || i == 192) ? "{\"s\":1,\"d\":0,\"l\":1}" : "{\"s\":0,\"d\":0}");
        xml->setAttribute ("patchSeq", "{\"steps\":[" + steps + "],\"len\":256,\"rate\":\"1/16\",\"gate\":0.55,\"swing\":50,\"oct\":0}");
        MemoryBlock nb; AudioProcessor::copyXmlToBinary (*xml, nb);
        CFDataRef nd = CFDataCreate (nullptr, (const UInt8*) nb.getData(), (CFIndex) nb.getSize());
        CFDictionarySetValue (plist, key, nd);
        CFDataRef out = CFPropertyListCreateData (nullptr, plist, kCFPropertyListBinaryFormat_v1_0, 0, nullptr);
        r.pi->setStateInformation (CFDataGetBytePtr (out), (int) CFDataGetLength (out));
        CFRelease (out); CFRelease (nd); CFRelease (plist); CFRelease (cd);
        r.set ("Sequencer", 1); r.prepare();
        r.head.bpm = 120;
        auto y = r.render (34, {}, true);     // 256 sixteenths at 120 BPM = 32 s
        // onsets: 10 ms windows that jump > 20 dB above the previous 50 ms
        printf ("  onsets (s):");
        double prev = -200; int found = 0;
        for (double t = 0; t < 34 - .01; t += .01)
        {
            const double now = winDb (y, t, t + .01), before = t < .05 ? -200.0 : winDb (y, t - .05, t);
            if (now > -60 && now - before > 20 && t - prev > .3) { printf (" %.2f", t); prev = t; ++found; }
        }
        printf ("\n  expected: 0.00, 24.00 (step 193 = 192 x 0.125 s), then the loop again at 32.00\n");
    }
    printf ("\n== 4b. sequencer extras (Closed Hat drum, 1/16, 120 BPM): ratchet x4, chance 0, SONG A+B, voicing\n");
    {
        auto injectSeq = [&] (const String& json)
        {
            MemoryBlock mbk; r.pi->getStateInformation (mbk);
            CFDataRef cd = CFDataCreate (nullptr, (const UInt8*) mbk.getData(), (CFIndex) mbk.getSize());
            auto plist = (CFMutableDictionaryRef) CFPropertyListCreateWithData (nullptr, cd, kCFPropertyListMutableContainersAndLeaves, nullptr, nullptr);
            auto key = CFSTR ("jucePluginState"); auto js = (CFDataRef) CFDictionaryGetValue (plist, key);
            auto xml = AudioProcessor::getXmlFromBinary (CFDataGetBytePtr (js), (int) CFDataGetLength (js));
            xml->setAttribute ("patchSeq", json);
            MemoryBlock nb; AudioProcessor::copyXmlToBinary (*xml, nb);
            CFDataRef nd = CFDataCreate (nullptr, (const UInt8*) nb.getData(), (CFIndex) nb.getSize());
            CFDictionarySetValue (plist, key, nd);
            CFDataRef out = CFPropertyListCreateData (nullptr, plist, kCFPropertyListBinaryFormat_v1_0, 0, nullptr);
            r.pi->setStateInformation (CFDataGetBytePtr (out), (int) CFDataGetLength (out));
            CFRelease (out); CFRelease (nd); CFRelease (plist); CFRelease (cd);
        };
        auto pat = [] (std::initializer_list<std::pair<int,String>> on, const String& extra = {})      // 16 steps; `on` = step -> extra step fields
        {
            String st; for (int i = 0; i < 16; ++i) { String f = "{\"s\":0,\"d\":0}"; for (auto& [k2, e] : on) if (k2 == i) f = "{\"s\":1,\"d\":0" + e + "}"; st << (i ? "," : "") << f; }
            return "{\"steps\":[" + st + "],\"len\":16,\"rate\":\"1/16\",\"gate\":0.2,\"swing\":50,\"oct\":0" + extra + "}";
        };
        auto onsets = [&] (const std::vector<float>& y, double t1)
        {
            String o; double prev = -1;
            for (double t = 0; t < t1; t += .005)
            {
                const double now = winDb (y, t, t + .005), before = t < .01 ? -200.0 : winDb (y, t - .01, t);
                if (now > -50 && now - before > 8 && t - prev > .015) { o << String (t, 3) << " "; prev = t; }
            }
            return o;
        };
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Chords", 0); r.set ("Delay Mix", 0); r.set ("Reverb Send", 0); r.set ("Sequencer", 1);
        for (int q = 1; q < 80; ++q) { r.set ("Drum", q / 80.f); if (r.text ("Drum").contains ("Closed Hat")) break; }
        printf ("  drum = %s\n", r.text ("Drum").toRawUTF8());
        r.head.bpm = 120;
        auto run = [&] (const String& json, double sec) { injectSeq (json); r.prepare(); r.set ("Sequencer", 1); return r.render (sec, {}, true); };
        { auto y = run (pat ({ { 0, "" } }), 1.0);                       printf ("  plain step 1        onsets: %s\n", onsets (y, .6).toRawUTF8()); }
        { auto y = run (pat ({ { 0, ",\"r\":4" } }), 1.0);               printf ("  ratchet x4 (125 ms) onsets: %s  (expect 0, .031, .062, .094)\n", onsets (y, .6).toRawUTF8()); }
        { auto y = run (pat ({ { 0, ",\"r\":3" } }), 1.0);               printf ("  ratchet x3          onsets: %s  (expect 0, .042, .083)\n", onsets (y, .6).toRawUTF8()); }
        { auto y = run (pat ({ { 0, ",\"p\":0" } }), 4.0);               printf ("  chance 0 %%          onsets in 4 s: %s (expect none)\n", onsets (y, 4).toRawUTF8()); }
        { auto y = run (pat ({ { 0, ",\"p\":50" } }), 40.0); int n = 0; for (double t = 0; t < 40; t += 2) if (winDb (y, t, t + .05) > -50) ++n; printf ("  chance 50 %%         played %d of 20 bars (expect ~10)\n", n); }
        {   // SONG A B: A hits step 1, B hits step 9 (1 s into its bar); order A,B: expect 0, 3, 4, 7, 8
            const String B = pat ({ { 8, "" } });
            const String json = pat ({ { 0, "" } }, ",\"sl\":{\"cur\":0,\"list\":[null," + B + ",null,null],\"song\":1,\"chain\":[0,1]}");
            auto y = run (json, 9.0);   printf ("  SONG A,B            onsets: %s (expect 0.000 3.000 4.000 7.000 8.000)\n", onsets (y, 9).toRawUTF8());
        }
        {   // per-drum accent (drum grid "a": pads accented on their own): pad 0 accented = as loud as a column accent (s 2), louder than plain
            auto pk = [&] (const String& e) { auto y = run (pat ({ { 0, e } }), .5); return winDb (y, 0, .2); };
            const double plain = pk (",\"n\":[60]"), own = pk (",\"n\":[60],\"a\":[0]"), other = pk (",\"n\":[60],\"a\":[5]"), col = pk (",\"n\":[60],\"s\":2");
            const bool ok = own > plain + .5 && std::abs (own - col) < .5 && std::abs (other - plain) < .5;
            printf ("  per-drum accent     plain %.1f  own %.1f  other pad %.1f  column %.1f dB  %s\n", plain, own, other, col, ok ? "PASS" : "FAIL");
        }
    }

    printf("\n== 5. host tempo changes while playing (sequencer on, delay/reverb on): sweep 120 -> 60 -> 200 BPM, chunks of 64 and 512\n");
    for (int chunkSize : { 64, 512 })
    {
        r.program ("Poly-Mod · Glass Dub Bell"); r.set ("Sequencer", 1); r.set ("Delay Mix", .5f); r.set ("Reverb Send", .5f); r.prepare();
        r.head.playing = true; r.head.ppq = 0; r.head.bpm = 120;
        AudioBuffer<float> buf (2, chunkSize); MidiBuffer mb; double pk = 0; bool bad = false; long n = 0;
        for (int step = 0; step < 400; ++step)
        {
            r.head.bpm = step < 200 ? 120 - step * 0.3 : 60 + (step - 200) * 0.7;
            for (int k = 0; k < 20; ++k) { buf.clear(); mb.clear(); r.pi->processBlock (buf, mb); r.head.ppq += chunkSize / SR * r.head.bpm / 60.0;
                for (int i = 0; i < chunkSize; ++i) { const float v = buf.getSample (0, i); if (! std::isfinite (v)) bad = true; pk = std::max (pk, (double) std::abs (v)); } n += chunkSize; }
        }
        printf ("  chunk %d: %ld samples, peak %.1f dB %s\n", chunkSize, n, 20 * std::log10 (pk + 1e-12), bad ? "NaN/Inf!" : "ok");
    }
    r.pi->releaseResources(); r.pi.reset();
    return 0;
}
