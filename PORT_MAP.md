# Dub Chords 106: JS engine -> C++ port map

Source: `~/Desktop/dub-chords/index.html` (line numbers as of 2026-11-11). Now = steps 3-4. Later = after step 4 or never.

## Ground rules
- **Parameter IDs = the JS keys** (`fc`, `fq`, `o1w`...). Patch JSON in step 5 loads straight onto them. Choice params keep the JS option strings, in the same order.
- Every value below is the JS default (`v:`) and range (`min`/`max`). "log" = the app's slider is logarithmic: use a skewed `NormalisableRange` with the same ends.
- Copy WebAudio behaviour, not ideal analogue: the app's sound IS WebAudio. Three WebAudio facts that matter for the port:
  1. `BiquadFilterNode` lowpass/highpass **Q is in dB**: linear Q = 10^(Q/20). So Q .707 -> 1.085, default Q 1 -> 1.122, Q .6 -> 1.072. Coefficients are the RBJ cookbook ones. Lowshelf uses slope S=1, gain in dB.
  2. `setTargetAtTime(v,t,tau)` = one-pole approach in the **linear** domain (`x += (v-x)*(1-exp(-1/(tau*sr)))`). `exponentialRampToValueAtTime` = straight line in log domain. `linearRamp` = straight line.
  3. Built-in oscillators (`sawtooth`/`square`/`triangle`) are band-limited, peak +-1, start at phase 0.
- Sample rate: every coefficient is computed from the host's rate (the app ran at the device rate, usually 48 kHz).
- Real-time safe: no allocation in `processBlock`; voices pre-allocated.

## Class layout (Source/)
| File / class | Does |
|---|---|
| `Params.h/.cpp` `DubParams` | APVTS layout: all IDs, ranges, defaults below |
| `WebAudioDsp.h` | `RbjBiquad` (WebAudio formulas, Q in dB), `OnePoleHP` (`hp1`), `SetTarget` / ramp smoothers |
| `DubOsc.h` `DubOsc` | one DCO: saw / pulse / triangle / sine, PolyBLEP |
| `DubVoice.h/.cpp` `DubVoice` | 3 DCOs + sub + noise -> `VoiceHPF` -> `JunoLadder` -> VCA, both envelopes |
| `JunoLadder.h` `JunoLadder` | the TPT ladder from the worklet |
| `DubEnvelopes.h` `FilterEnv`, `AmpEnv` | the exact WebAudio segment shapes |
| `GlobalMod.h` `GlobalMod` | one LFO, tune, bend, mod wheel (shared by all voices) |
| `DubSynth.h/.cpp` `DubSynth` | MIDI in, voice allocation, modes, cap/stealing, glide source, sustain |
| `JunoChorus.h` `JunoChorus` | DC HPF + chorus I / II / I+II |
| `DubFlanger.h` `DubFlanger` | phaser / flanger, host-synced |
| `DubDelay.h` `DubDelay` | 2-line dub delay, 3 modes |
| `IrReverb.h` `IrReverb` | generated noise IR + `juce::dsp::Convolution` |
| `MasterBus.h` `MasterBus` | volume, compressor, soft limiter |
| `PluginProcessor` | owns all of the above, signal order below |

## Signal order (JS `ensureAudio`, L1792-1830)
voices (sum, mono) -> `duckPre` -> DC HPF 20 Hz -> chorus (dry 1 + wet) -> stereo `bus` -> flanger dry/wet -> `post`
`post` -> master; `post` -> delay send -> delay out -> master and (x0.5) -> reverb in; `post` -> reverb send -> reverb out (x0.8) -> master
master (`vol`) -> `duck` -> compressor -> limiter -> out. (`duck`/`duckPre` = sidechain, unity while it is later.)

---

## 1. Voice (step 3, all NOW)

