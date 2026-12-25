#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "DubSynth.h"
#include "JunoChorus.h"
#include "DubFlanger.h"
#include "ClickGen.h"
#include "DubDelay.h"
#include "IrReverb.h"
#include "ReverbShine.h"
#include "MasterBus.h"
#include "HostLooper.h"
#include "AppMidi.h"
#include "HapticBeat.h"
#include <vector>

class DubChordsProcessor : public juce::AudioProcessor
{
public:
    explicit DubChordsProcessor (bool offline = false);      // offline: FREEZE's hidden copy (no MIDI devices)
    // ❄ FREEZE (owner 16 Dec): a hidden copy of this engine (same sound, kit, pattern, tempo) plays the pattern faster than real time.
    // freezeCopy: message thread. renderFreeze: on the copy, any thread; two passes, the 2nd kept so echo / reverb tails ring into the start.
    // loopBeats = the loop now (0 = none); beats = the frozen layer's length (the pattern's, or the loop's when the pattern fits in it).
    std::unique_ptr<DubChordsProcessor> freezeCopy();
    bool renderFreeze (double loopBeats, std::vector<float>& L, std::vector<float>& R, double& beats, double& tempo);
    void prepareToPlay (double sampleRate, int) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Dub Chords 106"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return JucePlugin_ProducesMidiOutput != 0; }
    double getTailLengthSeconds() const override { return 20.0; }   // release + delay feedback + 8 s reverb
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    bool isOpeningSound() const;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

