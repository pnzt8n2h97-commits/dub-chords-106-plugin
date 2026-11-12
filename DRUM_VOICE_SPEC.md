# Drum voice (Roland-style) - spec, step 1. Nothing is built yet.

Rule: nothing existing is deleted or replaced. The 33 old drums, the "(synth)" drums and every preset stay. The new voice is added as a new group
("Voice" drums) at the END of the drum list. Replacing the old ones happens only after you have listened and approved.

## Why a new voice (not the chord voice)
The chord voice is one line: osc -> HPF -> ladder VCF -> VCA. A Roland drum is parallel paths, each with its own filter and envelope, summed.
Same parts as our engine (oscillators, noise, biquad filters, exponential envelopes, effects chain, master bus), wired the Roland way.
The 33 old recipes already contain exactly these blocks with the numbers fixed in code; the new voice makes those numbers parameters.

## Signal path (per hit)
    TONE  : 1-3 oscillators -> (drive) --------------------------\
    NOISE : white noise -> HPF -> LPF/BPF ------------------------\  each path: own amp envelope + level
    METAL : 6 squares (808 ratios) -> BPF -> HPF ------------------>  sum -> level x velocity -> synth bus (effects, master)
    CLICK : short pulse / noise tick ------------------------------/

## Parameters (every preset = a full set of these)
TONE (osc 1..3)   wave (sine/tri/square), freq ratio to Tune, level
                  pitch env: start Hz, mid Hz, end Hz, time to mid, time to end (exponential; kick = 2 stages, tom = 1)
                  amp env:   attack, decay (time to -60 dB), second stage (level, tau) for cowbell-type shapes
                  drive (tanh) amount
NOISE             level, HPF Hz, filter 2 type (LP/BP/off), Hz, Q, attack, decay
                  burst: count (1 = none, 3 = clap), spacing (s), burst decay
METAL             level, ratio set (6 = hats/cymbals, 2 = cowbell 540+800), pitch multiplier, BPF Hz/Q, HPF Hz/Q, decay
CLICK             level, kind (pulse / noise), Hz, decay
GLOBAL            Tune (semitones, follows key for toms/congas), Decay scale, Tone (brightness of the filters), Level, key-tracking on/off

New operators vs the chord engine: (1) pitch envelope (2-stage), (2) separate envelope per path, (3) METAL bank, (4) burst envelope, (5) click, (6) drive.

## Control screen (Drums tab, "Voice" mode)
Top: preset list (all Voice drums) + a one-row macro strip: Tune, Decay, Tone, Snap (noise+click), Drive, Level.
Below: four small panels (Tone / Noise / Metal / Click) with the detailed knobs above; panels that a drum does not use are dimmed.
The macros move many detailed parameters together; the detail knobs move one.

## Coverage - how each old drum maps
Kicks (808, Long, 909, Hard)   TONE 1 osc, 2-stage pitch env, drive on 909/Hard, CLICK (pulse; 909 adds noise tick)
Toms / congas / bongos         TONE 1 osc + NOISE (LP puff), key-tracking on
Snares (808, 909, Snappy)      TONE 2 osc + NOISE (HPF, +BPF on 909), separate envelopes (fixes the shared-envelope compromise)
Claps (808, 909)               NOISE (BPF) with burst count 3
Rimshots / Clave               TONE 2-3 osc through HPF + very short env
Hats / Open hats / Cymbal / Crash   METAL (6) + NOISE (HPF)
Ride                           METAL (6, x1.5) + TONE triangle 4400
Cowbell                        METAL (2: 540 + 800) + BPF 2640 + 2-stage env
Maracas / Tambourine           NOISE (+ METAL for tambourine)
Everything is representable: all 33 plus every "(synth)" variant become presets of this one voice.

## Verification plan
Each preset is rendered offline in headless Chromium and compared with its old drum (level per 10 ms window, brightness, decay); target within ~1-2 dB.
The plugin gets a C++ port of the same voice; the web app is built first and is the reference.

## Build order
1. This spec (you review).  2. Web voice + presets for all 33, old ones kept.  3. Control screen.  4. Plugin port (new DSP + params, AU/VST3).
5. You compare old vs new by ear.  6. Only then, if you approve: make the Voice drums the default and retire the old recipes.

## Decisions (2026-11-12, from the user)
- Separate "Voice" group at the end of the drum list (no suffix on the old names). Nothing deleted.
- Replacement: IF the Voice drums can replicate the VERY FIRST drums (the 33 original fixed recipes) exactly as they are, they replace those next week
  after the user has tested them. Until then the old drums stay. (Target: sound identical, i.e. well inside the 1-2 dB / same decay and brightness checks.)
- Plugin parameters: only the 6 macros (Tune, Decay, Tone, Snap, Drive, Level) are automatable host parameters. Detail knobs live in the UI and are saved
  with the preset/state, not exposed to the DAW.
- Kit mode (each key a different drum): NOT now, wait.
- Control screen = a "Drum view" button in the Drums tab, like the Juno view toggle: it swaps the panel to the drum voice (macro row on top,
  Tone / Noise / Metal / Click panels below, unused panels dimmed); toggles back to the normal view. Copy the Juno view pattern when building step 3.
  Picking a Voice drum may open Drum view automatically; picking an old drum leaves the view alone.
- The "(synth)" drums made today (kicks/toms/congas/bongos/clave, maracas/hats/tambourine, snares, claps) are kept; the user likes them.
