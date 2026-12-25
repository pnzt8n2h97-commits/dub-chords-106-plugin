#pragma once
#include <atomic>
// MIDI in, voice allocation, Poly 1 / Poly 2 / Unison, cap + stealing, glide source, sustain
// (index.html L2128, L2262-2263, press/release L2279-2309).
#include "DubVoice.h"
#include "DubDrums.h"
#include "DrumVoice.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

// Patterns the web app saves in a patch ('groove' = arp rhythm, 'seq' = 16-step sequencer); cleaned like cleanGroove / seqClean.
struct ArpPattern
{
    struct Step { bool on = false; float vel = .75f; int len = 1, oct = 0, n = -1; };    // n < 0: auto note
    Step steps[16];
    int motif[16] {}; int motifLen = 0;
    ArpPattern();                       // the app's opening pattern 'X.xx.x.xX.x..xx.', motif 0 2 1 3 1
};
struct SeqPattern
{
    // s: 0 off / 1 on / 2 accent; d: scale steps from the tonic; n[]: exact chord notes (nCount > 0 replaces d); l: hold, in steps
    struct Step { int s = 0, d = 0, nCount = 0, l = 1; int n[8] {}; int p = 100, r = 1, a = 0; };      // p: chance % the step plays, r: ratchet hits inside the step, a: bit per pad (note % 12) accented on its own (drum grid)
    static constexpr int kSteps = 256;
    Step steps[kSteps];
    int len = 16, oct = 0, rate = 0;    // rate = index into the arp rates (the web default is 1/4)
    int hum = 0, vo = 0;                // Human 0-100; voicing 0 off / 1 smooth / 2 open
    float gate = .83f, swing = 50;
    SeqPattern();                       // the web app's opening pattern: three held chords
};

// Pattern slots A-D + SONG (the web seqState `sl`): list[k] holds slot k while it is not the live one (has[k]); the live pattern is DubSynth::seqPat.
struct SeqSlots
{
    SeqPattern list[4]; bool has[4] {};
    int cur = 0; bool song = false; int chainLen = 0; int chain[16] {};
};

class DubSynth
{
public:
    static constexpr int kPool = 96;          // cap 48 + killed tails still fading
    static constexpr int kCap = 48, kJunoCap = 6;

    void prepare (double sampleRate, const DubParams::Settings& s);
    void setSettings (const DubParams::Settings& s);
    void handleMidi (const juce::MidiMessage& m);
    void render (float* out, float* side, int numSamples, float* dsend = nullptr, float* rsend = nullptr);     // out = mono (written), side = (L - R) / 2 of panned drum pads (written)
    // the Voice drum / kit the page sent (message thread); picked up by the audio thread at the next render
    std::atomic<float> synthSweep { -1.0f };      // the page's SWEEP knob for the synth drum in use (semitones above the settled note); < 0 = the drum's own value
    std::atomic<bool> inScale { false };          // IN SCALE (web, owner 22 Dec): a note outside the scale plays the nearest one inside it; patterns keep their own notes
    int snapNote (int midi) const;
    void setDrumProgram (std::unique_ptr<dvoice::Program> p) { const juce::SpinLock::ScopedLockType l (progLock); progPending = std::move (p); progNew = true; }
    // host transport at the start of the next render() span; the step clock advances sample by sample from there
    void setTransport (double ppq, double bpm, bool playing, double barBeats);
    // the loop that is playing (start in host PPQ, length in beats; 0 = none): a sequencer start waits for it to come round (audio thread)
    void setLoop (double origin, double beats) { loopOrg = origin; loopLen = beats; }
    double seqEnd = 1.0e30;      // host PPQ from where the sequencer fires no more steps: a finished loop take stops the pattern (audio thread)
    bool keysHeld() const { return heldCount > 0; }
    double patternBeats (double& origin) const      // the running pattern, rounded up to whole bars (0 = sequencer not running; audio thread)
    {
        if (seqClk.len <= 0 || set.i (DubParams::seqOn) == 0) return 0;
        const long len0 = std::max (1, std::min (SeqPattern::kSteps, seqPat.len)), barSteps = std::max (1L, std::lround (barBeatsNow / seqClk.len));
        origin = seqClk.anchor; return (double) (((len0 + barSteps - 1) / barSteps) * barSteps) * seqClk.len;
    }
    // where the sequencer is in its pattern (steps, fractional; -1 when it is not running) and the absolute step count: read by the UI to light the playhead and to step-record
    std::atomic<uint64_t> notesStarted { 0 };   // counts every note / drum hit started: the looper folds its tail only if none started after the loop ended
    std::atomic<double> seqPosOut { -1.0 }; std::atomic<long long> seqAbsOut { 0 };
    // notes the sequencer is sounding right now (bit k of lo/hi = MIDI note k / k+64): the UI lights those piano keys
    juce::MidiBuffer* outBuf = nullptr; int outBase = 0, outCh = 1; bool outOne = false;      // outOne: only the chord's root goes out
    int outSent[128][8] {}, outSentN[128] {};      // what each held key sent, for its Note Offs
         // the app's MIDI note out: every sequenced / arp note, stamped at its sample in the block
    int outHere = 0;
    int kickAt = -1;      // the first kick drum of this block (sample), -1 = none: HAPTIC > KICK
    std::atomic<uint64_t> seqLitLo { 0 }, seqLitHi { 0 };
    void setPatterns (const ArpPattern& a, const SeqPattern& s, const SeqSlots& sl);
    // ppq of the first pattern start (step 1 of the live pattern) at or after minPpq; before the sequencer runs, the next bar line (audio thread)
    double nextPatternStart (double minPpq) const
    {
        if (seqClk.len > 0)
        {
            const long len0 = std::max (1, std::min (SeqPattern::kSteps, seqPat.len)), barSteps = std::max (1L, std::lround (barBeatsNow / seqClk.len));
            const double period = (double) (((len0 + barSteps - 1) / barSteps) * barSteps) * seqClk.len;
            return seqClk.anchor + std::ceil ((minPpq - seqClk.anchor) / period - 1e-9) * period;
        }
        return std::ceil (minPpq / barBeatsNow - 1e-9) * barBeatsNow;
    }
    std::atomic<int> slotQueue { -1 };          // page: slot picked while playing; takes over when the pattern comes round (web seq.queue)
    std::atomic<int> slotOut { -1 };            // SONG moved to this slot: the UI thread tells the page (then -1 again)   // writes (not adds) mono samples; vol is in MasterBus

private:
    void press (int note);
    void releaseKey (int note);
    void doRelease (int note);
    void trigger (int note);
    void setSustain (bool on);
    void releaseAll();
    bool anyActive() const;
    DubVoice* allocate();
    void enforceCap();

