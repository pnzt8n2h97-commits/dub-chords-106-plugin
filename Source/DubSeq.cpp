// Step sequencer + arpeggiator, ported from the web app (index.html: arp* ~L816-905, seq* ~L3223-3440), clocked by the host PPQ.
// Both run on the host's beat grid: step n starts at n * stepBeats. The pattern position is counted from the bar line at or before
// where playback started / jumped (so a loop restarts in sync, and a start mid-bar still lands on the right step).
#include "DubSynth.h"
#include <algorithm>
#include <cmath>

using namespace DubParams;

const double DubSynth::kArpRates[6] = { 1.0, .5, 1.0 / 3, .25, 1.0 / 6, .125 };   // beats per step: 1/4 1/8 1/8T 1/16 1/16T 1/32

ArpPattern::ArpPattern()
{
    const char* g = "X.xx.x.xX.x..xx.";
    int last = -1;
    for (int i = 0; i < 16; ++i)
    {
        const char c = g[i];
        const bool on = c == 'x' || c == 'X';
        if (c == '-' && last >= 0) ++steps[last].len;
        steps[i].on = on; steps[i].vel = c == 'X' ? 1.f : .75f;
        if (on) last = i; else if (c != '-') last = -1;
    }
    const int m[5] = { 0, 2, 1, 3, 1 };
    for (int i = 0; i < 5; ++i) motif[i] = m[i];
    motifLen = 5;
}

SeqPattern::SeqPattern()
{
    auto chord = [this] (int step, std::initializer_list<int> notes)
    {
        auto& st = steps[step]; st.s = 1; st.d = 0; st.nCount = 0;
        for (int m : notes) st.n[st.nCount++] = m;
    };
    chord (0, { 51, 55, 58 }); chord (8, { 50, 53, 57, 60 }); chord (12, { 50, 53, 58 });      // Eb, Dm7, Bb/D
}

namespace
{
const int kScales[11][7] = { {0}, {0,2,3,5,7,9,10}, {0,2,3,5,7,8,10}, {0,1,3,5,7,8,10}, {0,2,3,5,7,8,11}, {0,2,3,5,7,9,11},
                             {0,1,4,5,7,8,10}, {0,2,4,5,7,9,11}, {0,2,4,5,7,9,10}, {0,2,4,6,7,9,11}, {0,3,5,7,10,0,0} };
const int kScaleLen[11] = { 0, 7, 7, 7, 7, 7, 7, 7, 7, 7, 5 };
int floorDiv (int a, int b) { int q = a / b; return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q; }
}

int DubSynth::scaleNoteAt (int idx) const
{
    const int sc = set.i (scale), n = kScaleLen[sc], root = set.i (rootKey);
    const int oct = floorDiv (idx, n);
    return 24 + root + 12 * oct + kScales[sc][idx - oct * n];
}

int DubSynth::degreeFor (int midi) const
{
    int lo = 0;
    for (int i = 0; i < 260; ++i) { if (scaleNoteAt (i) <= midi) lo = i; else break; }
    return lo;
}

// web snapNote: the nearest note of the scale, a tie goes down; not for drums (every key is another drum) or without a scale
int DubSynth::snapNote (int midi) const
{
    const int sc = set.i (scale), root = set.i (rootKey);
    if (! inScale.load (std::memory_order_relaxed) || sc == 0 || set.i (drum) > 0) return midi;
    for (int k = 0; k < 12; ++k)
        for (int v : { midi - k, midi + k })
            for (int j = 0; j < kScaleLen[sc]; ++j)
                if (v >= 0 && v <= 127 && ((v - root) % 12 + 12) % 12 == kScales[sc][j]) return v;
    return midi;
}

// a step's pitch: scale steps from the tonic around C3 (+ the sequencer's own octave)  (seqMidi, L3243)
int DubSynth::seqMidi (int d) const
{
    const int base = 48 + 12 * seqPat.oct;
    if (set.i (scale) == 0) { const int root = set.i (rootKey); return base + ((root - base % 12 + 12) % 12) + d; }
    return scaleNoteAt (degreeFor (base) + d);
}