### DCO 1-3 -> `DubOsc` (in `makeVoice` L2184-2202) NOW
| ID | Range | Default |
|---|---|---|
| `o1w` `o2w` `o3w` | sawtooth, square, triangle, sine (`pulse` alias = square) | saw, saw, square |
| `o1o` `o2o` `o3o` | -2..2 oct, step 1 | 0, 0, -1 |
| `o1d` `o2d` `o3d` | -50..50 cents | -6, 7, 0 |
| `o1l` `o2l` `o3l` | 0..1 | .7, .7, .25 |
- Pitch: mtof(note + 12*oct), cents = detune + tune + bend*bendDco*100 + LFO vibrato (+ unison spread, see Polyphony). Level 0 = oscillator not run.
- Gain: saw/tri/sine `l/3`; square `l/3*0.8`.
- Square = Juno pulse made as **saw(t) - saw(t - d)**, d = width x period (L2191-2199). Port the same way: two PolyBLEP saws with a phase offset = width (keeps the same DC offset and spectrum). Width = clamp((2*pw-1 + LFO*pwMod*0.9 *lfoFade) mapped to 0.04..0.96) (`PW_CLAMP`); width is per period so it holds through bend/vibrato (`PITCH_MUL` does that in JS; in C++ it is automatic when width is a phase fraction).
- Triangle and sine: band-limited (PolyBLAMP triangle, plain sine).

### PWM NOW (`widthSignal` L2168, `updLFO` L1887)
| `pw` | .05..0.95 | .5 | | `pwMod` | 0..1 | 0 |

### Sub osc -> part of `DubVoice` (L2204-2209) NOW
| `subW` | square, sine, triangle | square | | `subL` | 0..1 | 0 |
- One octave below the note, gain `subL*0.4`, gets tune/bend/vibrato and glide. JS: only on the chord root (`isRoot`); with chords off every note is a root. See Decision 1.

### Noise -> part of `DubVoice` (L2211-2215) NOW
| `nzL` | 0..1 | 0 |
- White noise, gain `nzL*0.3`, before the HPF. JS loops a 2 s random buffer; C++ uses a per-voice LCG (sounds the same).

### HPF -> `VoiceHPF` (L1891-1904) NOW
| `hpf` | 20..1500 Hz log | 20 | | `hpfM` | Std, Boost, Flat, 240 Hz, 720 Hz | Std |
- Per voice, after the osc mix, before the VCF. Std = RBJ highpass at `hpf`, Q .707 (dB, see rule 1). Boost = RBJ lowshelf 150 Hz +10 dB. Flat = bypass. 240/720 = 1-pole bilinear HP (`hp1`: w=tan(pi*fc/sr), b=1/(1+w), a1=(w-1)/(1+w)). Freq smoothing tau .02 s. Changes apply to held notes.

### VCF -> `JunoLadder` (worklet L1963-1997, `makeVCF` L2011) NOW
| `fc` | 40..16000 Hz log | 380 | | `fq` | .1..20 | 4 |
| `fkey` | 0..1 | .4 | | `famt` | -6..6 oct | 3 |
- Port the worklet line for line: 4-stage TPT, g=tan(pi*fc/sr), G=g/(1+g), tanh on the input stage, feedback k = `resK(fq)` = 4.1*sqrt(x)+0.4*x^8, x=fq/20 (smoothed tau .02); output x 1.5*sqrt(1+k); LCG noise 2e-5 added to input (seed 22222); fc clamped 8 Hz..0.45*sr; coefficients every 4 samples when modulated.
- Cutoff = 1000 Hz x envelope multiplier x 2^(cents/1200), cents = 1200*log2(fc/1000) (smoothed tau .015) + LFO*lfoD*lfoFade + mod wheel*modVcf*1200*LFO + bend*bendVcf*2400.
- Key follow: base = 1000 * 2^(fkey*(note-60)/12).
- The biquad fallback (L2020-2034) is NOT ported.

### Filter envelope -> `FilterEnv` (L2150-2157, release L2244) NOW
| `fA` | .001..3 s | .003 | | `fD` | .01..4 s | .55 |
| `fS` | 0..1 | .12 | | `fR` | .01..5 s | .7 |
- Acts on the cutoff in Hz, relative to `base`: start `base`; attack = exponential ramp to base*2^famt over max(fA,.002) s; decay = setTarget to base*2^(famt*fS), tau max(fD,.01)/3; release = from the current value, setTarget back to `base`, tau max(fR,.01)/3. (Decay/release are linear-Hz one-poles, attack is log-linear: keep this mix.)

