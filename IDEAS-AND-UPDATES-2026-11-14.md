# Dub Chords: ideas and updates, 2026-11-14 (nothing pushed, nothing deployed, nothing committed)

## DONE in the web app (~/Desktop/dub-chords/index.html, UNCOMMITTED, NOT deployed, NOT in the plugin)
Backup of the file before: web/index.html.BEFORE-loop-persist. Current: web/index.html.
- Cause found: the Phone view / Full view (Simple view) button does location.href=location.pathname = full page reload. That wiped the looper (audio only in memory) and brought back "CLICK / TAP TO START".
- Looper now saves to IndexedDB (dubChords106.loopDB: raw samples, levels, mute, solo, bars, bpm) after recording / UNDO / CLEAR / mixer change, and restores on load ("Your loop is back, press PLAY"). Code: lpPersist, lpRestore, lpWantPlay near lpClear.
- View-switch: sessionStorage 'dubChords106.viewSwitch' ('loop' if the loop was playing). New page tries ensureAudio; if the browser refuses (iPhone) the gate says "TAP TO CONTINUE" and that tap also replays the loop. Verified headless (real mouse tap). NOT tested on a real phone/Chrome autoplay.
- Test scripts: tools/looptest3.mjs (node, CDP, throwaway profile).
- To ship: pull first (lesson: stale uploads overwrite GitHub builds), commit, deploy to BOTH Vercel projects (HANDOFF.md recipe), rebuild Mac app, regenerate plugin page (tools/make_plugin_ui.py) + rebuild/install AU. Plugin looper is separate C++ (HostLooper.h), layers not saved.

## IDEAS (decisions so far)
Sequencer facts (from code): one lane; a step holds up to 8 notes (chord) = polyphonic; in kit mode each note = a pad, so a step can fire several pads. Step REC already records played notes (seqRecNote, chords on the same step). Accent (s=2) belongs to the whole STEP, not one pad (same as the 909's shared accent). Single drum = only root note plays; kits play every chord note. Drums tab swaps what the lane triggers, so chords and drums can't play together in one instance.
- Mock 1 (drum grid in Kit view) and Mock 2 (synth lane + drum lane): mocks/drum-lane-mocks.html (artifact https://claude.ai/artifact/6wVbLrucnyFUKWejtNcKqz). USER still deciding; liked Mock 2's look. Then user said a musician mixes in the DAW: two plugin instances (chords + drums), so a second lane is NOT needed. Grid must both BUILD (tap cells) and show what REC recorded.
- DRUMS TAB = drum-machine panel: mocks/drums-tab-909-mock.html (artifact https://claude.ai/artifact/Hme9mkdfEbNo2zxUTxWqrP, version 3, built from the user's photo of a real 909). User choice: keep my 12 drum buttons under the knobs, the 16 keys only for steps. No Roland name/logo. Cream body, grey column headers with orange names, grey knobs with orange pointers, red LCD, beige step keys with LED windows, 4 timing bars above, pads + whole-pattern strip below.
- Engine fit: pad has Level/Tune/Decay/Tone/Pan + Mute/Solo/Choke; Drum view macros Tune/Decay/Tone/Snap/Drive/Level. Gaps vs a 909 face: Attack (kick), hat CH/OH decay (two pads, relabel), cymbal Crash/Ride tune (we have one cymbal pad), Total Accent knob (new), cowbell/maracas (no 909 column), tempo/volume knobs.
- Fix the mock: accent must show for the whole step across all drums (one shared accent row + Total Accent knob), like the real 909.
- 808 kit: has all 12 pads (cowbell, maracas, rim=clave); 808 face = colored step groups (red/orange/yellow/white), knobs Level/Tone/Decay etc. Plan: the tab picks its face from the kit (909 Kit = 909 look, 808 Kit = 808 look, other kits = selected pad's knobs). Still to mock: 808 face.
- Not built: none of the drum-tab panel is in the real app. No engine change needed except Total Accent.

## SOUND CHECK (808/909 kits vs published descriptions), tools/render.mjs + tools/an.py
Rendered dry (nodes.dSend/rSend gain 0). 808 kick 49-52 Hz tiny sweep (real samples ~40 Hz, ~1 semitone sweep: ours may be ~10 Hz high). 909 kick 85->52 Hz in 100 ms (no published numbers found). 808 cowbell partials 539 + 799 Hz (matches). 909 hats/crash/ride are samples (real 909 uses 6-bit samples). No real recordings compared: free packs are "royalty free", not CC0, nothing downloaded. Sources: arxiv.org/pdf/2502.07524, dafx14 Werner paper, SoundOnSound snare synthesis, attackmagazine.com/?p=133892.

## iPAD
Web app already works on iPad (Add to Home Screen) but Safari has no Web MIDI. Options: 1 stay PWA; 2 native wrapper + CoreMIDI bridge (Apple Developer $99/yr); 3 JUCE AUv3 for GarageBand iPad (best fit, biggest job, CMake has no iOS target). Xcode 26.2 + iphoneos SDK 26.2 installed. Recommendation: try PWA on iPad first; asked user if I should size option 3.

## STILL OPEN (unchanged)
Knobs move randomly in GarageBand (ask: which knobs, transport state, automation, earlier build?). Review items: detached threads, shared_ptr free on audio thread, kit notesStarted double count. Macros not saved; kit pad edits may not restore. Windows VST3 crash (on hold). Plugin key-lighting changes uncommitted; not heard in GarageBand. Plugin repo local-only; HOLD all pushes.