// ---------------------------------------------------------------- transport / clocks
void DubSynth::setTransport (double ppq, double bpm, bool playing, double barBeats)
{
    bpmNow = bpm; barBeatsNow = barBeats > 0 ? barBeats : 4;
    if (playing)
    {
        if (! wasPlaying || std::abs (ppq - ppqNow) > .01)      // start, loop jump or locate: re-find the bar line
            arpClk.len = seqClk.len = 0;
        ppqNow = ppq;
    }
    else if (wasPlaying) arpClk.len = 0;                          // stopped: the arp carries on free-running from here
    playingNow = wasPlaying = playing;
}

void DubSynth::resync (Clock& c, double stepLen)
{
    c.len = stepLen;
    if (playingNow) c.anchor = std::floor (ppqNow / barBeatsNow + 1e-9) * barBeatsNow;
    else            c.anchor = std::ceil (ppqNow / stepLen - 1e-6) * stepLen;
    c.lastN = (long) std::ceil (ppqNow / stepLen - 1e-6) - 2;
}

// next step (time in beats, swing applied to odd grid steps of straight rates) not yet fired and not already in the past
bool DubSynth::nextStep (Clock& c, double stepLen, double swing, bool straight, long& n, double& t) const
{
    const double tol = bpmNow / 60.0 / sr * 1.01 + 1e-9;      // the clock lands up to one sample past a step time
    for (long k = std::max (c.lastN + 1, (long) std::floor (ppqNow / stepLen) - 1);; ++k)
    {
        t = k * stepLen + (straight && (k & 1) ? (swing / 100.0 - .5) * 2.0 * stepLen : 0.0);
        if (t >= ppqNow - tol) { n = k; return true; }
    }
}

void DubSynth::render (float* out, float* side, int num, float* dsend, float* rsend)
{
    if (! playingNow) for (auto& q : ratQ) q.on = false;
    { const juce::SpinLock::ScopedTryLockType l (progLock); if (l.isLocked() && progNew) { std::swap (prog, progPending); progNew = false; } }   // the old one is freed by the next setDrumProgram (message thread)
    const double inc = bpmNow / 60.0 / sr;
    int done = 0;
    while (done < num)
    {
        const int ri = set.i (arpRate), si = seqPat.rate;
        const double aLen = kArpRates[ri], sLen = kArpRates[si];
        const bool aOn = arpActive() && arpRunning, sOn = set.i (seqOn) != 0 && playingNow;
        long an = 0, sn = 0; double at = 0, st = 0;
        long oa = -1, os = -1;
        if (aOn)
        {
            if (arpClk.len != aLen) resync (arpClk, aLen);
            nextStep (arpClk, aLen, set[arpSwing], ri == 1 || ri == 3 || ri == 5, an, at);
            oa = std::max (0L, (long) std::ceil ((at - ppqNow) / inc - 1e-6));
        }
        if (sOn)
        {
            if (seqClk.len != sLen)
            {
                const bool restart = seqClk.len == 0; resync (seqClk, sLen); if (restart) seqFresh = true;
                if (loopLen > 0)      // a loop plays: step 1 sits on the loop start; a fresh start waits for the loop to come round (web seqTick)
                {
                    const double k = (ppqNow - loopOrg) / loopLen;
                    seqClk.anchor = loopOrg + (restart ? std::ceil (k - 1e-4) : std::floor (k + 1e-9)) * loopLen;
                    if (restart) seqClk.lastN = std::lround (seqClk.anchor / sLen) - 1;
                }
            }
            nextStep (seqClk, sLen, seqPat.swing, si == 1 || si == 3 || si == 5, sn, st);
            os = st >= seqEnd - 1e-4 ? -1 : std::max (0L, (long) std::ceil ((st - ppqNow) / inc - 1e-6));
        }
        long orr = -1;                                              // the next ratchet hit inside a step
        for (auto& q : ratQ) if (q.on) { const long x = std::max (0L, (long) std::ceil ((q.t - ppqNow) / inc - 1e-6)); orr = orr < 0 ? x : std::min (orr, x); }
        long o = oa < 0 ? os : os < 0 ? oa : std::min (oa, os);    // samples to the next step (-1: none)
        if (orr >= 0) o = o < 0 ? orr : std::min (o, orr);
        const long seg = o < 0 ? num - done : std::min ((long) (num - done), o);
        if (seg > 0)
        {
            renderSpan (out + done, side + done, (int) seg, dsend ? dsend + done : nullptr, rsend ? rsend + done : nullptr);
            seqLitAge ((int) seg);
            ppqNow += seg * inc; done += (int) seg;
            continue;
        }
        outHere = outBase + done;
        if (oa == 0)
        {
            arpClk.lastN = an;
            const double dur = aLen * 60.0 / bpmNow;
            arpFire (an, dur);
            if (arpPoolSize > 0) arpIdleBeats = 0;
            else if ((arpIdleBeats += aLen) > 2.0) arpRunning = false;     // keeps the groove's place for 2 beats between chords
        }
        if (orr == 0) fireRatchets();
        if (os == 0)
        {
            seqClk.lastN = sn;
            seqFire (sn, sLen * 60.0 / bpmNow);
        }
    }
    if (set.i (seqOn) != 0 && playingNow && seqClk.len > 0)
    {
        const int len = std::max (1, std::min (SeqPattern::kSteps, seqPat.len));
        const double nA = std::round (seqClk.anchor / seqClk.len);
        const double barSteps = std::max (1.0, std::round (barBeatsNow / seqClk.len));
        const double period = std::ceil (len / barSteps) * barSteps;
        double x = ppqNow / seqClk.len - nA; x -= std::floor (x / period) * period;
        seqPosOut = ppqNow < seqClk.anchor - 1e-6 ? -1.0 : std::fmod (x, (double) len); seqAbsOut = (long long) std::llround (ppqNow / seqClk.len);
    }
    else { seqPosOut = -1.0; for (auto& x : seqLeft) x = 0; seqLitLo = 0; seqLitHi = 0; }
}