### Amp envelope + VCA -> `AmpEnv` (L2159-2164, L2239-2253) NOW
| `aA` | .001..3 s | .005 | | `aD` | .01..3 s | .45 |
| `aS` | 0..1 | .25 | | `aR` | .01..5 s | .5 |
| `vcaMode` | Env, Gate | Env |
- Env: linear 0 -> peak over max(aA,.002); setTarget peak*aS, tau max(aD,.01)/3; release setTarget 0, tau max(aR,.01)/3 from the current value.
- Gate: linear 0 -> peak over 4 ms; release tau .01 s (R = .03).
- Voice ends at release + 2R + 0.1 s (JS stops the oscs there; at 2R the level is -52 dB).
- Kill (steal / Poly 2 / unison): setTarget 0, tau 8 ms, voice ends 60 ms later.
- Peak per voice = 0.55 (see Decision 2). Velocity is ignored by the app (`press` never reads it) -> ignored now too.

### LFO -> `GlobalMod` (L1833-1835, `updLFO` L1882, fade L2141-2144) NOW
| `lfoW` | sine, triangle, square, sawtooth | sine | | `lfoR` | .05..12 Hz log | .3 |
| `lfoDel` | 0..3 s | 0 | | `vib` | 0..100 cents | 0 |
| `lfoD` | 0..2400 cents | 0 |
- ONE free-running LFO for all voices (not retriggered). Outputs: filter cents (`lfoD + mod*modVcf*1200`), pitch cents (`vib + mod*modVib*100`), PWM (`pwMod*0.9`).
- Delay: per voice, each LFO path fades linearly 0 -> 1 over `lfoDel` from note start (off below 5 ms).

### Tune / bend / mod wheel -> `GlobalMod` (L1836-1841, L1889-1890, MIDI L2429-2435) NOW
| `tune` | -100..100 cents | 0 | | `bendDco` | 0..12 st | 2 |
| `bendVcf` | 0..1 | 0 | | `modVib` | 0..1 | .5 |
| `modVcf` | 0..1 | 0 |
- MIDI pitch bend -> -1..1 (smoothed tau .01). CC1 -> mod 0..1. CC64 sustain (>=64 holds note-offs). CC120/123 -> release all.

### Polyphony / modes -> `DubSynth` (L2128, L2262-2263, L2279-2309) NOW
| `vmode` | Poly 1, Poly 2, Unison | Poly 1 | | `porta` | 0..2 s | 0 |
- Poly 1: new voice per note, release tails overlap. Cap 48.
- Poly 2: same, but re-pressing a key kills that key's own release tail.
- Unison: mono, last note wins, a held-key stack falls back on release. DCO1 detune -9 c, DCO2 +9 c. Old voice: kill if porta>0, else release.
- Stealing when over the cap: first a voice already in release (oldest first), else the oldest; stolen voice = kill.
- Portamento: each new note glides from the **previous note's pitch** (JS `lastChord`, any mode) as an exponential-in-Hz ramp over `porta` s; DCOs, sub and pulse width follow. Off when porta <= .001 or same pitch.

### 6-voice Juno mode -> `DubSynth` NOW
| `juno6` (new bool) | off/on | off |
- Cap 6 instead of 48, same stealing rule (L2262: `juno.on && juno.six`). This is the only part of the Juno view in step 3.

### Volume NOW
| `vol` | 0..1 | .7 | master gain.

---

## 2. Effects (step 4, NOW unless marked)

### DC high-pass NOW (L1808) — RBJ highpass 20 Hz, Q .707 (dB), mono, before the chorus.

