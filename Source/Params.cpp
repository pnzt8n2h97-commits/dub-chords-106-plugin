#include "Params.h"
#include "DubDrums.h"
#include <map>
#include <vector>

namespace DubParams
{
namespace
{
enum Kind { F, LOG, INT, CHOICE, BOOL };
struct Def { Id id; const char* key; const char* name; Kind kind; float lo, hi, def; const char* choices; };

const char* kOscWaves = "sawtooth|square|triangle|sine";
const char* kDivs  = "1/2|1/4|Dotted 1/8|1/8|1/8 triplet|1/16";
const char* kDivsR = "= L|1/2|1/4|Dotted 1/8|1/8|1/8 triplet|1/16";

static const juce::String kDrumChoices = drums::choiceList();

const Def defs[] = {
    { o1w, "o1w", "DCO1 Wave",   CHOICE, 0, 0, 0, kOscWaves },
    { o1o, "o1o", "DCO1 Octave", INT,   -2, 2, 0, nullptr },
    { o1d, "o1d", "DCO1 Detune", F,    -50, 50, -6, nullptr },
    { o1l, "o1l", "DCO1 Level",  F,      0, 1, .7f, nullptr },
    { o2w, "o2w", "DCO2 Wave",   CHOICE, 0, 0, 0, kOscWaves },
    { o2o, "o2o", "DCO2 Octave", INT,   -2, 2, 0, nullptr },
    { o2d, "o2d", "DCO2 Detune", F,    -50, 50, 7, nullptr },
    { o2l, "o2l", "DCO2 Level",  F,      0, 1, .7f, nullptr },
    { o3w, "o3w", "DCO3 Wave",   CHOICE, 0, 0, 1, kOscWaves },
    { o3o, "o3o", "DCO3 Octave", INT,   -2, 2, -1, nullptr },
    { o3d, "o3d", "DCO3 Detune", F,    -50, 50, 0, nullptr },
    { o3l, "o3l", "DCO3 Level",  F,      0, 1, .25f, nullptr },
    { pw,    "pw",    "Pulse Width", F, .05f, .95f, .5f, nullptr },
    { pwMod, "pwMod", "PWM",         F, 0, 1, 0, nullptr },
    { subW,  "subW",  "Sub Wave",    CHOICE, 0, 0, 0, "square|sine|triangle" },
    { subL,  "subL",  "Sub Level",   F, 0, 1, 0, nullptr },
    { nzL,   "nzL",   "Noise",       F, 0, 1, 0, nullptr },
    { hpf,   "hpf",   "HPF Freq",    LOG, 20, 12000, 20, nullptr },
    { hpfM,  "hpfM",  "HPF Mode",    CHOICE, 0, 0, 0, "Std|Boost|Flat|240 Hz|720 Hz" },
    { fc,    "fc",    "VCF Freq",    LOG, 40, 16000, 380, nullptr },
    { fq,    "fq",    "VCF Res",     F, .1f, 20, 4, nullptr },
    { fkey,  "fkey",  "VCF Key",     F, 0, 1, .4f, nullptr },
    { famt,  "famt",  "VCF Env Amt", F, -6, 6, 3, nullptr },
    { fA,    "fA",    "VCF Attack",  F, .001f, 3, .003f, nullptr },
    { fD,    "fD",    "VCF Decay",   F, .01f, 4, .55f, nullptr },
    { fS,    "fS",    "VCF Sustain", F, 0, 1, .12f, nullptr },
    { fR,    "fR",    "VCF Release", F, .01f, 5, .7f, nullptr },
    { aA,    "aA",    "Amp Attack",  F, .001f, 3, .005f, nullptr },
    { aD,    "aD",    "Amp Decay",   F, .01f, 3, .45f, nullptr },
    { aS,    "aS",    "Amp Sustain", F, 0, 1, .25f, nullptr },
    { aR,    "aR",    "Amp Release", F, .01f, 5, .5f, nullptr },
    { vcaMode, "vcaMode", "VCA Mode", CHOICE, 0, 0, 0, "Env|Gate" },
    { lfoW,   "lfoW",   "LFO Wave",   CHOICE, 0, 0, 0, "sine|triangle|square|sawtooth" },
    { lfoR,   "lfoR",   "LFO Rate",   LOG, .05f, 12, .3f, nullptr },
    { lfoDel, "lfoDel", "LFO Delay",  F, 0, 3, 0, nullptr },
    { vib,    "vib",    "LFO Vibrato", F, 0, 100, 0, nullptr },
    { lfoD,   "lfoD",   "LFO -> VCF", F, 0, 2400, 0, nullptr },
    { tune,    "tune",    "Tune",          F, -100, 100, 0, nullptr },
    { bendDco, "bendDco", "Bend -> DCO",   F, 0, 12, 2, nullptr },
    { bendVcf, "bendVcf", "Bend -> VCF",   F, 0, 1, 0, nullptr },
    { modVib,  "modVib",  "Mod -> Vibrato", F, 0, 1, .5f, nullptr },
    { modVcf,  "modVcf",  "Mod -> VCF",    F, 0, 1, 0, nullptr },
    { vmode, "vmode", "Voice Mode", CHOICE, 0, 0, 0, "Poly 1|Poly 2|Unison" },
    { porta, "porta", "Portamento", F, 0, 2, 0, nullptr },
    { juno6, "juno6", "Juno 6 Voices", BOOL, 0, 1, 0, nullptr },
    { vol,   "vol",   "Volume", F, 0, 1, .7f, nullptr },
    { chMode,  "chMode",  "Chorus Mode",  CHOICE, 0, 0, 1, "Off|I|II|I+II" },
    { chMix,   "chMix",   "Chorus Mix",   F, 0, 1, .75f, nullptr },
    { chDepth, "chDepth", "Chorus Depth", F, .3f, 2.2f, 1, nullptr },
    { chRate,  "chRate",  "Chorus Rate",  F, .4f, 2.5f, 1, nullptr },
    { flMode,  "flMode",  "Flanger Mode", CHOICE, 0, 0, 0, "Phaser|Flanger" },
    { flSync,  "flSync",  "Flanger Sync", CHOICE, 0, 0, 3, "Free|1/4|1/2|1 bar|2 bars|4 bars|8 bars" },
    { flRate,  "flRate",  "Flanger Rate", LOG, .05f, 2, .3f, nullptr },
    { flDepth, "flDepth", "Flanger Depth", F, 0, 1, .8f, nullptr },
    { flFb,    "flFb",    "Flanger Feedback", F, -.7f, .7f, .45f, nullptr },
    { flMix,   "flMix",   "Flanger Mix",  F, 0, 1, 0, nullptr },
    { dMode,   "dMode",   "Delay Mode",   CHOICE, 0, 0, 2, "Mono|Stereo|Ping-pong|Tape" },
    { div,     "div",     "Delay Time L", CHOICE, 0, 0, 2, kDivs },
    { divR,    "divR",    "Delay Time R", CHOICE, 0, 0, 0, kDivsR },
    { dFb,     "dFb",     "Delay Feedback", F, 0, .95f, .68f, nullptr },
    { dTone,   "dTone",   "Delay Tone",   LOG, 300, 9000, 2200, nullptr },
    { dMix,    "dMix",    "Delay Mix",    F, 0, 1, .4f, nullptr },
    { dWidth,  "dWidth",  "Delay Width",  F, 0, 1, .85f, nullptr },
    { rSize,   "rSize",   "Reverb Size",  F, .5f, 8, 3.5f, nullptr },
    { rDamp,   "rDamp",   "Reverb Damp",  LOG, 500, 14000, 4000, nullptr },
    { rMix,    "rMix",    "Reverb Send",  F, 0, 1, .35f, nullptr },
    { dHp,     "dHp",     "Delay Lo Cut", LOG, 20, 1000, 180, nullptr },
    { dSpread, "dSpread", "Delay R Offset", F, 0, 30, 0, nullptr },
    { rPre,    "rPre",    "Reverb Pre-Delay", F, 0, .15f, 0, nullptr },
    { boost,   "boost",   "Boost",        F, 0, 18, 0, nullptr },
    { chordOn, "chordOn", "Chords",       BOOL, 0, 1, 1, nullptr },
    { scale,   "scale",   "Scale",        CHOICE, 0, 0, 1, "Free (fixed chord)|Dorian|Natural minor|Phrygian|Harmonic minor|Melodic minor|Phrygian dominant|Major|Mixolydian|Lydian|Minor pentatonic" },
    { rootKey, "rootKey", "Key",          CHOICE, 0, 0, 0, "C|C#|D|D#|E|F|F#|G|G#|A|A#|B" },
    { cSize,   "cSize",   "Chord Size",   CHOICE, 0, 0, 1, "Triad|7th|9th|11th|13th" },
    { chType,  "chType",  "Free Chord",   CHOICE, 0, 0, 1, "Minor 7|Minor 9|Minor 11|Dub stack|Major 7|Sus 4 (m7)|Fifth|Open minor" },
    { strum,   "strum",   "Strum",        F, 0, 120, 0, nullptr },
    { seqOn,    "seqOn",    "Sequencer",   BOOL,   0, 1, 0, nullptr },
    { arpOn,    "arpOn",    "Arp",         CHOICE, 0, 0, 0, "Off|On" },
    { arpPlay,  "arpPlay",  "Arp Play",    CHOICE, 0, 0, 0, "Arp|Chord" },
    { arpStyle, "arpStyle", "Arp Pattern", CHOICE, 0, 0, 0, "Smart|Manual" },
    { arpDir,   "arpDir",   "Arp Direction", CHOICE, 0, 0, 0, "Up|Down|Up-Down|Random|As played" },
    { arpRate,  "arpRate",  "Arp Rate",    CHOICE, 0, 0, 3, "1/4|1/8|1/8T|1/16|1/16T|1/32" },
    { arpRange, "arpRange", "Arp Range",   CHOICE, 0, 0, 0, "1 oct|2 oct|3 oct" },
    { arpHold,  "arpHold",  "Arp Hold",    CHOICE, 0, 0, 0, "Off|Hold" },
    { arpGate,  "arpGate",  "Arp Gate",    F, .05f, 1, .5f, nullptr },
    { arpSwing, "arpSwing", "Arp Swing",   F, 50, 75, 50, nullptr },
    { drum,     "drum",     "Drum",        CHOICE, 0, 0, 0, kDrumChoices.toRawUTF8() },
    { dmTune,  "dmTune",  "Drum Tune",  F, -24, 24, 0, nullptr },
    { dmDecay, "dmDecay", "Drum Decay", LOG, .25f, 4, 1, nullptr },
    { dmTone,  "dmTone",  "Drum Tone",  F, -2, 2, 0, nullptr },
    { dmSnap,  "dmSnap",  "Drum Snap",  LOG, .25f, 4, 1, nullptr },
    { dmDrive, "dmDrive", "Drum Drive", F, 0, 4, 0, nullptr },
    { dmLevel, "dmLevel", "Drum Level", F, 0, 2, 1, nullptr },
    { o1s, "o1s", "DCO1 Semitones", INT, -24, 24, 0, nullptr },
    { o2s, "o2s", "DCO2 Semitones", INT, -24, 24, 0, nullptr },
    { o3s, "o3s", "DCO3 Semitones", INT, -24, 24, 0, nullptr },
    { pmDest, "pmDest", "Poly-Mod To", CHOICE, 0, 0, 0, "Pitch|Pitch+VCF|VCF" },
    { pmEnv,  "pmEnv",  "Poly-Mod F-Env", F, -1, 1, 0, nullptr },
    { pmOsc,  "pmOsc",  "Poly-Mod DCO 2", F, 0, 1, 0, nullptr },
    { rShim, "rShim", "Reverb Shimmer", F, 0, 1, 0, nullptr },
    { rLush, "rLush", "Reverb Lush",    F, 0, 1, 0, nullptr },
    { flPos, "flPos", "Flanger Position", CHOICE, 0, 0, 0, "Before delay|After delay" },
    { rGate, "rGate", "Reverb Gate",    F, 0, .6f, 0, nullptr },
    { fDrum, "fDrum", "Filter Drums",   CHOICE, 0, 0, 0, "Off|On" },
    { subAll, "subAll", "Sub Every Note", CHOICE, 0, 0, 0, "Off|On" },
};
static_assert (sizeof (defs) / sizeof (defs[0]) == Count, "one Def per Id");

juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float s, float e, float t) { return s * std::pow (e / s, t); },
             [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
             [] (float s, float e, float v) { return juce::jlimit (s, e, v); } };
}
enum Unit { U_NONE, U_HZ, U_SEC, U_PCT, U_CENT, U_SEMI, U_MS, U_DB, U_PCT100 };