// ---------------------------------------------------------------- note starts
void DubSynth::startNotes (const int* notes, int n, double amp, double accOct, bool rootAll, bool strumOn, double gateSamples, const int* from, int fromN, int rootIdx, long extraDelay, long noteJit)
{
    if (n > 0) notesStarted.fetch_add (1);
    if (n > 0 && set.i (drum) > 0) { for (int idx = 0; idx < n; ++idx) if (rootAll || idx == rootIdx || drumKitAll()) drumHit (notes[idx], accOct, amp); return; }   // web: isRoot = chordMode ? idx === 0 : true
    const double strumSamples = strumOn ? set[strum] * .001 * sr : 0.0;
    for (int idx = 0; idx < n; ++idx)
    {
        auto* v = allocate();
        const int f = fromN > 0 ? from[std::min (idx, fromN - 1)] : -1;
        v->start (notes[idx], f, set, sr, ++serial, frame, amp, rootAll || idx == rootIdx, (long) std::lround (idx * strumSamples) + extraDelay + (noteJit > 0 ? (long) rng.nextInt ((int) noteJit) : 0L), accOct);
        v->key = -1;                                                  // not a held key: only its own gate releases it
        const long left = std::max (1L, (long) std::lround (gateSamples)) + extraDelay;
        if (outBuf != nullptr && gateSamples > 0 && (! outOne || rootAll || idx == rootIdx))
        { const int on = outHere + (int) (idx * strumSamples) + (int) extraDelay, vel = juce::jlimit (1, 127, (int) std::lround (amp * 100));
          outBuf->addEvent (juce::MidiMessage::noteOn (outCh, notes[idx], (juce::uint8) vel), on); outBuf->addEvent (juce::MidiMessage::noteOff (outCh, notes[idx]), outHere + (int) left); }
        Sched* slot = nullptr;
        for (auto& q : sched) if (q.voice < 0) { slot = &q; break; }
        if (! slot) { slot = &sched[0]; for (auto& q : sched) if (q.left < slot->left) slot = &q; --schedCount; }
        slot->voice = (int) (v - voices.data()); slot->serial = v->serial; slot->left = left; ++schedCount;
        enforceCap();
    }
}

