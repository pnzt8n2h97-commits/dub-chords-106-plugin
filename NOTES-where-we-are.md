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
