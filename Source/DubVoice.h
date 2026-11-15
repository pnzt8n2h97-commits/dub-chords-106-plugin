#pragma once
// One voice: 3 DCOs + sub + noise -> VoiceHPF -> JunoLadder -> VCA (makeVoice, index.html L2131-2260).
#include "DubOsc.h"
#include "DubEnvelopes.h"
#include "GlobalMod.h"
#include "JunoLadder.h"
#include "WebAudioDsp.h"
#include <cstdint>

// The 106's HPF, per voice, between the osc mix and the VCF (L1891-1904)
struct VoiceHPF
{
    int mode = -1;               // hpfM index: Std, Boost, Flat, 240 Hz, 720 Hz
    double lastF = -1;
    int cnt = 0;
    wa::RbjBiquad bq;
    wa::OnePoleHP p1;

    void set (int m, double f, double sr)
    {
        mode = m; bq.reset(); p1.reset(); cnt = 0;
        if (m == 0)      { bq.highpass (f, .707, sr); lastF = f; }
        else if (m == 1) bq.lowshelf (150, 10, sr);
        else if (m == 3) p1.set (240, sr);
        else if (m == 4) p1.set (720, sr);
    }

    double process (double x, int m, double f, double sr)
    {
        if (m != mode) set (m, f, sr);
        switch (mode)
        {
            case 0:
                if ((++cnt & 7) == 0 && std::abs (f - lastF) > 1e-6 * f) { bq.highpass (f, .707, sr); lastF = f; }
                return bq.process (x);
            case 1:  return bq.process (x);
            case 2:  return x;
            default: return p1.process (x);
        }
    }
};

class DubVoice
{
public:
    static constexpr double kPeak = 0.55;     // Decision 2: every voice at 0.55

    // state seen by DubSynth
    bool playing = false;     // rendering audio
    bool counted = false;     // in the JS allVoices set (counts toward the cap)
    bool released = false, killed = false;
    int note = -1;
    int key = -1;             // the key that was played (a chord voice's note differs)
    uint64_t serial = 0;      // age: lower = older

    void start (int midi, double fromMidi, const DubParams::Settings& s, double sr, uint64_t serialNo, const ModFrame& f,
                double level = kPeak, bool isRoot = true, long delaySamples = 0, double accOct = 0);
    void release (const DubParams::Settings& s);
    void kill();

    // one sample, mono; also advances the end timers
    double render (const ModFrame& f, int hpfMode);

private:
    double sr = 48000;
    DubOsc dco[3];
    bool dcoOn[3] {};
    double dcoInc[3] {}, dcoGain[3] {};
    SubOsc sub;
    bool subOn = false;
    double subInc = 0, subGain = 0;
    bool nzOn = false;
    double nzGain = 0;
    uint32_t nzSeed = 1;
    double nzPrev = 0, nzFrac = 0;
    VoiceHPF hp;
    JunoLadder vcf;
    FilterEnv fenv;
    AmpEnv aenv;
    bool gateMode = false;
    double lfoDelN = 0, elapsed = 0;
    // poly-mod (web 14df8db): pmE = the filter envelope's shape 0..1..fS, own copy so it can drive pitch / VCF in cents
    bool pmMod2 = false;      // DCO 2 runs (even at level 0) as the FM source
    double pmIdx = 0;         // DCO 2 -> DCO 1 FM index: DCO 1 freq x (1 + pmIdx * dco2)
    double pmF2 = 0;          // DCO 2 -> VCF cents per unit
    double pmEP = 0, pmEF = 0;// F-Env -> DCO 1 pitch / VCF, cents at env = 1
    bool pmEOn = false;
    double pmE = 0, pmAN = 0, pmAk = 0, pmTgt = 0, pmCoef = 0;
    long pmAcnt = 0;
    double glideCents = 0, glideN = 0, glideCount = 0;
    int coefCnt = 0;
    long startDelay = 0;      // strum: samples before this voice sounds
    long endIn = -1;          // samples until audio stops (-1 = not scheduled)
    long uncountIn = -1;      // samples until it leaves allVoices
};
