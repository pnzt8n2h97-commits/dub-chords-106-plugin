#include "DubSynth.h"
#include <cstring>

using namespace DubParams;

void DubSynth::prepare (double sampleRate, const Settings& s)
{
    sr = sampleRate;
    set = s;
    mod.prepare (sr, s);
    drumEng.prepare (sr); voiceEng.prepare (sr);
    dTmp[0].assign (16384, 0.0f); dTmp[1].assign (16384, 0.0f);
    dfFreq.setTau (.015, sr); dfQ.setTau (.015, sr); dfFreq.snap (sr * .45); dfQ.snap (0); dfM.reset(); dfS.reset(); dfSetF = 0; dfSetQ = -1; dfCount = 0;
    for (auto& v : voices) { v.playing = v.counted = false; v.note = -1; }
    for (int n = 0; n < 128; ++n) { active[n] = pending[n] = false; activeCount[n] = 0; }
    heldCount = 0; sustainOn = false; lastChordN = 0;
    arpClear(); for (auto& h : arpHeldKey) h = false; arpOrdCount = 0; arpHit = 0; arpRunning = false; arpPrevN = 0; arpIdleBeats = 0;
    for (auto& q : sched) q.voice = -1; schedCount = 0;
    arpPrevOn = s.i (arpOn); arpPrevHold = s.i (arpHold); seqPrevOn = s.i (seqOn);
    ppqNow = 0; freeBeats = 0; playingNow = wasPlaying = false; arpClk.len = seqClk.len = 0;
}

void DubSynth::setSettings (const Settings& s)
{
    set = s;
    mod.update (s);
    arpSyncSettings();
}

void DubSynth::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    { if (arpActive()) arpPress (m.getNoteNumber()); else press (m.getNoteNumber()); }
    else if (m.isNoteOff())
    { if (arpActive()) arpReleaseKey (m.getNoteNumber()); else releaseKey (m.getNoteNumber()); }
    else if (m.isPitchWheel())
    {
        mod.bendVal = juce::jlimit (-1.0, 1.0, (m.getPitchWheelValue() - 8192) / 8192.0);
        mod.bendS.target = mod.bendVal;
    }
    else if (m.isController())
    {
        const int cc = m.getControllerNumber(), val = m.getControllerValue();
        if (cc == 1)        { mod.modVal = val / 127.0; mod.update (set); }
        else if (cc == 64)  setSustain (val >= 64);
        else if (cc == 120 || cc == 123) releaseAll();
    }
}

bool DubSynth::anyActive() const
{
    for (int n = 0; n < 128; ++n) if (active[n]) return true;
    return false;
}

void DubSynth::press (int note)
{
    if (active[note]) return;
    const int mode = set.i (vmode);
    if (mode == 2)            // Unison: mono, last note wins
    {
        for (int i = 0; i < heldCount; ++i)
            if (held[i] == note) { for (int j = i; j < heldCount - 1; ++j) held[j] = held[j + 1]; --heldCount; break; }
        if (heldCount < 128) held[heldCount++] = note;
        for (int n = 0; n < 128; ++n)
        {
            if (! active[n]) continue;
            for (int k = 0; k < activeCount[n]; ++k)
            {
                auto& v = voices[(size_t) activeVoice[n][k]];
                if (v.serial == activeSerial[n][k]) { if (set[porta] > .001) v.kill(); else v.release (set); }
            }
            active[n] = false;
        }
    }
    else if (mode == 1)       // Poly 2: re-pressing a key cuts that key's own release tail
    {
        for (auto& v : voices)
            if (v.playing && v.key == note && v.released && ! v.killed) v.kill();
    }
    trigger (note);
}

