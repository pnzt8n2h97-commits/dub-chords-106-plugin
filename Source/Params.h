#pragma once
// APVTS layout: IDs = the JS keys (PORT_MAP sections 1 and 2).
#include <juce_audio_processors/juce_audio_processors.h>

namespace DubParams
{
enum Id
{
    o1w, o1o, o1d, o1l, o2w, o2o, o2d, o2l, o3w, o3o, o3d, o3l,
    pw, pwMod, subW, subL, nzL, hpf, hpfM,
    fc, fq, fkey, famt, fA, fD, fS, fR,
    aA, aD, aS, aR, vcaMode,
    lfoW, lfoR, lfoDel, vib, lfoD,
    tune, bendDco, bendVcf, modVib, modVcf,
    vmode, porta, juno6, vol,
    chMode, chMix, chDepth, chRate,
    flMode, flSync, flRate, flDepth, flFb, flMix,
    dMode, div, divR, dFb, dTone, dMix, dWidth,
    rSize, rDamp, rMix,
    dHp, dSpread, rPre, boost,
    chordOn, scale, rootKey, cSize, chType, strum,      // chord engine (step 6)     // added in step 6 from the live app (delay lo cut / R offset, reverb pre-delay, master boost)
    seqOn, arpOn, arpPlay, arpStyle, arpDir, arpRate, arpRange, arpHold, arpGate, arpSwing,   // step 7: sequencer + arp (appended)
    drum,                // DRUMS tab: 0 = synth, else a one-shot drum (DubDrums.h); appended
    dmTune, dmDecay, dmTone, dmSnap, dmDrive, dmLevel,   // Drum view / Kit view macros (DrumVoice.h): the only drum controls the DAW can automate; appended
    o1s, o2s, o3s,       // per-DCO semitone offset -24..24 (web o1s/o2s/o3s, patch-only on the web, no knob); appended
    pmDest, pmEnv, pmOsc, // poly-mod (web 14df8db): F-Env / DCO 2 -> DCO 1 pitch and/or VCF; appended
    rShim, rLush,        // reverb Shimmer / Lush (web 4053b28); appended
    flPos,               // flanger / phaser position 0 Before delay, 1 After delay (web 8689414); appended
    rGate,               // gated reverb hold time in s, 0 = off (web 389510d); appended
    fDrum,               // VCF Drums switch: the Freq / Res knobs also low-pass the old / Voice drums + kits (web 0a6eb03); appended
    subAll,              // Juno view: the sub under every chord note, like the 106 (one sub per voice); the UI's Juno view turns it on (web 76de18d); appended
    Count
};

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// Snapshot of every parameter, read once per block
struct Settings
{
    float v[Count] {};
    float operator[] (Id i) const { return v[i]; }
    int   i (Id id) const { return (int) std::lround (v[id]); }
};

struct Refs
{
    std::atomic<float>* p[Count] {};
    void bind (juce::AudioProcessorValueTreeState&);
    void read (Settings& s) const { for (int k = 0; k < Count; ++k) s.v[k] = p[k]->load (std::memory_order_relaxed); }
};
} // namespace DubParams