Unit unitOf (const juce::String& k)
{
    static const std::map<juce::String, Unit> m = {
        { "o1d", U_CENT }, { "o2d", U_CENT }, { "o3d", U_CENT }, { "o1l", U_PCT }, { "o2l", U_PCT }, { "o3l", U_PCT },
        { "pw", U_PCT }, { "pwMod", U_PCT }, { "subL", U_PCT }, { "nzL", U_PCT },
        { "hpf", U_HZ }, { "fc", U_HZ }, { "fkey", U_PCT }, { "fA", U_SEC }, { "fD", U_SEC }, { "fS", U_PCT }, { "fR", U_SEC },
        { "aA", U_SEC }, { "aD", U_SEC }, { "aS", U_PCT }, { "aR", U_SEC },
        { "lfoR", U_HZ }, { "lfoDel", U_SEC }, { "vib", U_CENT }, { "lfoD", U_CENT },
        { "tune", U_CENT }, { "bendDco", U_SEMI }, { "dmTune", U_SEMI }, { "bendVcf", U_PCT }, { "modVib", U_PCT }, { "modVcf", U_PCT },
        { "porta", U_SEC }, { "vol", U_PCT },
        { "chMix", U_PCT }, { "flRate", U_HZ }, { "flDepth", U_PCT }, { "flFb", U_PCT }, { "flMix", U_PCT },
        { "dFb", U_PCT }, { "dTone", U_HZ }, { "dMix", U_PCT }, { "dWidth", U_PCT },
        { "rSize", U_SEC }, { "rDamp", U_HZ }, { "rMix", U_PCT },
        { "arpGate", U_PCT }, { "arpSwing", U_PCT100 }, { "dHp", U_HZ }, { "dSpread", U_MS }, { "rPre", U_SEC }, { "boost", U_DB }, { "strum", U_MS } };
    auto it = m.find (k);
    return it == m.end() ? U_NONE : it->second;
}