### Chorus -> `JunoChorus` (L1850-1881) NOW
| `chMode` | Off, I, II, I+II | I | | `chMix` | 0..1 | .75 |
| `chDepth` | .3..2.2 x | 1 | | `chRate` | .4..2.5 x | 1 |
- Dry path gain 1 always (centre). Wet: lowpass 7500 Hz Q .6 (dB) -> two delays, base 3.505 ms, swept +- 1.845 ms*chDepth by one triangle LFO in opposite phase (I .513 Hz, II .863 Hz, x chRate), panned -0.95/+0.95 (WebAudio equal-power panner), wet gain chMix.
- I+II: own engine, 9.75 Hz, base 3.5 ms +- .2 ms, pan 0 (mono), gain chMix*0.7.
- All three LFOs run all the time; mode only fades wet gains (tau .03). Linear-interpolated delay reads.

### Flanger / phaser -> `DubFlanger` (L2040-2115) NOW
| `flMode` | Phaser, Flanger | Phaser | | `flSync` | Free, 1/4, 1/2, 1 bar, 2 bars, 4 bars, 8 bars | 1 bar |
| `flRate` | .05..2 Hz log | .3 | | `flDepth` | 0..1 | .8 |
| `flFb` | -0.7..0.7 | .45 | | `flMix` | 0..1 | 0 |
- Port the worklet line for line (6 all-pass stages 200 Hz..200*2^(1+3.5*depth), fb*.85, coeffs every 16 samples; flanger .3 ms + (.5+4.5*depth) ms, clamp +-1.5; right channel phase +.12).
- Mix: dry 1-.5*sqrt(mix), wet .5*sqrt(mix); mix 0 = exactly dry.
- Synced rate = bpm/60/beats(1/4=1 ... 8 bars=32); phase from the **host's PPQ position** (replaces `beatAnchor`). No host transport -> free-run from plugin start.
- Note: these params are "performance" in the app (`PERF`, never stored in patches).

### Dub delay -> `DubDelay` (L1812-1825, `updDelay` L1918-1942) NOW
| `dMode` | Mono, Stereo, Ping-pong | Ping-pong | | `div` | 1/2, 1/4, Dotted 1/8, 1/8, 1/8 triplet, 1/16 | Dotted 1/8 |
| `divR` | = L, + the same list | = L | | `dFb` | 0..0.95 | .68 |
| `dTone` | 300..9000 Hz log | 2200 | | `dMix` | 0..1 | .4 |
| `dWidth` | 0..1 | .85 |
- Each line: in -> delay -> RBJ lowpass `dTone` (Q 1 dB) -> RBJ highpass 180 Hz (Q 1 dB) -> self / cross feedback and out -> panner. Mode gains exactly as L1930-1939.
- Time = 60/bpm * div, clamped .01..4.9 s, **bpm from the host**. Time changes glide (setTarget tau .12 s) = tape wobble: use a smoothed, interpolated read.
- Delay out -> master and 0.5 -> reverb.
- Not ported: `bpm` param (host tempo instead), "throw" button and `fxFlush` tail cut on patch change (later, with presets).

### Reverb -> `IrReverb` (L1827-1831, `makeIR` L1945-1956) NOW
| `rSize` | .5..8 s | 3.5 | | `rDamp` | 500..14000 Hz log | 4000 | | `rMix` | 0..1 | .35 |
- Stereo IR, length rSize s: white noise through a one-pole LP whose cutoff falls rDamp -> .15*rDamp, envelope (1-x)^2.5, 10 ms fade-in. Fixed seed (JS uses Math.random).
- Rebuild the IR off the audio thread, 200 ms after the last change (`queueIR`).
- WebAudio `ConvolverNode` normalises the IR (`normalize` = true). Copy its normalisation (spec: scale by 1/sqrt(sum of squares) x calibration) and fix the exact level in step 6.
- Return gain 0.8.

### Master bus -> `MasterBus` (L1792-1800) NOW
- Gain `vol` -> compressor: threshold -10 dB, ratio 6, attack 5 ms, release 200 ms, knee 30 dB (WebAudio default). The Chromium/WebKit compressor also has ~6 ms look-ahead and automatic make-up gain: emulate it, then match it by measurement in step 6.
- Then limiter: x0.5 -> curve (|x|<=.45 passes, above: .45 + .05*tanh((|x|-.45)/.05)) -> x2, 2x oversampled. Net: transparent below 0.9, soft ceiling toward 1.0.
- Analyser / scope / meter: not needed.