// accents a bit louder and brighter, ghosts softer and darker (stepColour, L836)
static void stepColour (double vel, double& amp, double& oct)
{
    if (vel < .6 ) { amp = std::max (.4, std::min (1.0, vel / .6)) * .85; oct = -(.6 - vel) * 1.5; }
    else if (vel >= 1) { amp = 1.15; oct = .35; }
    else { amp = 1; oct = 0; }
}

// ---------------------------------------------------------------- sequencer
// web voiceLead: 'smooth' = of every inversion / octave the chord whose notes move least from the previous chord (kept near the written chord);
// 'open' = a triad's middle note up an octave, a 4+ note chord drop-2. Returns the new count in n.
static void voiceLead (const int* prev, int pn, int* notes, int& n, int mode)
{
    std::sort (notes, notes + n);
    if (n < 2 || mode == 0) return;
    if (mode == 2)
    {
        if (n == 3) { const int a = notes[0], b = notes[1], c = notes[2]; notes[0] = a; notes[1] = c; notes[2] = b + 12; }
        else { notes[n - 2] -= 12; std::sort (notes, notes + n); }
        return;
    }
    if (pn <= 0) return;
    auto avg = [] (const int* a, int k) { double t = 0; for (int i = 0; i < k; ++i) t += a[i]; return t / k; };
    const double c0 = avg (notes, n);
    int pv[16]; std::copy (prev, prev + pn, pv); std::sort (pv, pv + pn);
    int inv[16], best[16], cand[16]; std::copy (notes, notes + n, inv); bool have = false; double bestCost = 1e18;
    for (int r = 0; r < n; ++r)
    {
        for (int o = -24; o <= 24; o += 12)
        {
            for (int i = 0; i < n; ++i) cand[i] = inv[i] + o;
            if (std::abs (avg (cand, n) - c0) > 9) continue;
            double cost = 0;
            for (int i = 0; i < n; ++i) cost += std::abs (cand[i] - pv[std::min (pn - 1, (int) std::lround (i * (pn - 1) / (double) std::max (1, n - 1)))]);
            cost += std::abs (avg (cand, n) - c0) * .15;
            if (cost < bestCost - 1e-9) { bestCost = cost; std::copy (cand, cand + n, best); have = true; }
        }
        const int first = inv[0]; for (int i = 0; i + 1 < n; ++i) inv[i] = inv[i + 1]; inv[n - 1] = first + 12;
    }
    if (have) std::copy (best, best + n, notes);
}

void DubSynth::setPatterns (const ArpPattern& a, const SeqPattern& s, const SeqSlots& sl)
{
    arpPat = a; seqPat = s;
    const bool chainSame = sl.chainLen == slots.chainLen && std::equal (sl.chain, sl.chain + sl.chainLen, slots.chain);
    slots = sl;
    if (! chainSame) chainPos = 0;
}

// SONG / queue: slot k becomes the live pattern at step n (a bar line); the old live one goes back into its slot
void DubSynth::seqSlotSwitch (int k, long n)
{
    if (k < 0 || k > 3 || k == slots.cur) return;
    slots.list[slots.cur] = seqPat; slots.has[slots.cur] = true;
    if (slots.has[k]) seqPat = slots.list[k];            // an unused slot starts as a copy of the live pattern (web: seqCore())
    slots.has[k] = false; slots.cur = k;
    seqClk.anchor = (double) n * seqClk.len; vlN = 0;    // the new pattern starts on its step 1 here
    slotOut.store (k);
}

