#include "DubVoice.h"

using namespace DubParams;

void DubVoice::start (int midi, double fromMidi, const Settings& s, double rate, uint64_t serialNo, const ModFrame& f, double level, bool isRoot, long delaySamples, double accOct)
{
    startDelay = delaySamples;
    sr = rate;
    note = midi; serial = serialNo;
    playing = counted = true; released = killed = false;
    endIn = uncountIn = -1;

    // DCOs (L2184-2202): detune and level are read at note start, like the app
    const double uni = s.i (vmode) == 2 ? 9.0 : 0.0;      // Unison widens DCO1/2 detune
    for (int i = 0; i < 3; ++i)
    {
        const Id w = (Id) (o1w + 4 * i), o = (Id) (o1o + 4 * i), d = (Id) (o1d + 4 * i), l = (Id) (o1l + 4 * i);
        const double lvl = s[l];
        dcoOn[i] = lvl > 0;
        if (! dcoOn[i]) continue;
        const int oct = 12 * s.i (o) + s.i ((Id) (o1s + i));      // + per-DCO semitone offset (web o1s/o2s/o3s)
        const double det = s[d] + (i == 0 ? -uni : i == 1 ? uni : 0.0);
        const auto wave = (Wave) s.i (w);
        dcoInc[i] = wa::mtof (midi + oct) * std::pow (2.0, det / 1200.0) / sr;
        dcoGain[i] = wave == Wave::Square ? lvl / 3.0 * 0.8 : lvl / 3.0;
        dco[i].start (wave);
    }

    // POLY-MOD (makeVoice, web 14df8db)
    pmMod2 = false; pmIdx = pmF2 = pmEP = pmEF = 0; pmEOn = false; pmE = 0;
    {
        const double env = s[pmEnv], o2 = s[pmOsc];
        const int dest = s.i (pmDest);
        const bool toP = dest != 2 && dcoOn[0], toF = dest != 0;
        if (env != 0 && (toP || toF))
        {
            pmEOn = true;
            if (toP) pmEP = (env < 0 ? -1.0 : 1.0) * env * env * 4800.0;
            if (toF) pmEF = env * 2400.0;
            pmAN = std::max ((double) s[fA], .002) * sr; pmAcnt = 0;
            pmTgt = s[fS]; pmCoef = 1.0 - std::exp (-1.0 / (std::max ((double) s[fD], .01) / 3.0 * sr));
        }
        if (o2 > 0 && (toP || toF))
        {
            pmMod2 = true;
            if (! dcoOn[1])         // DCO 2 only modulates: web makes a plain oscillator (its own detune, no unison spread)
            {
                const int oct = 12 * s.i (o2o) + s.i (o2s);
                dcoInc[1] = wa::mtof (midi + oct) * std::pow (2.0, s[o2d] / 1200.0) / sr;
                dco[1].start ((Wave) s.i (o2w));
            }
            if (toP) pmIdx = o2 * o2 * 4.0;
            if (toF) pmF2 = o2 * 3600.0;
        }
    }

    // Sub one octave down (Decision 1: under every note)
    subOn = s[subL] > 0 && (isRoot || s.i (subAll) == 1);        // the app puts the sub under the chord root only; Juno view (subAll) under every note
    if (subOn) { subInc = wa::mtof (midi - 12) / sr; subGain = s[subL] * 0.4; sub.start (s.i (subW)); }

    nzOn = s[nzL] > 0;
    nzGain = s[nzL] * 0.3;
    nzSeed = (uint32_t) (serialNo * 2654435761u + 12345u) | 1u;
    nzPrev = 0;
    nzFrac = (double) ((nzSeed * 2246822519u) >> 8) / 16777216.0;   // WebAudio reads the noise buffer at a random fractional offset: linear interpolation = mild low-pass (step 6)

    // Portamento from the previous note's pitch, exponential in Hz = linear in cents
    glideCents = 0; glideN = 0; glideCount = 0;
    if (fromMidi >= 0 && s[porta] > .001 && fromMidi != midi)
    {
        glideCents = (fromMidi - midi) * 100.0;
        glideN = s[porta] * sr;
    }

    // LFO delay fade
    lfoDelN = s[lfoDel] > .005 ? s[lfoDel] * sr : 0.0;
    elapsed = 0;

    hp.set (s.i (hpfM), f.hpf, sr);
    vcf.reset();
    coefCnt = 0;

    const double base = 1000.0 * std::pow (2.0, s[fkey] * (midi - 60) / 12.0);
    fenv.start (base, base * std::pow (2.0, (double) s[famt] + accOct), base * std::pow (2.0, s[famt] * s[fS]), s[fA], s[fD], sr);

    gateMode = s.i (vcaMode) == 1;
    aenv.start (level, s[aA], s[aD], s[aS], gateMode, sr);
}