---

## 3. LATER (not in steps 3-4)
| JS part | Where | Plan |
|---|---|---|
| Chord engine: `scale`, `rootKey`, `cSize`, `chType`, chord on/off, `strum`, `getNotes`, chord level 0.55/sqrt(n) | L556-587, L1717-1729, L2271-2278 | later ("chords synced to host") |
| Arpeggiator / smart groove (`arp*`, groove steps) | L698-967 | later |
| Step sequencer (`seq*`) | ~L3230-3443 | later |
| Sidechain "invisible kick" (`scOn`, `scPat`, `scTarget`, `scDepth`, `scAtk`, `scRel`) | L3855-3884 | later (host-synced; the gain points `duck`/`duckPre` exist now at unity) |
| Juno view patch translation (`junoTranslate`, one ADSR, 7-bit steps, `JUNO_BASE`) | L3446-3526 | later, with presets (step 5 or after) |
| DeepMind view (`dmTranslate`) | L3716-3747 | later |
| Delay throw, fx tail flush on patch change | L1906-1917, L2320 | later (with presets) |
| Accent / ghost colour (`accOct`, step amp) and sequenced `gateAt` | L840-860 | later (only arp/seq use it) |
| Velocity | app ignores it | later, optional |
| MIDI learn / CC templates / controllers, Juno SysEx, DeepMind NRPN, MIDI clock, Link | L2440-2700, L3561-3680 | not ported (DAW automation instead) |
| Recorder, looper, sample-pack export, output picker, sync, UI | various | not ported |

## Decisions (approve or change)
1. **Sub osc in the plugin:** JS puts the sub only under the chord root; in a DAW each MIDI note is its own voice. Plan: sub on every note (= the app with Chords off). Alternative later: sub only on the lowest held note.
2. **Level per voice:** the app plays a single note at 0.55 and an n-note chord at 0.55/sqrt(n) each. Plugin: every voice at 0.55 (= app with Chords off). A 4-note DAW chord is then ~6 dB louder than the same chord from the app's chord button; step 6 compares single notes, or the chord engine (later) restores the scaling.
3. **Tempo:** delay times, flanger sync use the host tempo; `bpm` is not a plugin parameter.
4. **Juno 6-voice** is a plain bool param `juno6`, separate from the later Juno patch translation.

## Saving tokens, step by step (what you do)
- **Every step:** run `/clear` first, pick the model from `PLUGIN_PLAN.md`, and start with one line: "Do step N of PLUGIN_PLAN.md, use PORT_MAP.md." Do not paste code or logs; give file paths.
- **Step 3 (Opus):** say "read only PORT_MAP.md sections 1 and the line numbers it lists, not the whole index.html". The map already has every number, so the 420 KB file does not need to be read again. Ask for the build to run in the background and only the errors to be shown.
- **Step 4 (Opus for DSP, then Sonnet for knobs):** split it in two sessions: chorus + effects on Opus (map section 2), then `/clear` and do the knobs/state on Sonnet. Knobs are boilerplate and cost far less on Sonnet.
- **Step 5 (Sonnet):** the web app's export button needs your OK; after that the plugin only reads the JSON, so no session needs to open index.html.
- **Step 6 (Opus):** render the WAVs yourself with the loopback setup and give file paths; ask for numbers (dB per patch) rather than long explanations.
- **Build errors / quick questions:** use Haiku (paste only the first error).
- **When a session gets long** (many tool calls), ask for a short hand-over note in this folder, then `/clear` and continue from the note.

## Verification (for steps 3-4, not this step)
- Step 3: GarageBand, chords + filter sweep; check each `vmode`, `juno6` steals at the 7th note, porta glides.
- Step 6: WAV renders app vs plugin, ~10 patches within ~1 dB.