    std::array<DubVoice, kPool> voices;
    GlobalMod mod;
    // FILTER DRUMS (web updDrumFilter): the old / Voice drums + kits go through a low-pass that follows the VCF Freq / Res when fDrum is On (the synth-patch drums already use the VCF)
    std::vector<float> dTmp[2];
    wa::RbjBiquad dfM, dfS; wa::SetTarget dfFreq, dfQ; int dfCount = 0; double dfSetF = 0, dfSetQ = -1;
    drums::Engine drumEng;                  // DRUMS tab: one-shots instead of synth voices while the "drum" param is set
    dvoice::Engine voiceEng;                // ... and the Voice drums / kits ("Voice / Kit")
    std::unique_ptr<dvoice::Program> prog, progPending; bool progNew = false; juce::SpinLock progLock;
    bool drumKitAll() const { return set.i (DubParams::drum) == drums::kVoiceKit && prog && prog->kit; }   // a kit plays every note of a chord (web: isRoot || DRUM_KITS)
    float* sideOut = nullptr;
    bool drumHit (int midi, double accOct, double amp);  // true when a drum was played (the caller then starts no voices)
    ModFrame frame;
    DubParams::Settings set;
    double sr = 48000;

    // the app's `active` (by key), heldStack, pendingRel, lastChord
    bool active[128] {};
    static constexpr int kMaxChord = 8;
    int activeVoice[128][kMaxChord] {};
    uint64_t activeSerial[128][kMaxChord] {};
    int activeCount[128] {};
    int lastChord[kMaxChord] {};
    int lastChordN = 0;
    int chordNotes (int midi, int* out) const;
    bool pending[128] {};
    int held[128] {};
    int heldCount = 0;
    bool sustainOn = false;
    uint64_t serial = 0;

    // ---- step sequencer + arpeggiator (DubSeq.cpp), clocked by the host PPQ ----
    struct Clock { long lastN = 0; double anchor = 0, len = 0; };   // len = step length the clock was synced at (0 forces a resync)
    double loopOrg = 0, loopLen = 0;
    ArpPattern arpPat; SeqPattern seqPat;
    SeqSlots slots; int chainPos = 0; bool seqFresh = true;
    int vlPrev[16] {}; int vlN = 0;                                  // the last sequencer chord (smooth voicing leads from it)
    struct Ratch { bool on = false; double t = 0; SeqPattern::Step st; bool accent = false; double hold = 0; };
    static constexpr int kRatch = 16;
    Ratch ratQ[kRatch];
    void seqPlay (const SeqPattern::Step& st, bool accent, double holdSamples);
    void seqSlotSwitch (int k, long n);
    void fireRatchets();
    double ppqNow = 0, bpmNow = 120, barBeatsNow = 4, freeBeats = 0;
    bool playingNow = false, wasPlaying = false, transportSet = false;
    Clock arpClk, seqClk;
    int arpPrevOn = 0, arpPrevHold = 0, seqPrevOn = 0, schedCount = 0;
    bool sustainWasOn = false;
    bool arpHeldKey[128] {}, arpSus[128] {};
    int arpOrd[128] {};                   // 0 = not in the pool, else press order
    int arpOrdCount = 0, arpHit = 0, arpPoolSize = 0;
    bool arpRunning = false; double arpIdleBeats = 0;
    int arpPrev[32] {}; int arpPrevN = 0;
    juce::Random rng { 1234 };
    struct Sched { int voice = -1; uint64_t serial = 0; long left = 0; };
    static constexpr int kSched = 64;
    Sched sched[kSched];
    static const double kArpRates[6];
    bool arpActive() const { return set.i (DubParams::arpOn) == 1; }
    void arpPress (int note);
    void arpReleaseKey (int note);
    void arpDrop (int note);
    void arpClear();
    void arpSyncSettings();
    int arpNotes (int* out) const;
    int classicNote (const int* played, int n);
    void arpFire (long stepIdx, double stepDur);
    void seqFire (long stepIdx, double stepDur);
    int seqMidi (int d) const;
    long seqLeft[128] {};                   // samples each sequencer note stays lit (audio thread only)
    void seqLitAge (int samples);
    bool nextStep (Clock& c, double stepLen, double swing, bool straight, long& n, double& t) const;
    void startNotes (const int* notes, int n, double amp, double accOct, bool rootAll, bool strumOn, double gateSamples, const int* from, int fromN, int rootIdx = 0, long extraDelay = 0, long noteJit = 0);
    void resync (Clock& c, double stepLen);
    void renderSpan (float* out, float* side, int n, float* dsend, float* rsend);
    void arpSustainOff();
    int scaleNoteAt (int idx) const;
    int degreeFor (int midi) const;
};