// getNotes (L1722-1731): scale mode builds stacked thirds from the key's scale degree (out-of-scale keys snap down);
// "Free (fixed chord)" adds the chosen chord's intervals to the key.
int DubSynth::chordNotes (int midi, int* out) const
{
    if (! set.i (chordOn)) { out[0] = snapNote (midi); return 1; }
    static const int scales[11][7] = { {0}, {0,2,3,5,7,9,10}, {0,2,3,5,7,8,10}, {0,1,3,5,7,8,10}, {0,2,3,5,7,8,11}, {0,2,3,5,7,9,11},
                                       {0,1,4,5,7,8,10}, {0,2,4,5,7,9,11}, {0,2,4,5,7,9,10}, {0,2,4,6,7,9,11}, {0,3,5,7,10,0,0} };
    static const int lens[11] = { 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 5 };
    static const int chords[8][6] = { {0,3,7,10,0,0}, {0,3,7,10,14,0}, {0,3,7,10,14,17}, {0,7,10,15,19,0},
                                      {0,4,7,11,0,0}, {0,5,7,10,0,0}, {0,7,12,0,0,0}, {0,7,15,22,0,0} };
    static const int chordLen[8] = { 4, 5, 6, 5, 4, 4, 3, 4 };
    const int sc = set.i (scale);
    if (sc == 0)
    {
        const int t = set.i (chType);
        for (int i = 0; i < chordLen[t]; ++i) out[i] = midi + chords[t][i];
        return chordLen[t];
    }
    const int n = lens[sc], root = set.i (rootKey);
    auto noteAt = [&] (int idx) { return 24 + root + 12 * (idx / n) + scales[sc][idx % n]; };
    int d = 0;
    for (int i = 0; i < 260; ++i) { if (noteAt (i) <= midi) d = i; else break; }
    const int size = std::min (kMaxChord, 3 + set.i (cSize));
    for (int j = 0; j < size; ++j) out[j] = juce::jlimit (0, 127, noteAt (d + 2 * j));
    return size;
}

// web drumHit: one hit per note on the chord's root, velocity .9 * noteVel / 110 (accent 118, ghost 56, else 100)
bool DubSynth::drumHit (int midi, double accOct, double amp)
{
    const int d = set.i (drum); if (d <= 0) return false;
    const auto kickHere = [this] (bool k) { if (k && kickAt < 0) kickAt = outHere; };
    if (d > drums::kCount && d <= drums::kCount + drums::kPatchCount)      // a synth-patch drum: one voice, the pitch gliding down, let go after its hold
    {
        const auto& pt = drums::patch (d - 1 - drums::kCount); kickHere (std::strstr (drums::kPatchNames[d - 1 - drums::kCount], "Kick") != nullptr);
        // The Drum view macros on a synth drum (web makeVoice): Tune in semitones, Decay stretches the amp / filter decay and the hold, Tone moves the filter and high-pass,
        // Snap scales the noise, Level the volume (Drive has nothing to act on). The voice copies these settings when it starts, so this copy only lives for this hit.
        const double dec = set[dmDecay], br = std::pow (2.0, (double) set[dmTone]), sweep = synthSweep.load() >= 0.0f ? (double) synthSweep.load() : pt.sweep;
        DubParams::Settings ds = set;
        ds.v[aD] = (float) (set[aD] * dec); ds.v[aR] = (float) (set[aR] * dec); ds.v[fD] = (float) (set[fD] * dec);
        ds.v[fc] = (float) juce::jlimit (20.0, 20000.0, set[fc] * br); ds.v[hpf] = (float) juce::jlimit (20.0, 12000.0, set[hpf] * br);
        ds.v[nzL] = (float) juce::jlimit (0.0, 1.0, set[nzL] * (double) set[dmSnap]);
        amp *= set[dmLevel];
        const int m = pt.base + (pt.key ? juce::jlimit (-24, 24, midi - 60) : 0) + (int) std::lround (set[dmTune]);
        const int nb = pt.nb > 0 ? pt.nb : 1;
        for (int k = 0; k < nb; ++k)             // a clap is one short note per burst; every other drum is a single note
        {
            const double at = pt.nb > 0 ? pt.b[k].at : 0.0, hold = (pt.nb > 0 ? pt.b[k].hold : pt.hold) * dec, lv = pt.nb > 0 ? pt.lvl * pt.b[k].lvl : pt.lvl;
            auto* v = allocate();
            v->start (m, m + sweep, ds, sr, ++serial, frame, amp * lv, true, (long) std::lround (at * sr), accOct);
            v->key = -1;
            Sched* slot = nullptr;
            for (auto& q : sched) if (q.voice < 0) { slot = &q; break; }
            if (! slot) { slot = &sched[0]; for (auto& q : sched) if (q.left < slot->left) slot = &q; --schedCount; }
            slot->voice = (int) (v - voices.data()); slot->serial = v->serial; slot->left = std::max (1L, (long) std::lround ((at + hold) * sr)); ++schedCount;
            enforceCap();
        }
        notesStarted.fetch_add (1);
        return true;
    }
    const double nv = accOct > .3 ? 118 : accOct < -.01 ? 56 : 100, vel = .9 * nv / 110.0;
    if (d == drums::kVoiceKit)          // web drumHit -> voiceHit / kitHit
    {
        if (! prog) return false;      // no drum program yet (old state / nothing sent): fall back to the synth voice instead of swallowing the key
        const dvoice::Macro m { set[dmTune], set[dmDecay], set[dmTone], set[dmSnap], set[dmDrive], set[dmLevel] };
        if (prog->kit)
        {
            const auto& p = prog->pads[((midi % 12) + 12) % 12];
            if (! p.has || ! p.on) return true;
            kickHere (p.kick);
            voiceEng.trigger (p.v, 60, std::max (0.0, .9 + (vel - .9) * p.vs), m, &p);     // a pad plays at its stock tuning; vel sens 1 = as played
        }
        else { kickHere (prog->kickOne); voiceEng.trigger (prog->one, midi, vel, m, nullptr); }
        notesStarted.fetch_add (1);
        return true;
    }
    kickHere (std::strstr (drums::kNames[d - 1], "Kick") != nullptr); drumEng.trigger (d, midi, vel);
    notesStarted.fetch_add (1);
    return true;
}

