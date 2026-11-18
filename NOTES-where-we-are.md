**TO DO (owner 17 Nov 2026 late): "look into AKAI MPC OPEN SOURCE AND MAKE ONE FOR THAT TOO" = an Akai MPC plugin from this C++ engine (MPC Plugin SDK, MIT, github inmusic-software/mpc-plugin-builder-sdk; plugins are Linux .so with the VST 2.4 interface + plugin.json + JSON skin; arm64 for Live III / XL, arm32 for Live / One / X / Key / Force). Not started; plan and first steps in the web repo IDEAS.md 'Hardware platforms'. ALSO TO DO: Windows DPI findings from the manual 'Windows DPI test' workflow (run 44208226842): web page is blurry at 150% scaling and the window is taller than the screen on small scaled displays (min 960x620); not fixed yet.**
**PROGRESS 2026-11-17 night: plugin rebuilt from web main f8f53f3 (UI identical to e383f17), commit be66988 pushed. Default window 1600x900 (Source/PluginEditor.h ~109-114, shrinks to fit small screens, resizable 960x620..3200x2200); tools/make_plugin_ui.py BIG_PREF pattern fixed. Universal AU+VST3 built + INSTALLED (old AU backup ~/Desktop/dub-chords-plugin-AU-backup-2026-11-17-before-layout.component), auval PASS arm64, HostTest + LooperTest OK (arm64), LooperTest OK x86_64; AU NOT visible under Rosetta (auval/HostTest 'didn't find the component', unproven cause). Windows CI 44198571039: pluginval SUCCESS, WinTest PASS, layout seen in screenshot. Linux CI 44198570983 builds. Beta page: Mac AU, Mac VST3, Windows VST3, Linux x86_64 + arm64 refreshed (Mac app + Android ALSO rebuilt later that night from web 56f2b00, android-app branch 34d0f23; APKs not installed on any device). NOT tested: any real DAW, sound by ear, real 1600x900 plugin window, Juno/DeepMind views in plugin, Intel Mac, Mac VST3 load, Linux runtime. Details: web HANDOFF.md 17 Nov night section.**
**PROGRESS 2026-11-16 evening (open items): DONE + built + AU/VST3 installed + auval PASS + HostTest PASS: (1) count-in + click in C++ (Source/ClickGen.h; looper now arms at the bar line >= 4.1 beats away, 4 clicks before it, metronome while recording, CLICK button + sequencer REC send 'click'/'metroSeq'; clicks are mixed after the looper so never recorded); ClickGen unit-tested in LooperTest. (2) looper stretch: LooperTest all PASS (tempo 120/100/140, 2nd layer at other tempo, stress). (3) queued slot switch at pattern end: page slotPick sends 'slotQueue', DubSynth::slotQueue applied at the wrap before SONG order - logic only, NOT tested end to end. (4) window sizes: page checked in Chrome at 960x620 / 1280x800 / 1600x1000 (fits), real plugin window NOT checked. Mac app rebuilt from web 6873633 (backup ~/Desktop/dub-chords-mac-app-backup-2026-11-16). Count-in for the sequencer REC (page-only) still has no plugin count-in. Still TO DO: GarageBand test of everything, Windows run.**
**PROGRESS 2026-11-16 (catch-up round 2): web main 6873633 (pulled) -> plugin. DONE + built + AU installed (old AU: ~/Desktop/dub-chords-plugin-AU-backup-2026-11-16-gate.component) + auval PASS + HostTest PASS (3b/3c/3d/4b new). NOT heard in GarageBand. Commits aaf91ee (gated reverb rGate = DubGate port with 30 ms crossfade; clap bursts 6 ms (web 5861467); UI regenerated; 357 presets via tools/export_patches.mjs + gen_presets.py) and f01fabf (sequencer: step chance p + ratchets r (queue in render()), Human, smooth/open voicing, slots A-D + SONG: C++ follows the chain at bar lines and emits 'songslot' so the page follows; flPos Before/After delay). f01fabf ALSO swept in the unfinished looper-stretch WIP (LoopStretch.h, HostLooper.h, test/loopertest): builds, not verified. Plugin pushed to GitHub 16 Nov (was 31 commits behind).
Page-only items that arrive with the regenerated UI: BUILD panel (Euclid + circle-of-fifths progression, writes steps), folding bars, WIDE, big-screen sizes, reverb/echo style menus (they only set existing params), new demos/kits. TO DO: count-in + click (page audio is a silent stand-in: needs C++), looper stretch finish + test, rGate/Human/voicing not A/B-measured against the web (gate vs web by test only), flPos switch is instant (web ramps 30 ms), Human can only delay (0-30 ms), queued slot switch while playing is immediate (web waits for bar end), test the regenerated page sizes in the real plugin window, ratchets ignore swing, GarageBand test of everything. Pad pan law question still open.**
**PROGRESS 2026-11-14 late night: catch-up items 1-6 + Tape delay DONE, built (Release), INSTALLED + auval PASS (old AU: ~/Desktop/dub-chords-plugin-AU-backup-2026-11-14-before-catchup.component), NOT heard. Offline AU host test PASS (build/HostTest_artefacts/Release/HostTest: presets, Shimmer/Lush, Tape bounded, 256-step seq onsets 0/24/32 s). Commits: 3efd3e2 (256 steps + UI regen incl. chord labels), 45a80bb (o1s/o2s/o3s + House Organ Sine), 3a35a25 (poly-mod, spectra match web), a10a1fa (reverb IR), 0c3b53a (Shimmer/Lush, identical to web worklets in node), next commit (Tape delay mode = 4th dMode choice + Tape Skank preset). Looper time-stretch NOT ported (plugin looper follows host PPQ; decide if needed). Next: user GarageBand test.**
**START HERE (2026-11-14 night): PLUGIN CATCH-UP. Plugin = d40a946 (AU installed 11-13 22:35, auval PASS). Web is ahead; port these (details + test results in ~/Desktop/dub-chords/HANDOFF.md, dated 2026-11-14 sections):**
1. Sequencer 64 -> 256 steps (SEQ_STEPS, Steps menu, numbered bar buttons) - web 8adcef3. Check plugin step playhead/host sync past bar 4.
2. Hidden per-osc semitone params o1s/o2s/o3s (-24..24) + KEYS "House Organ Sine" - 79afe78. Needs DSP params + state.
3. Chord labels (useFlats/pcName/CHORD_SHAPES) - 4b144f3. Page-only, comes with the UI regeneration.
4. Poly-mod: pmDest/pmEnv/pmOsc (filter-env shape -> DCO 1 pitch a^2*4800c / VCF a*2400c; DCO 2 linear FM a^2*4*f1 / VCF a*3600c; DCO 2 runs at level 0 for modulation) + 10 "Poly-Mod ·" presets - 14df8db. C++ voice work + automatable params.
5. Reverb IR rebuilt (makeIR: early reflections, build-up, exp decay, energy-matched to old) - dc65111. C++ IR generator.
6. Reverb Shimmer (octave-up 2-head pitch shifter in the reverb feedback, SHIM_FB .5*sqrt) + Lush (3 drifting taps per side + 7 kHz shelf) - 4053b28. C++ effects.
7. Older web items also missing: Tape delay mode, Tape Skank, looper time stretch (check what applies to a plugin).
Then: regenerate UI (make_plugin_ui.py), build, install AU (back up old .component first), auval, user tests in GarageBand. (Knob-jumping in GarageBand: user says it was a glitch, closed 11-14.) GarageBand test of drums/macros/rides never done. Repo is local-only: commit, do not push.

**2026-11-13 (ride rebuild): web voice rides rebuilt from measured sample partials (each partial = 2 detuned sines, up to 24 tones). DrumVoice.h limits raised: Tone tone[32], Chain array 44 (backup ~/Desktop/DrumVoice.h.bak-2026-11-13-before-ride-rebuild). DrumVoiceTest: plugin within ~1-3 dB of web. AU rebuilt + installed, auval PASS. Uncommitted, not heard.**
**2026-11-13 (demo fix): web fix "loading a non-drum demo left a (synth) drum on" (web commit after b13aed1, deployed) copied into the AU: UI regenerated, AU rebuilt + installed, auval run. Old AU: ~/Desktop/dub-chords-plugin-AU-backup-2026-11-13-demofix.component. Still uncommitted, not heard in GarageBand.**
**2026-11-14 (late): "(synth)" drums now take the 6 Drum view macros (web makeVoice drumMacOn wrapper; plugin DubSynth::drumHit patch branch copies Settings per hit: Tune semitones, Decay x aD/aR/fD + hold, Tone x fc/hpf, Snap x nzL, Level x amp; Drive unused) and a per-drum SWEEP knob (web sdSweep, localStorage dubChords106.synthDrumSweep, synced; plugin DubSynth::synthSweep via 'synthSweep' event, saved in state). Web committed (ba6059c, ba8f857); AU rebuilt + installed + auval PASS (old AU: ~/Desktop/dub-chords-plugin-AU-backup-2026-11-14b.component). NOT heard in GarageBand; plugin changes uncommitted.**
**2026-11-13 late (resolution test + rides): see session note in ~/.claude/projects/-Users-capturem2-Desktop-dub-chords/memory/session-2026-11-13-resolutions-rides.md. Web index.html UNCOMMITTED: Big-view tempo-box wrap fix + 8 synth rides + Rides Kit. AU source: min window 960x620 (PluginEditor.h), UI regenerated + AU rebuilt (Release OK) but NOT installed, auval not run. Nothing pushed/deployed. Backup of web page before rides: ~/Desktop/dub-chords-index.html.bak-2026-11-13-before-rides.**
**2026-11-14: READ IDEAS-AND-UPDATES-2026-11-14.md (this folder). Web index.html has UNCOMMITTED looper save/restore + one-tap view-switch resume (cause: Phone/Full view button reloads the page). Drums-tab design mocks (UI/drums-tab-909-mock.html, UI/drum-lane-mocks.html), 808/909 sound check, iPad options. Nothing pushed/deployed/committed; backup ~/Desktop/dub-chords-backup-2026-11-14.**
**2026-11-13 night: web repo reconciled (my drum commits rebased onto GitHub main, which has the phone session's key lighting + Share/Clip; pushed; both Vercel projects deployed; backup branch backup-before-rebase). AU rebuilt from the merged page (Share/Clip hidden in the plugin) + installed, auval PASS; desktop app rebuilt (desktop/dist/mac-arm64). Deploy lesson: CLI uploads from a stale local folder overwrite GitHub builds - pull before deploying. Plugin repo stays local-only.**
**2026-11-13 late: sequencer now lights the piano keys in the AU (DubSynth seqLeft/seqLit -> 'seqnotes' event -> .key.seqlit, hook in make_plugin_ui.py). Built (AU Release OK), NOT installed / committed / heard. Web app (~/Desktop/dub-chords) has no such lighting yet.**
**OPEN 2026-11-13 late: (1) knobs move randomly in GarageBand (cause unknown; ask: which knobs, transport state, automation, did earlier build do it; suspect page<->plugin echo, esp. 6 drum macros). (2) User says the web app lights piano keys from the step sequencer; no such code found in index.html (keys only light via press/arp/edit/hello) - ask for screenshot/demo; then build it in web + AU (plugin must send sequencer note on/off to page). (3) Playhead fix 2b5c5ae (page follows bars >16 steps) installed, not heard yet.**
**UPDATE 2026-11-13 evening: pan = constant-power (Logic-like), classic kits fixed + first, demo 4/4 Master House, saved drum restore, web deployed to both Vercel projects. Not yet heard in GarageBand. Open review items: detached threads, shared_ptr free on audio thread, kit notesStarted double count.**
**UPDATE 2026-11-13: review fixes (69e70ca: resampler padding, sample dur, no-prog fallback, drum restore in the page) installed as AU, auval PASS. Backup: ~/Desktop/dub-chords-plugin-backup-2026-11-13. Not pushed (repo is local-only by user choice). Next: GarageBand test. Web index.html still not deployed (pan question open).**
**START HERE (2026-11-12 night): DRUM PORT (step 4) DONE in the AU, installed, auval PASS. NOT yet tried in GarageBand by the user. VST3/Windows not built (user: AU only for now).**
- Source/DrumVoice.h = port of web voiceHit/kitHit. Page sends the drum in use as data ('drumProg' event = web drumProg(): one voice or 12 pads with trims), saved in state ('drumProg').
  'drum' param got a last choice "Voice / Kit" (drums::kVoiceKit). 6 new automatable params dmTune dmDecay dmTone dmSnap dmDrive dmLevel (group Drums) <-> page drumMacro (make_plugin_ui.py hooks).
- Pan: web now uses a BALANCE pan (centre = unchanged) so the plugin can do it as mid + side; plugin adds side after the chorus (PluginProcessor renderFx). Kits play every chord note (drumKitAll).
- Samples: Resources/drum-samples/*.mp3 embedded (DubSamples), decoded by JUCE MP3 (JUCE_USE_MP3AUDIOFORMAT), trimmed by the Lavc tag delay + 529 decoder delay (= Chrome's decode exactly),
  resampled to the host rate with WindowedSinc in the background. The plugin page does not need drum-samples.js.
- Verified with test/dvtest (DrumVoiceTest target, compares to web renders, scratch scripts web.mjs): synth voices within ~1 dB (claps/cymbals up to 2-3 dB in single noisy 10 ms windows), samples within 0.3 dB, kit pads incl. pan/tune/decay match.
- Web index.html: drumProg(), balance pan, P.drum='Voice / Kit' for voice drums/kits - committed locally, NOT deployed yet.
- OPEN (user, 11-12): pad PAN law (old browser panner: -3 dB jump off centre; new balance: centre unchanged, far side fades). User said "come back to this"; web deploy of it on hold.
- Gaps: when a song reopens, the page's Drums tab/kit view doesn't show the saved drum (the plugin still plays it). Backup of the previous AU: ~/Desktop/dub-chords-plugin-backup-2026-11-12-before-drum-port.

**START HERE (2026-11-12, after Drum view + Kit view): BOTH VIEWS BUILT in the web app (uncommitted, not pushed). User has not tried them yet.**
- Samples moved out: ~/Desktop/dub-chords/drum-samples.js (window.DRUM_SAMPLES, ~1 MB), fetched by a <script> tag on first sample drum/kit (dvLoadSamples). index.html back to ~0.5 MB.
  sw.js caches it (cache v2); desktop/package.json "sync" copies it too. PLUGIN: make_plugin_ui.py must inline drum-samples.js (page skips the fetch if window.DRUM_SAMPLES exists) - do in step 4.
- Drums tab shows DRUM VIEW + KIT VIEW buttons (body.drumtab); views live in #drumRow (hide rowA/rowB/junoRow). Code: "DRUM VIEW + KIT VIEW" block after the drum optgroups.
- Edits never touch presets: dvEdits (Drum view on a drum), kitEdits (pads per kit; RESET KIT), userKits (SAVE AS NEW KIT, "My kits" group, DELETE KIT). localStorage keys
  dubChords106.drumEdits / .kitEdits / .userKits, included in backup sync (syncKeys). Kits play through kitHit (pad drum/voice copy, lvl/tune/decay/tone/pan/vel sens/mute/solo/choke).
- Kits use the ORIGINAL presets (not Drum-view edits of a standalone drum); a pad's own sound is changed only via EDIT SOUND (Drum view in pad mode, BACK TO KIT).
- Verified headless: all 33 voice drums still 0.00 dB vs old, kits via pads identical, no JS errors, desktop + phone screenshots OK, save-as/edit-sound/localStorage work.
- Not done: playing a key flashes the pad LED but does not select the pad; macros (drumMacro) are global and not saved. Next: user listens/tries; then plugin step 4.

**START HERE (2026-11-12 evening, end of a long session): BUILD DRUM VIEW + KIT VIEW in the web app.**
Read DRUM_VOICE_SPEC.md to the end (all decisions + what is built). Design mocks (approved): UI/drum-view-mock.html and UI/kit-view-mock.html - copy their look into index.html.
Decisions: TWO separate buttons DRUM VIEW and KIT VIEW in the Drums tab (like JUNO VIEW / DEEPMIND VIEW). Pads KEEP Pan + Velocity sensitivity (new: the voice needs a per-hit pan + vel-sens).
Pad edits = per-kit copy (originals untouched), SAVE AS NEW KIT; EDIT SOUND on a pad -> Drum view for that slot. Macros (6) whole kit / whole drum; only they are DAW-automatable later.
Built today (web index.html, UNCOMMITTED, backup ~/Desktop/dub-chords-index.html.bak-2026-11-12-before-drum-voice): voiceHit + 33 "(voice)" presets (identical to old drums, tools/drum_voice_compare.mjs),
20 CC0 samples (10 cymbals, 10 hats, base64, ~1.1 MB; index.html 1.55 MB), hat choke, 15 kits, demo "Full drums · house 4/4" (no ride: user disliked it).
Open questions to ask first: move samples to a separate lazily-loaded file (app back to ~0.5 MB)? (proposed, not answered). Ride Zildjian 20 sample needs taming (user will check sounds).
Plugin: none of the drum voice/samples/kits yet (step 4). Nothing pushed; hold Windows zips/pushes until the user says.

**START HERE (2026-11-12 late): DRUM VOICE step 2 DONE on the web (see end of DRUM_VOICE_SPEC.md); next = step 3, Drum view.** Not listened to by the user yet; web index.html uncommitted.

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

## 2026-11-16 late: friend package
Plugin UI regenerated from web main 3621b79 (`DC_SRC=<path to main index.html> python3 tools/make_plugin_ui.py`; the web working copy is on android-app with TV-lite changes, do not use it). Universal AU+VST3 rebuilt (build-uni), Windows VST3 from CI run 44001112437. Packaged in ~/Desktop/DubChords-For-Friend. Not notarized/signed. No Windows standalone.

## 17 Nov 2026 evening (session paused, tokens)
Plugin rebuild NOT started. Checked: this copy is 0 ahead / 3 behind origin (706634e). Web fixes for the new UI are on web branch claude/macbook-layout-fixes-17nov (not main). Do the plugin steps AFTER the owner approves + merges that branch: git pull, DC_SRC=<web index.html> python3 tools/make_plugin_ui.py, window 1600x900 resizable, AU + VST3 + auval, show owner, then push.
