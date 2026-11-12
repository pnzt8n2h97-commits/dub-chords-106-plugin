# Dub Chords 106 — AU/VST3 plugin plan (core instrument)

Goal: AU + VST3 instrument that plays DAW MIDI with the Dub Chords voice, filter,
envelopes and chorus, sounding close to the web app (~/Desktop/dub-chords/index.html).
Rules: work only in this folder (web app untouched, except the patch-export button in
step 5, which needs the user's OK). Compare the sound against the app at each step.
Ask before installs, builds into ~/Library, pushes.

## Models
- Opus 5.5: planning, DSP porting (filter, chorus, envelopes), sound-matching, hard bugs
- Sonnet 5.5: setup, CMake, parameters/knobs, patch loader, compile fixes, GarageBand tests
- Haiku 5.5: quick questions, build-log reading
Target split ~40% Opus / ~55% Sonnet / ~5% Haiku. One session = one step, /clear between.

## Steps
1. Setup (Sonnet): install CMake + JUCE, empty JUCE instrument (AU+VST3, MIDI in), builds,
   shows in GarageBand, plays a sine. [x] 2026-11-11 builds + passes auval; GarageBand
   check done 2026-11-11 (plugin loads on a track, meter shows signal; sound is a bare sine placeholder). Build: cmake -B build -G Xcode; cmake --build build --config
   Release --target DubChords_AU DubChords_VST3; copy to ~/Library/Audio/Plug-Ins/.
   JUCE 8.0.12 cloned in ./JUCE (gitignored). AU id: aumu Dc06 Dubc.
2. Engine map (Opus, plan mode): read index.html, write PORT_MAP.md (JS fn -> C++ class,
   params + ranges, now vs later). User approves. No code. [x] 2026-11-11 PORT_MAP.md approved.
3. Voice port (Opus): osc, sub, noise, ZDF ladder, HPF, envelopes, VCA, polyphony,
   6-voice Juno mode. Done: chords + filter sweep in GarageBand. [x] 2026-11-11 builds, passes auval;
   GarageBand: 16-bar chord MIDI (test/chords.mid) plays, VCF Freq sweep live, meters show signal.
   Not yet checked by ear per mode: Poly 2, Unison, porta, juno6 7th-note steal. No limiter until step 4.
4. Chorus + effects (Opus), then knobs (Sonnet): automatable params, state saved in song. [x]
   DSP half done 2026-11-11: JunoChorus (DC HPF + I/II/I+II), DubFlanger (worklet port, host PPQ sync),
   DubDelay (2 stereo lines, 3 modes, host tempo), IrReverb (seeded noise IR, WebAudio normalisation,
   rebuilt 200 ms after changes), MasterBus (vol, compressor emulation, 2x limiter); params = JS keys.
   Builds, passes auval, offline render OK; GarageBand (fresh project, Dub Chords only, no GB fx): new params
   show, test/chords.mid plays in stereo, meter shows a delay/reverb tail 5-7 s after the last chord; user confirmed by ear 2026-11-11. Delay fb above ~.8 self-oscillates (as the app's math does);
   a soft ceiling at +-2 inside the loop stops inf. Compressor and reverb level to be matched in step 6.
   Knobs/state half done 2026-11-11: units+groups in Params.cpp, stateVersion tag; GarageBand: save/reopen restores edits, VCF Freq automation drives the param (379.9 Hz at bar 1 -> 204.9 Hz at end); Delay Mix not separately tried (same param path).
5. Patches (Sonnet): preset menu in plugin loads all 319 (read-only export, web app untouched). [x] 2026-11-11
   tools/gen_presets.py -> Source/PresetData.h; 319 programs "Tab: name"; GarageBand AU Presets menu lists them, Brass 1 / Sub Bass
   set the matching knobs, preset name + a later edit survive save/reopen; auval passes. User tab (browser-local) not exported;
   keys without params: scale/rootKey/cSize/chType/strum (later step). Sound differences not judged by ear.
6. Sound match (Opus): WAV renders app vs plugin (existing loopback capture setup),
   ~10 patches within ~1 dB, then user listens. [x] 2026-11-11 12 patches within ~0.5 dB overall level (see side-session-notes step6-sound-match.md); builds, auval passes; user listening test pending (install needs OK).

6b. Chords + patch files (done 2026-11-11, installed, user listening test pending): chord engine (chordOn/scale/rootKey/cSize/chType/strum,
   sub on root only, level .55/sqrt(n)), 'Spacious Chord Stab' (program 319), live-app params dHp/dSpread/rPre/boost, Import/Export
   patch buttons in the editor using the web app's backup JSON ({app:'dub-chords-106',patches:{name:{params,groove,seq,view}}});
   groove/seq/view carried opaque in plugin state. Open: Spacious 1-2 dB under web at vol 1 + boost 9; chords not A/B'd vs web.
7. Sequencer + arpeggiator synced to host PPQ (Sonnet). [x] 2026-11-11 built, offline-render verified; installed, auval PASS on this build.
   Source/DubSeq.cpp (ported from the web arp*/seq* code), params appended at the END: seqOn, arpOn, arpPlay, arpStyle, arpDir, arpRate,
   arpRange, arpHold, arpGate, arpSwing (group "Arp / Seq"; choice names match the web patch strings, so patches round-trip).
   Patterns come from patchGroove / patchSeq (cleaned like cleanGroove/seqClean, web defaults if absent) and are still exported unchanged.
   Clock: step n starts at n*stepBeats of the host PPQ (swing on odd steps of 1/8, 1/16, 1/32); pattern position counts from the bar
   line at/before where playback started or jumped (loop wrap / locate -> restart in sync; time signature from the host, default 4/4).
   Sequencer plays only while the host transport runs; arp follows the same grid when running, free-runs at the host tempo when stopped.
   Offline render (scratchpad harness): onset timing std 0.1 ms vs the grid at 90 and 124 bpm, same after loop jumps and mid-bar starts.
   Not ported: arp LFO-delay shared fade-in, groove maker (NEW GROOVE / MUTATE), step editing UI (generic editor only), MIDI-clock/Link.
   Web-app change DONE (user OK 2026-11-11): index.html seqTick restarts a pattern that is not a whole number of bars at step 1 on every bar line (REC, looper and seq already started on the bar line); plugin DubSeq.cpp does the same (rebuilt, not reinstalled). Backup of the old index.html: scratchpad index.html.bak.

8. Looks (2026-11-11, built, installed, auval PASS, not yet seen in GarageBand): the plugin window shows the web app's own page in a WebView. tools/make_plugin_ui.py builds UI/index.html
   from ~/Desktop/dub-chords/index.html (read-only): silent AudioContext stand-in (the plugin makes the sound), P becomes a Proxy that sends
   changes to the plugin, press/release/sustain/bend/mod send MIDI to it, seq PLAY toggles seqOn, groove/seq edits are sent as patterns.
   Events: ready/initDone, param {id,value} both ways, note, cc, bend, pattern. Param ids = web keys, so the web preset menu drives the plugin.
   Generic view button = fallback. Previewed in the browser pane with a mock bridge only. Not done: dead panels (MIDI, audio out, REC, looper,
   pack, meters/scope) still shown, sequencer playhead LEDs, Juno/DeepMind views (UI shows but hardware links are web-only). Re-run the script
   whenever index.html changes.

Later: HTML UI via JUCE WebView, sequencer/arp/chords synced to host, Juno/DeepMind links,
signing/notarizing for sharing.

## Environment (2026-11-11)
Xcode 26.2 installed. No CMake, no JUCE. Host: GarageBand only (AU). Logic license on
another Apple ID; no Ableton.

9. Merge with the newer web app (2026-11-11): the deployed site (dub-chords-106.vercel.app) and GitHub origin/main were ahead of the local
   ~/Desktop/dub-chords (30 commits: Demo menu with Demo 01 / Acid 02 / Roll 03 / Groove 04, 64-step sequencer with exact-chord steps (n) and holds (l),
   looper starts on step 1, SHIFT, step REC, new random, compressor changes). Local repo fast-forwarded to origin/main (6974722; my two local
   seqTick edits dropped, superseded; nothing pushed/committed), Mac app rebuilt from it, plugin UI regenerated from it (demos work through the bridge:
   params + pattern). Plugin sequencer now reads the new model: up to 64 steps, n[] fixed chords (+12*oct), l hold, default rate 1/4, gate .83,
   default pattern = the three held chords. Offline: Acid 02 steps and holds land on the grid at 128 bpm, Demo 01 chords on beats 0/8/12 at 90 bpm.
   Not checked: plugin sound vs the web's newer compressor/limiter, arp/groove changes since Oct (arp data model looked unchanged), step-REC.

10. Plugin step REC + playhead (2026-11-11): the plugin publishes the sequencer position (DubSynth::seqPosOut/seqAbsOut) to the page ("seqpos" event, 30 Hz): playhead LEDs light, REC writes played notes into the nearest step. The page's own REC 16 BARS / LOOP / MIDI-input panels are hidden (GarageBand records). Built, auval not re-run, not installed. Found in GB: track "Brass 2 (Bright)" was muted (that was the "no sound").
11. Bridge fixes (2026-11-11, seen working in GarageBand): setParam now accepts the page's own {id,value} (it only read 'norm' before, so every page control was ignored); params sitting at 0 (Key=C, etc.) are announced to the page on the first push (they were skipped, so the page never learned they existed and ignored changes to them); seqOn/chordOn "Off" no longer read as true. Verified: sequencer PLAY lights + playhead runs; Acid 02 demo sets scale/Key G/oscillators in the plugin. Still untested by ear / step REC.