// one hit of a step: the chord (or exact notes), voicing, Human, then the voices
void DubSynth::seqPlay (const SeqPattern::Step& st, bool accent, double holdSamples)
{
    int notes[kMaxChord];
    int cnt;
    const bool fixed = st.nCount > 0, drumOn = set.i (drum) > 0;
    if (fixed)          // an exact chord, played as written (the sequencer's octave shifts it)
    {
        cnt = 0;
        for (int k = 0; k < std::min (st.nCount, (int) kMaxChord); ++k)
        {
            const int m = juce::jlimit (0, 127, snapNote (st.n[k]) + 12 * seqPat.oct);
            if (! inScale.load (std::memory_order_relaxed) || std::find (notes, notes + cnt, m) == notes + cnt) notes[cnt++] = m;      // two notes snapped onto one play once
        }
    }
    else cnt = chordNotes (seqMidi (st.d), notes);
    int rootIdx = 0;
    if (! fixed && ! drumOn && seqPat.vo > 0)
    {
        const int rootPc = ((notes[0] % 12) + 12) % 12;
        voiceLead (vlPrev, vlN, notes, cnt, seqPat.vo);
        for (int k = 0; k < cnt; ++k) if (((notes[k] % 12) + 12) % 12 == rootPc) { rootIdx = k; break; }     // the sub follows the chord's real root
    }
    if (! drumOn) { vlN = std::min (cnt, 16); for (int k = 0; k < vlN; ++k) vlPrev[k] = notes[k]; }
    double amp, oct; stepColour (accent ? 1.2 : .8, amp, oct);
    amp *= DubVoice::kPeak / std::sqrt ((double) cnt);
    const double h = seqPat.hum / 100.0;
    long extra = 0, jit = 0;
    if (h > 0)      // Human: loudness drifts up to a quarter, the chord lands 0-30 ms late (the web's +-15 ms; a plugin cannot play early) and its notes are spread up to 8 ms
    {
        amp *= 1 + (rng.nextDouble() - .5) * .5 * h;
        extra = (long) std::lround ((rng.nextDouble() * .03 * h) * sr); jit = (long) std::lround (.008 * h * sr);
    }
    const double hold = std::max (holdSamples, 0.0);
    for (int k = 0; k < cnt; ++k) seqLeft[notes[k]] = std::max (seqLeft[notes[k]], (long) std::max (hold, .06 * sr));   // (at least 60 ms, so a short gate still shows)
    if (st.a != 0 && ! accent)      // drum grid: the drums in st.a get the accent on their own, the rest play plain (two groups, same loudness scale as one chord)
    {
        int acc[kMaxChord], pln[kMaxChord], na = 0, np = 0;
        for (int k = 0; k < cnt; ++k) (st.a >> (((notes[k] % 12) + 12) % 12) & 1 ? acc[na++] : pln[np++]) = notes[k];
        double aAmp, aOct, pAmp, pOct; stepColour (1.2, aAmp, aOct); stepColour (.8, pAmp, pOct); aAmp *= amp / pAmp;      // amp = the plain colour x peak / sqrt(n) x Human
        if (np) startNotes (pln, np, amp, oct, false, true, hold, nullptr, 0, 0, extra, jit);
        if (na) startNotes (acc, na, aAmp, aOct, false, true, hold, nullptr, 0, 0, extra, jit);
        return;
    }
    startNotes (notes, cnt, amp, oct, false, true, hold, nullptr, 0, rootIdx, extra, jit);
}

void DubSynth::fireRatchets()
{
    const double inc = bpmNow / 60.0 / sr;
    for (auto& q : ratQ)
        if (q.on && std::ceil ((q.t - ppqNow) / inc - 1e-6) <= 0) { q.on = false; seqPlay (q.st, q.accent, q.hold); }
}