void DubVoice::release (const Settings& s)
{
    if (released || killed) return;
    released = true;
    const double R = gateMode ? .03 : std::max ((double) s[aR], .01);
    aenv.releaseTau (R / 3.0, sr);
    fenv.release (s[fR], sr);
    if (pmEOn) { pmAcnt = (long) pmAN; pmTgt = 0; pmCoef = 1.0 - std::exp (-1.0 / (std::max ((double) s[fR], .01) / 3.0 * sr)); }   // hold, then fall like the filter env
    endIn = (long) ((R * 2 + .1) * sr);
    uncountIn = endIn + (long) (.1 * sr);      // JS cleanup runs 100 ms after the oscillators stop
}

void DubVoice::kill()
{
    if (killed) return;
    killed = true; counted = false;
    aenv.releaseTau (.008, sr);
    endIn = (long) (.06 * sr);
    uncountIn = -1;
}

double DubVoice::render (const ModFrame& f, int hpfMode)
{
    if (uncountIn >= 0 && --uncountIn < 0) counted = false;
    if (! playing) return 0.0;
    if (startDelay > 0) { --startDelay; return 0.0; }
    if (endIn >= 0 && --endIn < 0) { playing = false; return 0.0; }

    const double fade = lfoDelN > 0 ? std::min (1.0, elapsed / lfoDelN) : 1.0;
    elapsed += 1.0;
    double gc = 0;
    if (glideN > 0)
    {
        gc = glideCents * (1.0 - std::min (1.0, glideCount / glideN));
        glideCount += 1.0;
    }
    const double pitchMul = std::exp2 ((f.pitchBus + f.vib * fade + gc) / 1200.0);
    const double x = wa::clampd (f.pwOff + f.pwm * fade, -1.0, 1.0);
    const double width = wa::clampd ((x + 1.0) * 0.5, .04, .96);

    double sig = 0;
    double pmCents = 0, pmEv = 0;
    if (pmEOn)
    {
        if (pmAcnt < (long) pmAN) pmE = (double) ++pmAcnt / pmAN;      // linear attack 0 -> 1 over fA
        else pmE += (pmTgt - pmE) * pmCoef;                             // then toward fS (or 0 after release)
        pmEv = pmE;
        pmCents = pmEP * pmE;
    }
    double m2 = 0;
    if (dcoOn[1] || pmMod2)
    {
        m2 = dco[1].tick (dcoInc[1] * pitchMul, width);
        if (dcoOn[1]) sig += m2 * dcoGain[1];
    }
    if (dcoOn[0])
    {
        double inc = dcoInc[0] * pitchMul * (1.0 + pmIdx * m2);
        if (pmCents != 0) inc *= std::exp2 (pmCents / 1200.0);
        sig += dco[0].tick (inc, width) * dcoGain[0];
    }
    if (dcoOn[2]) sig += dco[2].tick (dcoInc[2] * pitchMul, width) * dcoGain[2];
    if (subOn) sig += sub.tick (subInc * pitchMul) * subGain;
    if (nzOn)
    {
        nzSeed = nzSeed * 1664525u + 1013904223u;
        const double w = (double) (nzSeed >> 8) / 8388608.0 - 1.0;
        sig += ((1.0 - nzFrac) * w + nzFrac * nzPrev) * nzGain;
        nzPrev = w;
    }

    sig = hp.process (sig, hpfMode, f.hpf, sr);

    const double envHz = fenv.tick();
    const double pmF = pmEF * pmEv + pmF2 * m2;
    if ((coefCnt++ & 3) == 0 || pmF2 != 0)        // coefficients every 4 samples (every sample with audio-rate DCO 2 -> VCF)
        vcf.setCutoff (envHz * std::exp2 ((f.fcCents + f.lfoF * fade + f.bendF + pmF) / 1200.0), sr);
    const double y = vcf.process (sig, f.k);
    return y * aenv.tick();
}