juce::String fmt (Unit u, float v)
{
    switch (u)
    {
        case U_HZ:   return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz" : juce::String (v, v < 10.0f ? 2 : 0) + " Hz";
        case U_SEC:  return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 2) + " s";
        case U_PCT100: return juce::String (juce::roundToInt (v)) + " %";
        case U_PCT:  return juce::String (juce::roundToInt (v * 100.0f)) + " %";
        case U_CENT: return juce::String (v, 1) + " ct";
        case U_SEMI: return juce::String (v, 1) + " st";
        case U_MS:   return juce::String (v, 1) + " ms";
        case U_DB:   return "+" + juce::String (v, 1) + " dB";
        default:     return juce::String (v, 2);
    }
}

float parseValue (Unit u, const juce::String& t, float fallback)
{
    auto s = t.trim().toLowerCase();
    float mul = 1.0f;
    if (u == U_PCT) mul = 0.01f;
    else if (u == U_HZ && s.contains ("khz")) mul = 1000.0f;
    else if (u == U_SEC && s.endsWith ("ms")) mul = 0.001f;
    auto digits = s.retainCharacters ("0123456789.-+");
    return digits.isEmpty() ? fallback : digits.getFloatValue() * mul;
}

const char* groupOf (const juce::String& k)
{
    static const std::map<juce::String, const char*> m = {
        { "pw", "Voice" }, { "pwMod", "Voice" }, { "subW", "Voice" }, { "subL", "Voice" }, { "nzL", "Voice" },
        { "tune", "Voice" }, { "bendDco", "Voice" }, { "bendVcf", "Voice" }, { "modVib", "Voice" }, { "modVcf", "Voice" },
        { "vmode", "Voice" }, { "porta", "Voice" }, { "juno6", "Voice" }, { "vcaMode", "Envelopes" },
        { "hpf", "Filter" }, { "hpfM", "Filter" }, { "fc", "Filter" }, { "fq", "Filter" }, { "fkey", "Filter" }, { "famt", "Filter" },
        { "fA", "Envelopes" }, { "fD", "Envelopes" }, { "fS", "Envelopes" }, { "fR", "Envelopes" },
        { "aA", "Envelopes" }, { "aD", "Envelopes" }, { "aS", "Envelopes" }, { "aR", "Envelopes" },
        { "lfoW", "LFO" }, { "lfoR", "LFO" }, { "lfoDel", "LFO" }, { "vib", "LFO" }, { "lfoD", "LFO" },
        { "vol", "Master" }, { "boost", "Master" },
        { "chordOn", "Chords" }, { "scale", "Chords" }, { "rootKey", "Chords" }, { "cSize", "Chords" }, { "chType", "Chords" }, { "strum", "Chords" },
        { "seqOn", "Arp / Seq" }, { "arpOn", "Arp / Seq" }, { "arpPlay", "Arp / Seq" }, { "arpStyle", "Arp / Seq" }, { "arpDir", "Arp / Seq" },
        { "arpRate", "Arp / Seq" }, { "arpRange", "Arp / Seq" }, { "arpHold", "Arp / Seq" }, { "arpGate", "Arp / Seq" }, { "arpSwing", "Arp / Seq" }, { "drum", "Drums" },
        { "dmTune", "Drums" }, { "dmDecay", "Drums" }, { "dmTone", "Drums" }, { "dmSnap", "Drums" }, { "dmDrive", "Drums" }, { "dmLevel", "Drums" },
        { "o1s", "Voice" }, { "o2s", "Voice" }, { "o3s", "Voice" },
        { "pmDest", "Poly-mod" }, { "pmEnv", "Poly-mod" }, { "pmOsc", "Poly-mod" },
        { "rShim", "Reverb" }, { "rLush", "Reverb" }, { "rGate", "Reverb" } };
    auto it = m.find (k);
    if (it != m.end()) return it->second;
    if (k.startsWith ("o")) return "Voice";
    if (k.startsWith ("ch")) return "Chorus";
    if (k.startsWith ("fl")) return "Flanger";
    if (k.startsWith ("d") || k == "div" || k == "divR") return "Delay";
    if (k.startsWith ("r")) return "Reverb";
    return "Voice";
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    static const char* order[] = { "Chords", "Voice", "Poly-mod", "Filter", "Envelopes", "LFO", "Chorus", "Flanger", "Delay", "Reverb", "Master", "Arp / Seq", "Drums" };
    std::map<juce::String, std::vector<std::unique_ptr<juce::RangedAudioParameter>>> groups;

    for (const auto& d : defs)
    {
        const juce::ParameterID pid { d.key, 1 };
        const auto u = unitOf (d.key);
        auto& g = groups[groupOf (d.key)];
        switch (d.kind)
        {
            case F:
            case LOG:
            {
                auto range = d.kind == F ? juce::NormalisableRange<float> (d.lo, d.hi) : logRange (d.lo, d.hi);
                g.push_back (std::make_unique<juce::AudioParameterFloat> (pid, d.name, range, d.def,
                    juce::AudioParameterFloatAttributes()
                        .withStringFromValueFunction ([u] (float v, int) { return fmt (u, v); })
                        .withValueFromStringFunction ([u, def = d.def] (const juce::String& t) { return parseValue (u, t, def); })));
                break;
            }
            case INT:
                g.push_back (std::make_unique<juce::AudioParameterInt> (pid, d.name, (int) d.lo, (int) d.hi, (int) d.def, juce::AudioParameterIntAttributes()
                    .withStringFromValueFunction ([] (int v, int) { return v > 0 ? "+" + juce::String (v) : juce::String (v); })));
                break;
            case CHOICE:
                g.push_back (std::make_unique<juce::AudioParameterChoice> (pid, d.name,
                              juce::StringArray::fromTokens (d.choices, "|", ""), (int) d.def));
                break;
            case BOOL:
                g.push_back (std::make_unique<juce::AudioParameterBool> (pid, d.name, d.def > 0.5f));
                break;
        }
    }

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (auto* name : order)
    {
        auto grp = std::make_unique<juce::AudioProcessorParameterGroup> (juce::String ("grp_") + name, name, " | ");
        for (auto& p : groups[name]) grp->addChild (std::move (p));
        layout.add (std::move (grp));
    }
    return layout;
}

void Refs::bind (juce::AudioProcessorValueTreeState& apvts)
{
    for (const auto& d : defs)
    {
        p[d.id] = apvts.getRawParameterValue (d.key);
        jassert (p[d.id] != nullptr);
    }
}
} // namespace DubParams
