#pragma once
// One free-running LFO, tune, pitch bend and mod wheel, shared by all voices
// (index.html L1833-1841, updLFO L1882-1890, MIDI L2429-2435).
#include "Params.h"
#include "WebAudioDsp.h"
#include "JunoLadder.h"
#include "DubOsc.h"

struct ModFrame
{
    double lfoF = 0;      // LFO -> VCF, cents (before the per-voice delay fade)
    double vib = 0;       // LFO -> DCO pitch, cents (before fade)
    double pwm = 0;       // LFO -> pulse width offset (before fade)
    double pwOff = 0;     // 2*pw - 1
    double pitchBus = 0;  // tune + bend, cents
    double bendF = 0;     // bend -> VCF, cents
    double fcCents = 0;   // 1200*log2(fc/1000), smoothed
    double k = 0;         // ladder feedback, smoothed
    double hpf = 20;      // HPF Std frequency, smoothed
};

struct GlobalMod
{
    double sr = 48000, phase = 0, inc = 0;
    int lfoWave = 0;
    double lfoFGain = 0, vibGain = 0, pwGain = 0, pwOff = 0;
    double bendVal = 0, modVal = 0;
    wa::SetTarget tuneS, bendS, bendPG, bendFG, fcS, kS, hpfS;

    void prepare (double rate, const DubParams::Settings& s)
    {
        sr = rate;
        tuneS.setTau (.02, sr); bendS.setTau (.01, sr); bendPG.setTau (.02, sr); bendFG.setTau (.02, sr);
        fcS.setTau (.015, sr);  kS.setTau (.02, sr);   hpfS.setTau (.02, sr);
        update (s);
        tuneS.snap (tuneS.target); bendS.snap (bendVal); bendPG.snap (bendPG.target); bendFG.snap (bendFG.target);
        fcS.snap (fcS.target); kS.snap (kS.target); hpfS.snap (hpfS.target);
    }

    void update (const DubParams::Settings& s)      // once per block / chunk
    {
        using namespace DubParams;
        lfoWave = s.i (lfoW);
        inc = s[lfoR] / sr;
        lfoFGain = s[lfoD] + modVal * s[modVcf] * 1200.0;
        // a sound with no wheel settings still answers the mod wheel with a light vibrato (like the web page)
        vibGain  = s[vib]  + modVal * (s[modVib] != 0 || s[modVcf] != 0 ? s[modVib] : 0.3) * 100.0;
        pwGain   = s[pwMod] * 0.9;
        pwOff    = 2.0 * s[pw] - 1.0;
        tuneS.target  = s[tune];
        bendPG.target = s[bendDco] * 100.0;
        bendFG.target = s[bendVcf] * 2400.0;
        bendS.target  = bendVal;
        fcS.target    = 1200.0 * std::log2 (s[fc] / 1000.0);
        kS.target     = resK (s[fq]);
        hpfS.target   = s[hpf];
    }

    double lfoValue() const
    {
        switch (lfoWave)
        {
            case 0:  return std::sin (2.0 * wa::kPi * phase);
            case 1:  { const double q = osc::frac (phase + 0.25); return q < 0.5 ? 4.0 * q - 1.0 : 3.0 - 4.0 * q; }
            case 2:  return phase < 0.5 ? 1.0 : -1.0;
            default: return 2.0 * osc::frac (phase + 0.5) - 1.0;
        }
    }

    void tick (ModFrame& f)
    {
        const double l = lfoValue();
        phase += inc; if (phase >= 1.0) phase -= std::floor (phase);
        f.lfoF = l * lfoFGain;
        f.vib  = l * vibGain;
        f.pwm  = l * pwGain;
        f.pwOff = pwOff;
        const double b = bendS.tick();
        f.pitchBus = tuneS.tick() + b * bendPG.tick();
        f.bendF = b * bendFG.tick();
        f.fcCents = fcS.tick();
        f.k = kS.tick();
        f.hpf = hpfS.tick();
    }
};