    // Web-app patch file (dub-chords-106 backup JSON): params + groove + sequencer pattern, both directions.
    // The plugin has no sequencer, so groove / seq / view are carried as opaque JSON and written back out unchanged.
    juce::String exportPatchJson (const juce::String& name) const;
    juce::String importPatchJson (const juce::String& text);     // returns the loaded patch's name, or empty on failure
    juce::String patchGroove, patchSeq, patchView;
    juce::String drumName;          // the drum / kit picked in the page's Drums tab, saved so a reopened song shows it
    juce::String presetName;        // the patch the sound came from (page's patch list or the host's program), cleared by an edit; saved so a reopened window / song shows it
    void setMaster (const juce::String& j) { mstJson = j; looper.setMaster (juce::JSON::parse (j)); }      // message thread; saved with the song (AU / VST3: per track), so one project's MASTER never touches another
    juce::String mstJson;          // the page's MASTER strip
    std::map<juce::String, HostLooper::Shelf> songLoops; juce::String songMine; bool autoLoaded = false;      // autoLoaded: the app looked for the autosaved song. SONGS: loops put aside by name; your own song (the page part), "" = you are on it
    juce::String songJson;          // the page's ARRANGE song, kept while the window is closed ("keep" = a project file was opened: the page has its own)
    juce::String drumProgJson;      // the Voice drum / kit the page sent (DrumVoice.h); saved with the song
    void setSynthSweep (float v) { synth.synthSweep.store (v); }
    void setSlotQueue (int k) { synth.slotQueue.store (k); }
    void setInScale (bool on) { synth.inScale.store (on); }
    bool getInScale() const { return synth.inScale.load(); }
    float getSynthSweep() const { return synth.synthSweep.load(); }
    void setDrumProgJson (const juce::String& j) { drumProgJson = j; synth.setDrumProgram (dvoice::parseProgram (j)); }
    void rebuildPatterns();
    void setPatternsFromUi (const juce::String& groove, const juce::String& seq) { patchGroove = groove; patchSeq = seq; rebuildPatterns(); }
    int patternVersion() const { return patVersion.load(); }
    void queueUiMidi (const juce::MidiMessage& m) { const juce::SpinLock::ScopedLockType l (uiLock); uiQ.push_back (m); }   // web UI notes / controllers (message thread -> audio thread)
    int takeSongSlot() { return synth.slotOut.exchange (-1); }
    double seqPosition() const { return synth.seqPosOut.load(); }
    uint64_t seqLit (int hi) const { return hi ? synth.seqLitHi.load() : synth.seqLitLo.load(); }
    uint64_t played (int hi) const { return (hi ? playedHi : playedLo).load (std::memory_order_relaxed); }      // keys held from the DAW / MIDI keyboards (not the page's own keys): the page names the chord + lights them
    std::atomic<uint64_t> playedLo { 0 }, playedHi { 0 };
    long long seqAbsolute() const { return synth.seqAbsOut.load(); }
    // output peaks since the last read (audio thread writes, editor timer reads) for the page's LED meter
    float takePeak (int ch) { return peak[ch].exchange (0.0f, std::memory_order_relaxed); }
    std::atomic<float> peak[2] { 0.0f, 0.0f };
    static constexpr int scopeLen = 1024;      // the newest output samples (L), for the page's SCOPE
    std::atomic<float> scope[scopeLen] {};
    std::atomic<int> scopePos { 0 };
    std::atomic<double> manualBpm { 124.0 };      // tempo from the page's BPM box; used while the host is stopped
    bool hostWas = false, ownRan = false, seqFree = false;   // audio thread: host transport last block; own clock last block; sequencer started while the host was stopped
    std::atomic<int> seqWas { -1 };                          // seqOn last block (-1: unknown, so a loaded song does not start by itself)
    double ownPpq = 0;      // standalone app: its own beat position while PLAY is on (no host transport)
    std::atomic<bool> hostLock { false };         // host is playing: its tempo rules (page box shows it, locked)
    std::vector<juce::MidiMessage> uiEcho;        // audio thread only: this block's on-screen-key events, sent back out as MIDI
    juce::SpinLock uiLock; std::vector<juce::MidiMessage> uiQ;
    juce::MidiBuffer outMidi; bool clkRunning = false;      // the app's MIDI out, built each block
    std::unique_ptr<AppMidi> appMidi;             // standalone apps only: MIDI keyboards (null in a DAW, where the host sends the MIDI)
    std::atomic<bool> seqRecArm { false };        // page: sequencer REC pressed, waiting for a full count-in
    std::atomic<int> seqRecOut { -1 };           // 1 = recording starts now, 0 = cancelled (the UI thread tells the page, then -1)
    int takeSeqRec() { return seqRecOut.exchange (-1); }
    double recTarget = -1.0e30;
    std::atomic<bool> seqStopOut { false };      // a finished loop take stopped the pattern: the UI thread turns seqOn off
    HapticBeat haptic;                            // iPhone app: a tap on every quarter note while the sequencer plays
    std::atomic<bool> clickOn { true }, metroSeq { false };   // page: CLICK button, sequencer REC armed
    HostLooper looper;                            // LOOP / + LAYER, locked to the host's transport while it plays, on our own clock while it is stopped
    uint64_t notesPlayed() const { return synth.notesStarted.load(); }
    int kickAt() const { return synth.kickAt; }      // tests: the kick of the last block

private:
    DubParams::Refs refs;
    DubParams::Settings settings;
    DubSynth synth;
    ArpPattern arpPat; SeqPattern seqPat; SeqSlots seqSlots;
    juce::SpinLock patLock;
    std::atomic<int> patVersion { 1 };
    int patSeen = 0;
    JunoChorus chorus;
    DubFlanger flanger;
    ClickGen clickGen;
    int flPosApplied = 0; double posDuck = 1.0;   // flanger position switch: applied routing + duck gain
    DubDelay delay;
    IrReverb reverb;
    ShimmerShift shimmer; LushTaps lush;          // reverb SHINE (web 4053b28)
    wa::SetTarget shFbG, shOutG, rDryG, lushG, airG;
    wa::RbjBiquad air[2]; double airDb = -1;
    double gateG = 0, gateX = 0; int gateLeft = 0;     // gated reverb (web DubGate + updGate): gate gain, 0..1 crossfade to the gated path, samples of hold left
    std::vector<float> shL, shR, luL, luR, shRing[2];   // shRing: shimmer -> reverb input, one block later (the web loop goes through rPre)
    int shW = 0, shMask = 0;
    MasterBus master;

    void renderFx (float* L, float* R, int n, double ppq, bool synced);
    DubDelay::Settings delaySettings (double bpm) const;
    void updateFx (double bpm);
    void updateShine (bool snap);
    static constexpr double kShimFb = .5;        // web SHIM_FB: the halo rings on but always dies away

    bool justRestored = false;                    // ignore one replay of the restored program index
    bool everRestored = false;
    int currentProgram = 0;                       // last patch chosen from the preset menu (edits afterwards stay in the params)
    double sr = 48000, bpm = 120;
    int chunk = 512;
    wa::SetTarget rSend;
    wa::SetTarget rPreT;                          // reverb pre-delay time (s)
    std::vector<float> preBuf[2];                 // pre-delay lines, 0.5 s like the app's createDelay(.5)
    int preW = 0, preMask = 0;                          // reverb send (rMix)
    double freeTime = 0;                          // seconds since prepare: flanger free-run clock
    std::vector<float> mono, side, dl, dr, rl, rr, fxL, fxR, padD, padR;      // padD / padR: drum pads' ECHO / REVERB sends      // side: (L - R) / 2 of panned drum pads, added after the chorus
};
