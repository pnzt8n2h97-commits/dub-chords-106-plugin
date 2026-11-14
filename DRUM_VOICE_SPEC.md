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

## Step 2 DONE (2026-11-12, web index.html, uncommitted)
voiceHit() + DRUM_VOICE table (33 presets, plain data) + drumMacro {tune,decay,tone,snap,drive,level} (neutral defaults; no UI yet) right after drumHit().
Voice drums = "<old name> (voice)" in an optgroup "Voice" at the end of the drum list. Small deviation from the spec: up to 2+ NOISE slots per drum
(909 Snare, Crash, Tambourine, hats need them) and each TONE osc has its own HPF (rimshots); otherwise as specified.
Verified: tools/drum_voice_compare.mjs (node, headless Chrome, dry render in a fresh OfflineAudioContext per hit, seeded Math.random reset before each hit)
-> all 33 identical to the old drums (max diff 0.00 dB per 10 ms window, same zero-crossings), also toms at other keys. Each macro changes the sound.
Next: step 3 (Drum view: macro row + Tone/Noise/Metal/Click panels, copy the Juno view toggle). Plugin port = step 4.

## Added 2026-11-12 (user asked): cymbal SAMPLES + KITS (web only, uncommitted; plugin does not have them yet)
- SAMPLE path in voiceHit (buffer -> HPF -> LPF -> amp env; Tune = playback rate). DRUM_SAMPLES = 10 CC0 freesound cymbals (HQ previews, 6 s mono mp3, base64 in index.html,
  credits in the comment above it; ids 761434 696239 93907 171489 117003 844857 493688 696210 696226 315630; licence "Creative Commons 0" checked on each page).
  Presets "Ride ... (sample)" / "Crash ... (sample)" in an optgroup "Cymbal samples", levels set to ~-15 dB peak (old 909 Ride -16).
- KITS (reverses the earlier "kit mode later"): DRUM_KITS, 12 slots repeating every octave: C Kick, C# Rim, D Snare, D# Clap, E LoTom, F MidTom, F# CH, G HiTom,
  G# Perc, A Crash, A# OH, B Ride. 7 kits (808, 808 Long, 909, 909 Hard, 909 + Real Cymbals, Dub, Percussion). Optgroup "Kits (each key a drum)". With Chords on only the root plays.
- index.html now ~1.2 MB (samples). For the plugin port (step 4): samples need to be in the C++ side too (embed as binary data).
- Real HI-HATS (CC0 freesound, 10: open 93912 93913 696258, closed 93909 93908 317093 112491, pedal 93910 93911 614391), in "Cymbal & hat samples", levels ~-17 dB peak.
  Choke group 'hat' (v.choke): a new hat hit fades the ringing one in ~6 ms. Kits "909 + Real Cymbals" and "Dub" now use real closed/pedal(G#)/open hats. index.html ~1.55 MB.
- DEMO 'Full drums · house 4/4' (in DEMOS before the drum demos): 909 + Real Cymbals Kit, 4 bars 1/16 124 BPM swing 54, vol .45 (stacked hits peaked +5.7 dB dry at vol 1).
  Kits now play every note of a step (makeVoice: isRoot||DRUM_KITS[drumVoice]); samples decode right after the AudioContext is created (ensureAudio).
- Ride removed from the house demo (user: sounds awful). TODO when the user checks sounds: tame 'Ride Zildjian 20 (sample)' (kit slot B in 909 + Real Cymbals Kit).
- 8 more kits (15 total): Electro, Minimal Techno, Garage, Trap, Lo-fi, Real Hats 808, Latin, Steppers Dub. All slots validated.
- OPEN (user asked how to adjust single sounds in a kit): proposed for Drum view step 3: tap a key -> edit that slot (level/tune/decay/tone + swap drum), saved as per-kit slot overrides; global macros still on top.
- DESIGN (2026-11-12): mocks UI/drum-view-mock.html (approved 'not bad') and UI/kit-view-mock.html (Juno look, pads = one octave, selected-pad editor: swap drum, Level/Tune/Decay/Tone/Pan/Vel sens, mute/solo, choke, EDIT SOUND -> Drum view; edits = kit copy, SAVE AS NEW KIT).
  User decision: Drum view and Kit view are TWO SEPARATE BUTTONS. Open: keep Pan + Vel sens on pads? (unanswered).
- 2026-11-12: user: pads keep PAN and VEL SENS. Next session builds Drum view + Kit view.

## Added 2026-11-13 (user: "not enough rides, make them musically good") - web index.html only, uncommitted, NOT in the AU yet (rebuild AU: make_plugin_ui.py + cmake; page sends the voices as data, no engine change)
- 8 synthesized rides in DRUM_RIDE_PRESETS (group "Rides (voice)"): Studio Wash, Jazz Dark, Dry Tight, Big Wash, Bell, Dub Dark, Bright House, Ping Stick. Built from existing layers (noise ping + shimmer + wash + low body, 808 metal, inharmonic tone partials); highs decay faster than mids like real rides.
- Tuned by MEASUREMENT against the 7 real ride samples (band energy per time window, tools: scratchpad ride.mjs = ride harness) - NOT listened to by the user yet. Old 909 Ride (voice) is ~60% 6-10 kHz with no ping/body, probably why rides sounded awful.
- New kit "Rides Kit": every key a different ride (8 voice + Studio/Meinl Dry/Crisp/K Istanbul samples). Existing kits and demos untouched (Zildjian 20 sample still in '909 + Real Cymbals Kit'; user to say which kits should get a new ride).
- Backup before: ~/Desktop/dub-chords-index.html.bak-2026-11-13-before-rides