void DubSynth::trigger (int note)
{
    int notes[kMaxChord];
    const int n = chordNotes (note, notes);
    notesStarted.fetch_add (1);
    const double level = DubVoice::kPeak / std::sqrt ((double) n);       // .55 / sqrt(n) per voice (trigger L2273)
    if (drumKitAll()) { for (int k = 0; k < n; ++k) drumHit (notes[k], 0, level); return; }
    if (drumHit (notes[0], 0, level)) return;     // no voices, so the key is not 'active' (a release does nothing)
    const double strumSamples = set[strum] * .001 * sr;
    activeCount[note] = n;
    for (int idx = 0; idx < n; ++idx)
    {
        auto* v = allocate();
        const int from = lastChordN > 0 ? lastChord[std::min (idx, lastChordN - 1)] : -1;
        v->start (notes[idx], from, set, sr, ++serial, frame, level, idx == 0, (long) std::lround (idx * strumSamples));
        v->key = note;
        activeVoice[note][idx] = (int) (v - voices.data());
        activeSerial[note][idx] = v->serial;
        enforceCap();
    }
    active[note] = true;
    if (outBuf != nullptr)      // the app's MIDI out: the chord this key plays (or its root)
    { outSentN[note] = 0; for (int idx = 0; idx < (outOne ? 1 : n) && idx < 8; ++idx) { outBuf->addEvent (juce::MidiMessage::noteOn (outCh, notes[idx], (juce::uint8) 100), outHere); outSent[note][outSentN[note]++] = notes[idx]; } }
    for (int i = 0; i < n; ++i) lastChord[i] = notes[i];
    lastChordN = n;
}

void DubSynth::releaseKey (int note)
{
    for (int i = 0; i < heldCount; ++i)
        if (held[i] == note) { for (int j = i; j < heldCount - 1; ++j) held[j] = held[j + 1]; --heldCount; break; }
    if (! active[note]) return;
    if (sustainOn) { pending[note] = true; return; }
    doRelease (note);
    if (set.i (vmode) == 2 && heldCount > 0 && ! anyActive())    // fall back to the key still held
        trigger (held[heldCount - 1]);
}

void DubSynth::doRelease (int note)
{
    if (! active[note]) return;
    for (int k = 0; k < activeCount[note]; ++k)
    {
        auto& v = voices[(size_t) activeVoice[note][k]];
        if (v.serial == activeSerial[note][k]) v.release (set);
    }
    if (outBuf != nullptr) for (int k = 0; k < outSentN[note]; ++k) outBuf->addEvent (juce::MidiMessage::noteOff (outCh, outSent[note][k]), outHere);
    outSentN[note] = 0;
    active[note] = false;
}

void DubSynth::setSustain (bool on)
{
    sustainOn = on;
    if (! on)
    {
        for (int n = 0; n < 128; ++n)
            if (pending[n]) { pending[n] = false; doRelease (n); }
        arpSustainOff();
    }
}

