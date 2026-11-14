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

void DubSynth::render (float* out, float* side, int num)
{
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
            if (seqClk.len != sLen) resync (seqClk, sLen);
            nextStep (seqClk, sLen, seqPat.swing, si == 1 || si == 3 || si == 5, sn, st);
            os = std::max (0L, (long) std::ceil ((st - ppqNow) / inc - 1e-6));
        }
        long o = oa < 0 ? os : os < 0 ? oa : std::min (oa, os);    // samples to the next step (-1: none)
        const long seg = o < 0 ? num - done : std::min ((long) (num - done), o);
        if (seg > 0)
        {
            renderSpan (out + done, side + done, (int) seg);
            seqLitAge ((int) seg);
            ppqNow += seg * inc; done += (int) seg;
            continue;
        }
        if (oa == 0)
        {
            arpClk.lastN = an;
            const double dur = aLen * 60.0 / bpmNow;
            arpFire (an, dur);
            if (arpPoolSize > 0) arpIdleBeats = 0;
            else if ((arpIdleBeats += aLen) > 2.0) arpRunning = false;     // keeps the groove's place for 2 beats between chords
        }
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
        seqPosOut = std::fmod (x, (double) len); seqAbsOut = (long long) std::llround (ppqNow / seqClk.len);
    }
    else { seqPosOut = -1.0; for (auto& x : seqLeft) x = 0; seqLitLo = 0; seqLitHi = 0; }
}

// ---------------------------------------------------------------- note starts
void DubSynth::startNotes (const int* notes, int n, double amp, double accOct, bool rootAll, bool strumOn, double gateSamples, const int* from, int fromN)
{
    if (n > 0) notesStarted.fetch_add (1);
    if (n > 0 && set.i (drum) > 0) { for (int idx = 0; idx < n; ++idx) if (rootAll || idx == 0 || drumKitAll()) drumHit (notes[idx], accOct, amp); return; }   // web: isRoot = chordMode ? idx === 0 : true
    const double strumSamples = strumOn ? set[strum] * .001 * sr : 0.0;
    for (int idx = 0; idx < n; ++idx)
    {
        auto* v = allocate();
        const int f = fromN > 0 ? from[std::min (idx, fromN - 1)] : -1;
        v->start (notes[idx], f, set, sr, ++serial, frame, amp, rootAll || idx == 0, (long) std::lround (idx * strumSamples), accOct);
        v->key = -1;                                                  // not a held key: only its own gate releases it
        const long left = std::max (1L, (long) std::lround (gateSamples));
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
void DubSynth::seqFire (long n, double stepDur)
{
    const int len = std::max (1, std::min (SeqPattern::kSteps, seqPat.len));
    const long nA = std::lround (seqClk.anchor / seqClk.len);
    const long barSteps = std::max (1L, std::lround (barBeatsNow / seqClk.len));      // restart on every bar line when len is not a whole number of bars
    const long period = ((len + barSteps - 1) / barSteps) * barSteps;
    const int i = (int) (((((n - nA) % period) + period) % period) % len);
    const auto& st = seqPat.steps[i];
    if (! st.s) return;
    int notes[kMaxChord];
    int cnt;
    if (st.nCount > 0)          // an exact chord, played as written (the sequencer's octave shifts it)
    {
        cnt = std::min (st.nCount, (int) kMaxChord);
        for (int k = 0; k < cnt; ++k) notes[k] = juce::jlimit (0, 127, st.n[k] + 12 * seqPat.oct);
    }
    else cnt = chordNotes (seqMidi (st.d), notes);
    const bool accent = st.s == 2;
    double amp, oct; stepColour (accent ? 1.2 : .8, amp, oct);
    const double hold = stepDur * (st.l - 1 + seqPat.gate) * sr;
    for (int k = 0; k < cnt; ++k) seqLeft[notes[k]] = std::max (seqLeft[notes[k]], (long) std::max (hold, .06 * sr));   // (at least 60 ms, so a short gate still shows)
    startNotes (notes, cnt, DubVoice::kPeak / std::sqrt ((double) cnt) * amp, oct, false, true, hold, nullptr, 0);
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
