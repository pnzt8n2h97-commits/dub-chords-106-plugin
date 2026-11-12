# Dub Chords 106 (AU / VST3 plugin)

JUCE 8 plugin version of the Dub Chords 106 web synth. The look is the web app's page (WebView), generated from the web repo's `index.html`.

- Needs **JUCE 8.0.12**, not included here: clone it into `./JUCE` (https://github.com/juce-framework/JUCE, tag 8.0.12).
- Build: `cmake -B build && cmake --build build --config Release --target DubChords_AU DubChords_VST3`
- Regenerate the page after the web app changes: `python3 tools/make_plugin_ui.py` (reads `~/Desktop/dub-chords/index.html`)
- Validate: `auval -v aumu Dc06 Dubc`
- Status and gotchas: `NOTES-where-we-are.md`, `PLUGIN_PLAN.md`
