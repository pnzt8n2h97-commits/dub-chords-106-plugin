**START HERE (2026-11-12 night): DRUM VOICE.** Read DRUM_VOICE_SPEC.md (spec + the user's decisions) and the "Drums as synth patches" notes below. Next step = spec step 2:
build the parametric Roland-style drum voice in the WEB app first (index.html, backup ~/Desktop/dub-chords-index.html.bak-2026-11-12-before-drum-voice), presets for
all 33 old drums, verified offline vs the old drums with the headless-Chrome harness (tools/drum_compare.mjs (usage: node tools/drum_compare.mjs <abs index.html> "<setup JS>" ...) is node + CDP on
~/Library/Caches/ms-playwright/chromium_headless_shell-1148, OfflineAudioContext injected via Page.addScriptToEvaluateOnNewDocument, window RMS/zero-crossing per 10 ms).
State: plugin repo = 5 local commits NOT pushed (user asked to hold Windows; the Windows zip ~/Desktop/DubChords106-Plugins.zip is the OLD crash-fixed build without meter/BPM/MIDI-out/solo/drums);
web index.html edits uncommitted. Never delete presets/old drums. Push/zip Windows only when the user says.

# Dub Chords 106 plugin: where we are (2026-11-11)

**Working (seen in GarageBand):** web app look inside the AU/VST (WebView); Demo menu (Demo 01, Acid 02, Roll 03, Groove 04) loads patch + pattern;
64-step sequencer (chords, holds) locked to GarageBand's transport, playhead lights; arp; keys; knobs; Key/scale reach the plugin. auval passes.
Web app merged with GitHub main (6974722); Mac app rebuilt from it. Nothing committed or pushed.

**Gotchas**
- The sequencer only plays while GarageBand's transport plays (PLAY alone, with GB stopped, is silent). Demos' BPM is ignored: the plugin follows the host tempo.
- GarageBand must be fully quit and reopened to load a new build. The project's Brass track was muted once: check the mute button if you hear nothing.
- Bridge: page sends setParam {id,value}; plugin pushes params (all, including ones at 0) and 'seqpos' for the playhead / step REC.
- UI is generated: `python3 tools/make_plugin_ui.py` (from ~/Desktop/dub-chords/index.html), then rebuild: `cmake --build build --config Release --target DubChords_AU DubChords_VST3`.

**Not done / ideas**
1. Step REC not tested. 2. Compare plugin sound with the web app's newer compressor/boost. 3. Optional: let PLAY free-run when GB is stopped.
4. Juno / DeepMind views and hardware links are web-only. 5. Install to Plug-Ins only after asking; then `killall -9 AudioComponentRegistrar`.

Backup: ~/Desktop/dub-chords-plugin-backup-2026-11-11 (source, installed AU/VST3, web index.html).

**Looper in the plugin (2026-11-12, built + installed, auval PASS, not yet tried in GarageBand):** Source/HostLooper.h. LOOP / + LAYER (unlimited layers) record the plugin's own output
from the next host bar line for 1-8 bars (+1 s tail folded into the start) and play back by host PPQ, so they stay locked to GarageBand; silent while GB is stopped
(press play in GB first). Layers are not saved with the song. WAV (mix) / STEMS (folder) export via file dialogs. Page panel = web looper, wired by the 'loop*' events in tools/make_plugin_ui.py.
Plugin window opens screen-sized and the page always fits the panel (no auto Big view).

**Crash fix (2026-11-11):** GarageBand's AUHostingServiceXPC crashed (WebKit WebFullScreenManagerProxy::beganEnterFullScreen) when the page's "Full screen" button was pressed in the plugin window. make_plugin_ui.py now removes requestFullscreen in the plugin page (button hidden). Never use browser full screen inside the AU; resize the window.
**Test tooling:** headless Chromium is in ~/Library/Caches/ms-playwright/chromium_headless_shell-1148 (no python playwright); drive it over CDP (port 9444) with a throwaway --user-data-dir. Electron could not be launched from the sandboxed shell.

**2026-11-11 night session:** web 2f454fe pushed (both Vercel projects dub-chords + dub-chords-106 deploy from GitHub main): phone knobs pinned in the sequencer bar (no values when shrunk),
bass boost floor +12 dB, import fix (session forgotten before import reload), Import box (paste / choose file / COPY BACKUP) because iOS reloads the page when the Files picker opens
(also on the pre-session-restore deployment, so not caused by tonight's changes). Plugin c484f24 (bass +12 dB, UI regenerated) installed, auval PASS. Plugin repo: local only, user said no GitHub.
Open: user to confirm on iPhone whether picking a saved USER patch from the menu (not Import) reloads; looper + user patch 2-layer workflow should still work.
Backup: ~/Desktop/dub-chords-backup-2026-11-11-night (web, plugin source, Mac app, installed AU/VST3).

**Drums (2026-11-12, c5a8512, installed, auval PASS, not yet tried in GarageBand):** Source/DubDrums.h = C++ port of the web drumHit (33 drums, WebAudio-style automation,
biquads, band-limited squares). 'drum' param appended (Off + names; group "Drums"). The page mirrors its Drums tab into P.drum (web commit), so picking a drum or a drum demo
switches the plugin. Offline check vs the web (OfflineAudioContext): every drum within 1.4 dB per 50 ms window (kicks/toms exact). Looper: tail folded only if no note started
after the loop end (DubSynth::notesStarted), same fix as the web recorders. Gap: when a song reopens with a drum set, the page's Drums tab isn't shown (plugin still plays the drum).

**WINDOWS CRASH — OPEN (2026-11-12 evening). START HERE.**
- Friend's PC: DAW crashes to desktop instantly when loading the Windows VST3. Do NOT send a new zip until fixed.
- Private repo pnzt8n2h97-commits/dub-chords-106-plugin. Workflow "Windows VST3" builds on push + runs pluginval: plugin loads, 319 programs OK, Editor test OK,
  CRASH in "Open editor whilst processing" (the first test that processes audio, so it may be DSP or editor).
- Run 43275219880 ("Windows crash hunt", workflow_dispatch, windows-debug.yml): RelWithDebInfo build, pluginval --skip-gui-tests then with GUI, WER LocalDumps + cdb stack.
  Read it: `gh run download 43275219880 -n crash-log -D /tmp/x; less /tmp/x/log.txt` (sections NO GUI / WITH GUI / DUMP). Fix, push, check pluginval passes, then
  `gh run download <id> -n DubChords106-Windows-VST3` -> re-zip to ~/Desktop/DubChords106-Windows-VST3.zip (ditto -c -k --keepParent).
- Suspects: WebView2 editor under audio; static juce::String kDrumChoices in Params.cpp (static init); buffer sizes in processBlock.
- Running downloaded pluginval on the Mac was blocked by the auto-mode classifier (needs user permission).
- Windows build: static MSVC runtime, WebView2 static, VST3 only. Supported: Win10/11 x64 only (no ARM, no 32-bit).

**WINDOWS CRASH — FIXED (2026-11-12).** Cause: "Drums" group missing from `order[]` in createLayout (Params.cpp), so the `drum` param was never registered and refs.p[drum] was null -> null deref in refs.read (prepareToPlay/processBlock, also crashed auval on Mac). Fix fc935b5. Windows CI run 43276093967 incl. pluginval passes. New zip at ~/Desktop/DubChords106-Windows-VST3.zip (not yet tried on friend's PC). Mac AU reinstalled, auval PASS. Note: cmake --build does NOT install the AU; ditto it to ~/Library/Audio/Plug-Ins/Components.

**LED VU meter in the plugin (2026-11-12, 5e44e54, AU installed + auval PASS, Windows CI run 43278174795 pass, zip updated):** page analysers are a silent stand-in, so the processor tracks output peaks (takePeak), PluginEditor sends a 'level' event at 30 Hz, make_plugin_ui.py makes drawMeter read window.__lvl. Not yet seen in GarageBand / on the friend's PC.

**Drums as synth patches (2026-11-12, first batch, NOT pushed, AU installed + auval PASS, plugin side not audio-verified):** web index.html (backup ~/Desktop/dub-chords-index.html.bak-before-drum-patches, uncommitted in the web repo) has DRUM_PATCH (15 "(synth)" drums: kicks, toms, congas, bongos, clave) = dTone(): a sine DCO, glide down (porta) from fStart to fEnd, amp decay, held `hold` s; per-drum sweep/hold live in the table, no new knobs. makeVoice hook uses drumPatch. Offline check vs old drums in headless Chrome (scratchpad h/h.mjs): level within ~1 dB (lvl x2.8), pitch/decay track. Plugin: DubDrums.h kPatchNames/patch(), DubSynth::drumHit plays them via a normal voice + sched release; DubVoice::start fromMidi is now double. Old drums kept for comparison. Not yet converted: snares, claps, rimshots, hats, cymbals, cowbell, maracas, tambourine.

**Drums as synth patches, batch 2 (2026-11-12, local only, AU installed + auval PASS, plugin audio not verified):** + 808 Maracas, 808/909 Closed+Open Hat, Tambourine (noise through the HPF, dHiss) and 808 / 909 / 909 Snappy snares (two oscillators + noise, one envelope, dSnare). HPF slider range widened 20-1500 -> 20-12000 Hz (web + plugin) so hats can be high-passed. Levels set from headless-Chrome measurements (within ~1 dB of the old drums). Still old-only: claps, rimshots, cowbell, cymbals/crash/ride (need retrigger / 6 metal oscillators / 2 non-octave oscillators). Web index.html still uncommitted; plugin not pushed.

**Synth claps (2026-11-12, local only, AU installed + auval PASS, plugin audio not verified):** 808/909 Clap + Short + Long as synth patches. A clap = 4 short noise notes (0/11/22 ms bursts + tail), web `bursts` in DRUM_PATCH / makeVoice (drumBurst), plugin Patch.nb/b[] in DubDrums.h + DubSynth::drumHit (start delay per burst). Web levels within ~1 dB of the old claps (headless Chrome). Next: decay variants (short/long) of the other drums, cymbals/crash/ride.

**SESSION SUMMARY 2026-11-12 (for the next window):**
Done today: Windows crash fixed (Drums group missing in createLayout order, Params.cpp; fix pushed, CI + pluginval pass); Mac AU reinstalled each step, auval PASS (note: cmake --build does NOT install the AU, ditto it to ~/Library/Audio/Plug-Ins/Components);
LED VU meter in the plugin (processor peaks -> 'level' event); BPM box free until the DAW plays, then locked to DAW tempo (manualBpm / hostLock, 'manualBpm' event);
AU sends on-screen-key notes out as MIDI (Mac only, NEEDS_MIDI_OUTPUT; GarageBand may ignore it - untested, Musical Typing / MIDI keyboard records fine);
looper layer SOLO works in the plugin; synth-patch drums: kicks/toms/congas/bongos/clave, maracas/hats/tambourine, 3 snares, 6 claps (web index.html + plugin); HPF range 20-12000.
Pushed to GitHub (Windows CI): up to 006c296 only. Local only since: drum patches, claps, spec, notes. A combined Mac+Windows zip exists at ~/Desktop/DubChords106-Plugins.zip but it predates meter/BPM/MIDI-out/solo/drums and the old DubChords106-Windows-VST3.zip is also still there.
Untested by ear/in GarageBand: meter, BPM follow, MIDI-out, solo, all synth drums in the AU. The web synth drums were listened to by the user ("sound OK"/"pretty good").
Open question from the user: "amp envelope doesn't work on the web" - could not reproduce in headless Chromium through real slider events (attack/decay/sustain/release all change the audio; same on the pre-edit backup). Suspects: VCA mode = Gate, Juno view, stale tab, or the old (non-synth) drums which ignore knobs. Ask the user for details if it comes up again.
Next: DRUM_VOICE_SPEC.md step 2 (web voice + presets for the 33 old drums). Also pending: decay variants (short/long) of other drums, cymbals/crash/ride.