void DubSynth::seqFire (long n, double stepDur)
{
    const int len0 = std::max (1, std::min (SeqPattern::kSteps, seqPat.len));
    const long nA0 = std::lround (seqClk.anchor / seqClk.len);
    const long barSteps = std::max (1L, std::lround (barBeatsNow / seqClk.len));      // restart on every bar line when len is not a whole number of bars
    const long period0 = ((len0 + barSteps - 1) / barSteps) * barSteps;
    const bool wrap = ((((n - nA0) % period0) + period0) % period0) == 0;
    if (seqFresh) { seqFresh = false; vlN = 0; if (slots.song && slots.chainLen > 0) { chainPos = 0; seqSlotSwitch (slots.chain[0], n); } }      // SONG begins on the first slot of the order
    else if (wrap && slotQueue.load() >= 0) { const int q = slotQueue.exchange (-1); if (q != slots.cur) seqSlotSwitch (q, n); }      // a picked slot waits for the pattern to come round, and goes before the SONG's order
    else if (wrap && slots.song && slots.chainLen > 0) { chainPos = (chainPos + 1) % slots.chainLen; seqSlotSwitch (slots.chain[chainPos], n); }
    const int len = std::max (1, std::min (SeqPattern::kSteps, seqPat.len));
    const long nA = std::lround (seqClk.anchor / seqClk.len);
    const long period = ((len + barSteps - 1) / barSteps) * barSteps;
    const int i = (int) (((((n - nA) % period) + period) % period) % len);
    const auto& st = seqPat.steps[i];
    if (! st.s) return;
    // PROB (chance %) off for now (owner 12 Dec): every step plays, as on the page
    const int r = st.l > 1 ? 1 : std::max (1, std::min (4, st.r));   // RATCH: r hits inside the step (a held step stays one note)
    const double stepBeats = seqClk.len;
    if (r > 1)
    {
        const double sub = stepDur * sr / r;
        for (int k = 1; k < r; ++k)
        {
            Ratch* slot = nullptr; for (auto& q : ratQ) if (! q.on) { slot = &q; break; }
            if (! slot) break;
            slot->on = true; slot->t = ppqNow + k * stepBeats / r; slot->st = st; slot->st.a = 0; slot->accent = false; slot->hold = sub * seqPat.gate;
        }
        seqPlay (st, st.s == 2, sub * seqPat.gate);
        return;
    }
    seqPlay (st, st.s == 2, stepDur * (st.l - 1 + seqPat.gate) * sr);
}

void DubSynth::seqLitAge (int samples)
{
    uint64_t lo = 0, hi = 0;
    for (int k = 0; k < 128; ++k)
    {
        if (seqLeft[k] <= 0) continue;
        seqLeft[k] -= samples;
        if (seqLeft[k] > 0) (k < 64 ? lo : hi) |= 1ull << (k & 63);
    }
    seqLitLo = lo; seqLitHi = hi;
}

// ---------------------------------------------------------------- arpeggiator
void DubSynth::arpSyncSettings()
{
    const int on = set.i (arpOn), hold = set.i (arpHold), sq = set.i (seqOn);
    if (on != arpPrevOn)
    {
        if (on) releaseAll();                      // arp on: held voices go, the keys feed the arp instead
        else { arpClear(); for (auto& h : arpHeldKey) h = false; arpRunning = false; }
        arpPrevOn = on;
    }
    if (hold != arpPrevHold)
    {
        if (hold == 0)                             // Hold off: drop pool notes no key is holding
            for (int k = 0; k < 128; ++k)
                if (arpOrd[k] && ! arpHeldKey[k] && ! (sustainOn && arpSus[k])) arpDrop (k);
        arpPrevHold = hold;
    }
    if (sq != seqPrevOn) { seqClk.len = 0; seqPrevOn = sq; }
}

void DubSynth::arpPress (int note)
{
    if (arpHeldKey[note]) return;
    bool anyHeld = false; for (bool h : arpHeldKey) anyHeld |= h;
    if (set.i (arpHold) == 1 && ! anyHeld) arpClear();     // with Hold, a fresh press replaces the latched chord
    if (! arpOrd[note]) ++arpPoolSize;
    arpOrd[note] = ++arpOrdCount;
    arpHeldKey[note] = true;
    arpIdleBeats = 0;
    if (! arpRunning) { arpRunning = true; arpHit = 0; arpPrevN = 0; arpClk.len = 0; }
}