void DubSynth::releaseAll()
{
    for (int n = 0; n < 128; ++n) { pending[n] = false; doRelease (n); }
    heldCount = 0;
    for (auto& h : arpHeldKey) h = false;
    for (auto& q : arpSus) q = false;
    if (set.i (arpHold) == 0) arpClear();
}

DubVoice* DubSynth::allocate()
{
    DubVoice* best = nullptr;
    for (auto& v : voices)
        if (! v.playing && ! v.counted) return &v;
    for (auto& v : voices)                   // pool full: reuse the oldest silent or killed voice
        if (! v.playing || v.killed)
            if (! best || v.serial < best->serial) best = &v;
    if (! best)
        for (auto& v : voices)
            if (! best || v.serial < best->serial) best = &v;
    return best;
}

void DubSynth::enforceCap()
{
    const int cap = set.i (juno6) ? kJunoCap : kCap;
    for (;;)
    {
        int count = 0;
        DubVoice *oldestRel = nullptr, *oldest = nullptr;
        for (auto& v : voices)
        {
            if (! v.counted) continue;
            ++count;
            if (! oldest || v.serial < oldest->serial) oldest = &v;
            if (v.released && (! oldestRel || v.serial < oldestRel->serial)) oldestRel = &v;
        }
        if (count <= cap) return;
        (oldestRel ? oldestRel : oldest)->kill();     // a voice already fading out first, else the oldest
    }
}

void DubSynth::renderSpan (float* out, float* side, int numSamples, float* dsend, float* rsend)
{
    std::fill (side, side + numSamples, 0.0f);
    if (dsend) std::fill (dsend, dsend + numSamples, 0.0f);
    if (rsend) std::fill (rsend, rsend + numSamples, 0.0f);
    const int hpfMode = set.i (hpfM);
    for (int i = 0; i < numSamples; ++i)
    {
        if (schedCount > 0)
            for (auto& q : sched)
                if (q.voice >= 0 && --q.left <= 0)
                {
                    auto& v = voices[(size_t) q.voice];
                    if (v.serial == q.serial) v.release (set);
                    q.voice = -1; --schedCount;
                }
        mod.tick (frame);
        double s = 0;
        for (auto& v : voices)
            if (v.playing || v.counted) s += v.render (frame, hpfMode);
        out[i] = (float) s;
    }
    const bool dfOn = set.i (fDrum) == 1;
    dfFreq.target = dfOn ? std::min ((double) set[fc], sr * .45) : sr * .45;
    dfQ.target = dfOn ? std::min (12.0, (double) set[fq] * .8) : 0.0;
    if (! dfOn && dfFreq.v > sr * .44 && dfQ.v < .05 && numSamples <= (int) dTmp[0].size())
    {
        dfFreq.snap (sr * .45); dfQ.snap (0); dfM.reset(); dfS.reset();            // wide open and off: the plain path, nothing changes
        drumEng.render (out, numSamples);
        voiceEng.render (out, side, numSamples, dsend, rsend);
        return;
    }
    const int n = std::min (numSamples, (int) dTmp[0].size());
    std::fill (dTmp[0].begin(), dTmp[0].begin() + n, 0.0f); std::fill (dTmp[1].begin(), dTmp[1].begin() + n, 0.0f);
    drumEng.render (dTmp[0].data(), n);
    voiceEng.render (dTmp[0].data(), dTmp[1].data(), n, dsend, rsend);      // shortcut: the pad sends skip FILTER DRUMS' low-pass, filter them too if the owner hears it
    for (int i = 0; i < n; ++i)
    {
        const double f = dfFreq.tick(), q = dfQ.tick();
        if ((dfCount++ & 15) == 0 && (std::abs (f / std::max (1.0, dfSetF) - 1.0) > .004 || std::abs (q - dfSetQ) > .05))
        {
            dfSetF = f; dfSetQ = q; dfM.lowpass (f, q, sr); dfS.b0 = dfM.b0; dfS.b1 = dfM.b1; dfS.b2 = dfM.b2; dfS.a1 = dfM.a1; dfS.a2 = dfM.a2;
        }
        out[i] += (float) dfM.process (dTmp[0][(size_t) i]);
        side[i] += (float) dfS.process (dTmp[1][(size_t) i]);
    }
}
