// Windows host test: loads the built VST3 like a DAW, plays notes, checks the sound, saves/restores state, then opens the editor window
// for a few seconds so the workflow can take a screenshot. Usage: WinTest <path to .vst3> [seconds to keep the window open]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <cstdio>
using namespace juce;

static float peakOf (const AudioBuffer<float>& b, int from, int n) { float p = 0; for (int c = 0; c < b.getNumChannels(); ++c) p = jmax (p, b.getMagnitude (c, from, n)); return p; }

int main (int argc, char** argv)
{
    // DPI test: "WinTest <vst3> <secs> aware" makes this process per-monitor-v2 DPI aware BEFORE JUCE starts (like a modern DAW);
    // without it the process is DPI-unaware (like an old host), which Windows bitmap-stretches at 125% / 150%.
    if (argc > 3 && String (argv[3]) == "aware")
    {
        DynamicLibrary u32 ("user32.dll");
        using SetCtx = int (__stdcall*) (void*);
        if (auto f = (SetCtx) u32.getFunction ("SetProcessDpiAwarenessContext")) printf ("DPI awareness set to per-monitor v2: %d\n", f ((void*) (intptr_t) -4));
    }
    else printf ("DPI awareness: default (unaware)\n");
    ScopedJuceInitialiser_GUI init;
    if (argc < 2) { printf ("usage: WinTest <vst3> [seconds]\n"); return 2; }
    const int keepOpen = argc > 2 ? atoi (argv[2]) : 10;
    int fails = 0;
    auto check = [&] (const char* what, bool ok, const String& detail = {}) { printf ("  %-46s %s %s\n", what, ok ? "PASS" : "FAIL", detail.toRawUTF8()); if (! ok) ++fails; };

    AudioPluginFormatManager fm; fm.addFormat (new VST3PluginFormat());
    OwnedArray<PluginDescription> found;
    VST3PluginFormat vst3; vst3.findAllTypesForFile (found, argv[1]);
    check ("plugin found in the .vst3", found.size() > 0, String (found.size()) + " type(s)");
    if (found.isEmpty()) return 1;
    String err;
    auto p = fm.createPluginInstance (*found[0], 48000.0, 512, err);
    check ("plugin created", p != nullptr, err);
    if (! p) return 1;
    printf ("  name: %s, params: %d, programs: %d\n", p->getName().toRawUTF8(), p->getParameters().size(), p->getNumPrograms());
    check ("has parameters and presets", p->getParameters().size() > 50 && p->getNumPrograms() > 300);

    p->setPlayConfigDetails (0, 2, 48000.0, 512); p->prepareToPlay (48000.0, 512);
    AudioBuffer<float> buf (2, 512); MidiBuffer midi;
    auto render = [&] (double sec, bool note)
    {
        float pk = 0; double sumSq = 0; long n = 0; bool bad = false;
        for (int blk = 0; blk < (int) (sec * 48000 / 512); ++blk)
        {
            buf.clear(); midi.clear();
            if (blk == 0 && note) midi.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 0);
            if (note && blk == (int) (sec * 48000 / 512) - 1) midi.addEvent (MidiMessage::noteOff (1, 60), 511);      // let go like a DAW: a still-held key is not played again, so later presets would only hear the old note fade
            p->processBlock (buf, midi);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { const float v = buf.getSample (c, i); if (! std::isfinite (v)) bad = true; sumSq += v * v; ++n; }
            pk = jmax (pk, peakOf (buf, 0, 512));
        }
        return std::make_tuple (pk, std::sqrt (sumSq / (double) jmax (1L, n)), bad);
    };
    { auto [pk, rms, bad] = render (0.5, false); check ("silent with no note", pk < 1e-4f, String (pk, 6)); }
    { auto [pk, rms, bad] = render (1.5, true);  check ("a note makes sound", pk > 0.01f && rms > 0.002 && ! bad, "peak " + String (pk, 3) + " rms " + String (rms, 4)); }
    for (int prog : { 0, 5, 40, 120, 250, 350 })      // several presets all play, nothing blows up
    {
        if (prog >= p->getNumPrograms()) continue;
        p->setCurrentProgram (prog); render (0.2, false);
        auto [pk, rms, bad] = render (0.8, true);
        check (("preset " + String (prog) + " plays: " + p->getProgramName (prog).substring (0, 26)).toRawUTF8(), pk > 0.005f && pk < 4.0f && ! bad, "peak " + String (pk, 3));
    }
    MemoryBlock st; p->getStateInformation (st);
    p->setCurrentProgram (3); p->setStateInformation (st.getData(), (int) st.getSize());
    MemoryBlock st2; p->getStateInformation (st2);
    check ("state saves and restores", st.getSize() > 100 && st.getSize() == st2.getSize(), String ((int) st.getSize()) + " bytes");

    if (fails) { printf ("\n%d FAILED\n", fails); return 1; }
    printf ("\nsound checks PASS, opening the editor for %d s\n", keepOpen);
    if (keepOpen > 0 && p->hasEditor())
    {
        std::unique_ptr<AudioProcessorEditor> ed (p->createEditorIfNeeded());
        for (auto& d : Desktop::getInstance().getDisplays().displays)      // what JUCE thinks of the screen (DPI test reads these lines)
            printf ("DISPLAY scale=%.2f dpi=%.0f total=%dx%d user=%dx%d primary=%d\n", d.scale, d.dpi, d.totalArea.getWidth(), d.totalArea.getHeight(), d.userArea.getWidth(), d.userArea.getHeight(), (int) d.isMain);
        printf ("EDITOR size=%dx%d\n", ed->getWidth(), ed->getHeight());
        DocumentWindow w ("Dub Chords 106 (WinTest)", Colours::black, DocumentWindow::allButtons);
        w.setUsingNativeTitleBar (true); w.setContentNonOwned (ed.get(), true); w.setVisible (true); w.centreWithSize (ed->getWidth(), ed->getHeight() + 30);
        printf ("WINDOW bounds=%dx%d at %d,%d\n", w.getWidth(), w.getHeight(), w.getX(), w.getY());
        const auto end = Time::getMillisecondCounter() + (uint32) keepOpen * 1000;
        while (Time::getMillisecondCounter() < end) MessageManager::getInstance()->runDispatchLoopUntil (50);
        w.clearContentComponent();
    }
    p->releaseResources();
    return 0;
}
