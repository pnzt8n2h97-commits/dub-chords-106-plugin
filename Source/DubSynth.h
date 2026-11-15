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
    struct Step { int s = 0, d = 0, nCount = 0, l = 1; int n[8] {}; };
    static constexpr int kSteps = 256;
    Step steps[kSteps];
    int len = 16, oct = 0, rate = 0;    // rate = index into the arp rates (the web default is 1/4)
    float gate = .83f, swing = 50;
    SeqPattern();                       // the web app's opening pattern: three held chords
};

class DubSynth
{
public:
    static constexpr int kPool = 96;          // cap 48 + killed tails still fading
    static constexpr int kCap = 48, kJunoCap = 6;

    void prepare (double sampleRate, const DubParams::Settings& s);
    void setSettings (const DubParams::Settings& s);
    void handleMidi (const juce::MidiMessage& m);
    void render (float* out, float* side, int numSamples);     // out = mono (written), side = (L - R) / 2 of panned drum pads (written)
    // the Voice drum / kit the page sent (message thread); picked up by the audio thread at the next render
    std::atomic<float> synthSweep { -1.0f };      // the page's SWEEP knob for the synth drum in use (semitones above the settled note); < 0 = the drum's own value
    void setDrumProgram (std::unique_ptr<dvoice::Program> p) { const juce::SpinLock::ScopedLockType l (progLock); progPending = std::move (p); progNew = true; }
    // host transport at the start of the next render() span; the step clock advances sample by sample from there
    void setTransport (double ppq, double bpm, bool playing, double barBeats);
    // where the sequencer is in its pattern (steps, fractional; -1 when it is not running) and the absolute step count: read by the UI to light the playhead and to step-record
    std::atomic<uint64_t> notesStarted { 0 };   // counts every note / drum hit started: the looper folds its tail only if none started after the loop ended
    std::atomic<double> seqPosOut { -1.0 }; std::atomic<long long> seqAbsOut { 0 };
    // notes the sequencer is sounding right now (bit k of lo/hi = MIDI note k / k+64): the UI lights those piano keys
    std::atomic<uint64_t> seqLitLo { 0 }, seqLitHi { 0 };
    void setPatterns (const ArpPattern& a, const SeqPattern& s) { arpPat = a; seqPat = s; }   // writes (not adds) mono samples; vol is in MasterBus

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
    ArpPattern arpPat; SeqPattern seqPat;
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
    void startNotes (const int* notes, int n, double amp, double accOct, bool rootAll, bool strumOn, double gateSamples, const int* from, int fromN);
    void resync (Clock& c, double stepLen);
    void renderSpan (float* out, float* side, int n);
    void arpSustainOff();
    int scaleNoteAt (int idx) const;
    int degreeFor (int midi) const;
};