void DubSynth::arpReleaseKey (int note)
{
    if (! arpHeldKey[note]) return;
    arpHeldKey[note] = false;
    if (set.i (arpHold) == 1) return;
    if (sustainOn) { arpSus[note] = true; return; }
    arpDrop (note);
}

void DubSynth::arpDrop (int note) { if (arpOrd[note]) { arpOrd[note] = 0; --arpPoolSize; } }

void DubSynth::arpClear()
{
    for (int k = 0; k < 128; ++k) { arpOrd[k] = 0; arpSus[k] = false; }
    arpPoolSize = 0;
}

void DubSynth::arpSustainOff()
{
    for (int k = 0; k < 128; ++k)
        if (arpSus[k]) { arpSus[k] = false; if (! arpHeldKey[k] && set.i (arpHold) == 0) arpDrop (k); }
}

// every note the held keys ask for (chords included), in the order the keys went down
int DubSynth::arpNotes (int* out) const
{
    int keys[128], nk = 0;
    for (int k = 0; k < 128; ++k) if (arpOrd[k]) keys[nk++] = k;
    std::sort (keys, keys + nk, [this] (int a, int b) { return arpOrd[a] < arpOrd[b]; });
    int n = 0;
    for (int i = 0; i < nk; ++i)
    {
        int c[kMaxChord];
        const int cn = chordNotes (keys[i], c);
        for (int j = 0; j < cn; ++j)
        {
            bool dup = false; for (int q = 0; q < n; ++q) if (out[q] == c[j]) { dup = true; break; }
            if (! dup && n < 256) out[n++] = c[j];
        }
    }
    return n;
}

// Direction + Range for a plain arpeggio (classicNote, L828)
int DubSynth::classicNote (const int* played, int n)
{
    int base[256];
    std::copy (played, played + n, base);
    if (set.i (arpDir) != 4) std::sort (base, base + n);
    const int oc = set.i (arpRange) + 1, L = n * oc;
    auto el = [&] (int k) { return base[k % n] + 12 * (k / n); };
    if (L == 1) return el (0);
    const int h = arpHit, dir = set.i (arpDir);
    if (dir == 1) return el (L - 1 - h % L);
    if (dir == 2) { const int c = 2 * L - 2, i = h % c; return el (i < L ? i : c - i); }
    if (dir == 3)
    {
        int v = el (rng.nextInt (L));
        if (arpPrevN > 0 && v == arpPrev[0]) v = el (rng.nextInt (L));
        return v;
    }
    return el (h % L);
}

void DubSynth::arpFire (long n, double stepDur)
{
    int played[256];
    const int np = arpNotes (played);
    if (! np) return;
    const int len16 = 16;
    const long nA = std::lround (arpClk.anchor / arpClk.len);
    const int si = (int) ((((n - nA) % len16) + len16) % len16);
    const auto& x = arpPat.steps[si];
    if (! x.on) return;
    const bool manual = set.i (arpStyle) == 1, chordMode = set.i (arpPlay) == 1;
    int sorted[256];
    std::copy (played, played + np, sorted);
    std::sort (sorted, sorted + np);
    int notes[32], cnt = 0;
    if (chordMode) { cnt = std::min (np, 24); for (int i = 0; i < cnt; ++i) notes[i] = sorted[i]; }
    else if (manual && x.n < 0) { notes[0] = classicNote (played, np) + 12 * x.oct; cnt = 1; }
    else
    {
        const int i = manual ? x.n : arpPat.motif[arpHit % arpPat.motifLen];
        const int q = floorDiv (i, np);
        notes[0] = sorted[i - q * np] + 12 * q + 12 * x.oct; cnt = 1;
    }
    ++arpHit;
    double amp, oct; stepColour (x.vel, amp, oct);
    const double level = DubVoice::kPeak / std::sqrt ((double) cnt) * amp;
    startNotes (notes, cnt, level, oct, ! chordMode, chordMode, stepDur * (x.len - 1 + set[arpGate]) * sr, arpPrev, arpPrevN);
    for (int i = 0; i < cnt; ++i) arpPrev[i] = notes[i];
    arpPrevN = cnt;
}
