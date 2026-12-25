#pragma once
// Editor: the web UI in a WebView (UI/index.html, embedded) with the generic parameter list as a fallback, plus Import / Export of
// the web app's patch file. The page talks to the plugin through events: 'ready' (page -> plugin, asks for all values),
// 'setParam' {id, norm} (page -> plugin), 'param' {id, norm, text} (plugin -> page, sent for every parameter that changed).
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <DubUIData.h>
#include "TipJar.h"
#include "UpdateCheck.h"
#include "CloudSync.h"
#if JUCE_IOS
 #include "Haptics.h"
#endif
#include <juce_audio_utils/juce_audio_utils.h>
#if JUCE_MAC
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

juce::String& dubPending(); void dubAppStart();      // PluginProcessor.cpp: a double-clicked .dub

class DubChordsEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::KeyListener
{
public:
    explicit DubChordsEditor (DubChordsProcessor& p) : juce::AudioProcessorEditor (p), proc (p), generic (p)
    {
        using Opt = juce::WebBrowserComponent::Options;
        web = std::make_unique<juce::WebBrowserComponent> (Opt{}
           #if JUCE_WINDOWS     // Edge WebView2; its cache goes to the user's temp folder (the DAW's own folder may not be writable)
            .withBackend (Opt::Backend::webview2)
            .withWinWebView2Options (Opt::WinWebView2{}.withUserDataFolder (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("DubChords106WebView")))
           #endif
            .withNativeIntegrationEnabled()
            .withKeepPageLoadedWhenBrowserIsHidden()
            .withResourceProvider ([] (const juce::String& url) { return resource (url); })
            .withEventListener ("ready", [this] (juce::var)
            {
                sent.clear(); pushChanged(); pushInScale();
                if (proc.patchGroove.isNotEmpty() || proc.patchSeq.isNotEmpty()) pushPattern();
                seenVer = proc.patternVersion();
                if (proc.presetName.isNotEmpty()) { auto* o = new juce::DynamicObject(); o->setProperty ("name", proc.presetName); web->emitEventIfBrowserIsVisible ("presetName", juce::var (o)); }
                if (proc.drumName.isNotEmpty()) { auto* o = new juce::DynamicObject(); o->setProperty ("name", proc.drumName); web->emitEventIfBrowserIsVisible ("drumName", juce::var (o)); }
                { auto* o = new juce::DynamicObject(); o->setProperty ("opening", proc.isOpeningSound()); o->setProperty ("app", proc.appMidi != nullptr);
                 #if JUCE_IOS
                  o->setProperty ("cloud", proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone ? "pick" : "");      // the folder permission belongs to the app, not to the AUv3
                 #elif DUB_CLOUD
                  o->setProperty ("cloud", "folder");
                 #endif
                  o->setProperty ("midiWait", proc.appMidi != nullptr && ! proc.appMidi->isOpen()); midiVer = -1; web->emitEventIfBrowserIsVisible ("initDone", juce::var (o)); }
                web->emitEventIfBrowserIsVisible ("nativeShare", juce::var (new juce::DynamicObject()));      // the page shows SHARE + PASTE LINK
                { auto* o = new juce::DynamicObject(); o->setProperty ("json", proc.songJson); web->emitEventIfBrowserIsVisible ("song", juce::var (o)); }
                { auto* o = new juce::DynamicObject(); o->setProperty ("json", proc.mstJson); o->setProperty ("app", proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone); web->emitEventIfBrowserIsVisible ("master", juce::var (o)); }
                { auto* o = new juce::DynamicObject(); o->setProperty ("on", proc.songMine.isNotEmpty()); web->emitEventIfBrowserIsVisible ("songsMine", juce::var (o)); }
                pushLoop (true); pushWaves (true); upTicks = 0;
               #if JUCE_IOS
                if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone && DubHaptics::available())      // the page adds its HAPTIC button
                    web->emitEventIfBrowserIsVisible ("haptics", juce::var (new juce::DynamicObject()));
               #endif
            })
            .withEventListener ("haptic", [this] (juce::var v)
            {
               #if JUCE_IOS
                if (haptics != nullptr) haptics->setMode (juce::jlimit (0, 2, (int) v.getProperty ("mode", 0)));
               #else
                juce::ignoreUnused (this, v);
               #endif
            })
            .withEventListener ("song", [this] (juce::var v)      // ARRANGE: the song as rows of 0 / 1 per bar + the page's own copy of it
            {
                juce::StringArray rows; if (auto* a = v.getProperty ("rows", {}).getArray()) for (auto& r : *a) rows.add (r.toString());
                proc.looper.setSong ((int) v.getProperty ("len", 0), (int) v.getProperty ("bars", 4), rows); proc.songJson = v.getProperty ("json", {}).toString();
            })
            .withEventListener ("loopMaster", [this] (juce::var v) { proc.setMaster (v.getProperty ("json", {}).toString()); })      // the MASTER strip (24 Dec)
            .withEventListener ("songs", [this] (juce::var v) { songs (v); })
           #if DUB_CLOUD
            .withEventListener ("cloud", [this] (juce::var v) { cloud (v); })
           #endif
            .withEventListener ("songSeek", [this] (juce::var v) { proc.looper.seekSong ((int) v.getProperty ("bar", 0)); })
            .withEventListener ("note", [this] (juce::var v)
            {
                const int n = juce::jlimit (0, 127, (int) v.getProperty ("note", 60));
                sendMidi (v.getProperty ("on", false) ? juce::MidiMessage::noteOn (1, n, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, n));
            })
            .withEventListener ("cc", [this] (juce::var v)
                { sendMidi (juce::MidiMessage::controllerEvent (1, (int) v.getProperty ("cc", 0), (int) v.getProperty ("val", 0))); })
           #if JUCE_IN_APP_PURCHASES
            .withEventListener ("tipInfo", [this] (juce::var) { tips.ask(); })
            .withEventListener ("tipBuy",  [this] (juce::var v) { tips.buy (v.getProperty ("id", {}).toString()); })
           #endif
            .withEventListener ("shareLink", [this] (juce::var v)
            {
                const auto url = v.getProperty ("url", {}).toString();
               #if JUCE_IOS
                const bool sheetOnly = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
                shareBox = juce::ContentSharer::shareTextScoped (url, [] (bool, const juce::String&) {}, this);      // the phone's own share sheet
               #else
                const bool sheetOnly = false;
               #endif
                if (sheetOnly) return;
                juce::SystemClipboard::copyTextToClipboard (url);      // plugins (and an AUv3 whose host shows no sheet) get the link on the clipboard
                web->emitEventIfBrowserIsVisible ("linkCopied", juce::var (new juce::DynamicObject()));
            })
            .withEventListener ("pasteLink", [this] (juce::var)      // only on the button; the page keeps nothing but a #p= link
            {
                auto* o = new juce::DynamicObject(); o->setProperty ("text", juce::SystemClipboard::getTextFromClipboard());
                web->emitEventIfBrowserIsVisible ("pasteText", juce::var (o));
            })
            .withEventListener ("midiSel", [this] (juce::var v) { if (proc.appMidi) proc.appMidi->select (v.getProperty ("name", {}).toString(), (int) v.getProperty ("ch", 0)); })
            .withEventListener ("midiOut", [this] (juce::var v) { auto* b = v.getProperty ("b", {}).getArray(); if (! proc.appMidi || b == nullptr || b->isEmpty() || b->size() > 65536) return;      // page -> a MIDI device: lights, hellos, SysEx
                juce::MemoryBlock d; for (auto& x : *b) { const auto c = (juce::uint8) (int) x; d.append (&c, 1); }
                proc.appMidi->send (v.getProperty ("name", {}).toString(), juce::MidiMessage (d.getData(), (int) d.getSize())); })
            .withEventListener ("moCfg", [this] (juce::var v) { if (proc.appMidi) proc.appMidi->outCfg (v.getProperty ("name", {}).toString(), (int) v.getProperty ("ch", 0), (bool) v.getProperty ("clock", false), (bool) v.getProperty ("one", false)); })
            .withEventListener ("pickText", [this] (juce::var) { pickText(); })
            .withEventListener ("saveProject", [this] (juce::var v) { saveProject (v.getProperty ("json", {}).toString()); })      // SAVE EVERYTHING: the page's project + this engine's loop layers, to a file the person picks (owner 14 Dec)
            .withEventListener ("loopThrow", [this] (juce::var v) { proc.looper.loopThrow.store ((bool) v.getProperty ("on", false)); })
            .withEventListener ("loopEcho", [this] (juce::var v)      // the mixer's ECHO panel: the loops' own delay
            {
                auto& L = proc.looper;
                L.echoDiv.store (juce::jlimit (0, 5, (int) v.getProperty ("div", 2))); L.echoMode.store (juce::jlimit (0, 3, (int) v.getProperty ("mode", 0)));
                L.echoFb.store (juce::jlimit (0.0f, .95f, (float) (double) v.getProperty ("fb", .48))); L.echoTone.store (juce::jlimit (300.0f, 8000.0f, (float) (double) v.getProperty ("tone", 2600.0)));
                L.echoRet.store (juce::jlimit (0.0f, 1.25f, (float) (double) v.getProperty ("ret", 1.0))); L.echoDw.store (juce::jlimit (-1.0f, 1.0f, (float) (double) v.getProperty ("dw", 0.0)));
                L.echoToRev.store (juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("toRev", .25))); L.echoWidth.store (juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("width", .85))); L.echoSolo.store ((int) v.getProperty ("solo", 0) != 0); L.anySolo.store ((int) v.getProperty ("anySolo", 0) != 0);
                L.echoFlt.store (juce::jlimit (-100.0f, 100.0f, (float) (double) v.getProperty ("flt", 0.0))); L.echoSPre.store ((int) v.getProperty ("sPre", 0) != 0); L.echoMute.store ((int) v.getProperty ("mute", 0) != 0);
            })
            .withEventListener ("loopRev", [this] (juce::var v)      // the mixer's REVERB return: TYPE, SIZE, TONE, PRE-DLY, RETURN, REVERB -> DELAY
            {
                auto& L = proc.looper;
                L.revRet.store (juce::jlimit (0.0f, 1.25f, (float) (double) v.getProperty ("ret", 1.0))); L.revSolo.store ((int) v.getProperty ("solo", 0) != 0); L.anySolo.store ((int) v.getProperty ("anySolo", 0) != 0); L.revDw.store (juce::jlimit (-1.0f, 1.0f, (float) (double) v.getProperty ("dw", 0.0))); L.revToDly.store (juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("toDly", 0.0))); L.revPre.store (juce::jlimit (0.0f, 100.0f, (float) (double) v.getProperty ("pre", 0.0)));
                L.revFlt.store (juce::jlimit (-100.0f, 100.0f, (float) (double) v.getProperty ("flt", 0.0))); L.revSPre.store ((int) v.getProperty ("sPre", 0) != 0); L.revMute.store ((int) v.getProperty ("mute", 0) != 0);
                L.setReverb (juce::jlimit (0, 4, (int) v.getProperty ("type", 0)), juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("size", .5)), juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("tone", .5)), juce::jlimit (0.0f, 1.0f, (float) (double) v.getProperty ("damp", 0.0)));
            })
            .withEventListener ("loopComp", [this] (juce::var v)      // the mixer's COMP return (owner 15 Dec): New York compression, its ON, FILTER, sends, PRE | POST
            {
                auto& L = proc.looper; auto f = [&v] (const char* k, double d) { return (float) (double) v.getProperty (k, d); };
                L.compThr.store (juce::jlimit (-60.0f, 0.0f, f ("thr", -31.2))); L.compRatio.store (juce::jlimit (1.0f, 20.0f, f ("ratio", 8))); L.compKnee.store (juce::jlimit (0.0f, 40.0f, f ("knee", 0)));
                L.compAtt.store (juce::jlimit (.0005f, 1.0f, f ("att", .01))); L.compRel.store (juce::jlimit (.02f, 1.0f, f ("rel", .15))); L.compMk.store (juce::jlimit (1.0f, 6.0f, f ("mk", 1)));
                L.compFlt.store (juce::jlimit (-100.0f, 100.0f, f ("flt", 0))); L.compToDly.store (juce::jlimit (0.0f, 1.0f, f ("toDly", 0))); L.compToRev.store (juce::jlimit (0.0f, 1.0f, f ("toRev", 0)));
                L.compRet.store (juce::jlimit (0.0f, 1.25f, f ("ret", .5))); L.compOn.store ((int) v.getProperty ("on", 1) != 0); L.compMute.store ((int) v.getProperty ("mute", 0) != 0); L.compSPre.store ((int) v.getProperty ("sPre", 0) != 0);
                L.compSolo.store ((int) v.getProperty ("solo", 0) != 0); L.anySolo.store ((int) v.getProperty ("anySolo", 0) != 0);
            })
            .withEventListener ("loopLoad", [this] (juce::var v) { if (proc.looper.loadLoops (v)) { proc.looper.setSong (0, 4, {}); proc.songJson = "keep"; pushLoop (true); pushWaves (true); } })      // opening a project: its loop layers into the engine      // the page's CHOOSE FILE (patch backup): opened and read here; iOS WebKit's own file input deadlocked / lost the file (11 Dec)
            .withEventListener ("midiOpen", [this] (juce::var) { if (proc.appMidi) proc.appMidi->open(); })      // Windows plugin: ENABLE MIDI opens the devices
            .withEventListener ("btMidi",  [] (juce::var) { juce::BluetoothMidiDevicePairingDialogue::open(); })      // iOS: Bluetooth MIDI is paired from inside the app
            .withEventListener ("presetPicked", [this] (juce::var v) { proc.presetName = v.getProperty ("name", {}).toString(); })
            .withEventListener ("drumProg", [this] (juce::var v) { proc.setDrumProgJson (v.getProperty ("json", {}).toString()); proc.drumName = v.getProperty ("name", {}).toString(); })
            .withEventListener ("inScale",    [this] (juce::var v) { proc.setInScale ((bool) v.getProperty ("on", false)); })
            .withEventListener ("synthSweep", [this] (juce::var v) { proc.setSynthSweep ((float) (double) v.getProperty ("v", -1.0)); })
            .withEventListener ("manualBpm", [this] (juce::var v) { proc.manualBpm.store (juce::jlimit (20.0, 400.0, (double) v.getProperty ("v", 120.0))); })
            .withEventListener ("bend", [this] (juce::var v)
                { sendMidi (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + (int) std::lround ((double) v.getProperty ("v", 0.0) * 8191)))); })
            .withEventListener ("pattern", [this] (juce::var v)
            {
                proc.setPatternsFromUi (v.getProperty ("groove", {}).toString(), v.getProperty ("seq", {}).toString());
                seenVer = proc.patternVersion();
            })
            .withEventListener ("loopStart", [this] (juce::var v) { proc.looper.request (juce::jlimit (1, 8, (int) v.getProperty ("bars", 4)), (bool) v.getProperty ("layer", false)); pushLoop (true); })
            .withEventListener ("click",      [this] (juce::var v) { proc.clickOn.store ((bool) v.getProperty ("on", true)); })
            .withEventListener ("metroSeq",   [this] (juce::var v) { proc.metroSeq.store ((bool) v.getProperty ("on", false)); })
            .withEventListener ("slotQueue",  [this] (juce::var v) { proc.setSlotQueue ((int) v.getProperty ("k", -1)); })
            .withEventListener ("seqRecArm",  [this] (juce::var v) { proc.seqRecArm.store ((bool) v.getProperty ("on", false)); })
            .withEventListener ("loopCancel", [this] (juce::var) { proc.looper.cancel(); })
            .withEventListener ("loopUndo",   [this] (juce::var) { proc.looper.undo(); pushLoop (true); })
            .withEventListener ("loopClear",  [this] (juce::var) { proc.looper.clear(); pushLoop (true); })
            .withEventListener ("loopPlay",   [this] (juce::var v) { proc.looper.userPlay ((bool) v.getProperty ("on", true)); pushLoop (true); })
            .withEventListener ("loopLayer",  [this] (juce::var v)
            {
                const int i = (int) v.getProperty ("i", -1);
                proc.looper.setLayer (i, (float) (double) v.getProperty ("vol", 1.0), (bool) v.getProperty ("mute", false), (bool) v.getProperty ("m", false), (bool) v.getProperty ("s", false));
                const juce::var eq = v.getProperty ("eq", {}), fx = v.getProperty ("fx", {});      // mixer strip (21 Nov): EQ dB LOW / MID / HIGH, FILTER, DELAY / REVERB %
                auto at = [] (const juce::var& a, int k) { return a.isArray() && k < a.size() ? (float) (double) a[k] : 0.0f; };
                if (eq.isArray() || fx.isArray() || v.hasProperty ("flt"))
                    proc.looper.setStrip (i, at (eq, 0), at (eq, 1), at (eq, 2), (float) (double) v.getProperty ("flt", 0.0), at (fx, 0) / 100.0f, at (fx, 1) / 100.0f, at (fx, 2) / 100.0f, (bool) v.getProperty ("pre", false));
            })
            .withEventListener ("loopFreeze", [this] (juce::var v) { freeze ((int) v.getProperty ("at", -1)); })      // ❄ FREEZE (owner 16 Dec)
            .withEventListener ("loopDel",    [this] (juce::var v) { proc.looper.removeAt ((int) v.getProperty ("i", -1)); pushLoop (true); pushWaves (true); })      // the ⋯ menu's DELETE / UNFREEZE
            .withEventListener ("loopExport", [this] (juce::var v) { juce::StringArray rows; if (auto* a = v.getProperty ("rows", {}).getArray()) for (auto& r : *a) rows.add (r.toString()); exportLoop (v.getProperty ("mode", "wav").toString() == "stems", rows, (int) v.getProperty ("bars", 4), (int) v.getProperty ("end", 0)); })
            .withEventListener ("winH", [this] (juce::var v)      // keyboard and / or STEPS folded: the window shrinks to the synth (you see more of the DAW); unfolded: the height you had comes back
            {
                if (onMobile) return;      // iPhone / iPad: the app always fills the screen
                if ((bool) v.getProperty ("restore", false)) { if (tallH > 0) winSize (tallH); tallH = 0; return; }
                const int h = (int) v.getProperty ("h", 0) + barH() + gripH;      // + the Import / Export bar on top and the resize strip below
                if (h < 200) return;
                if (tallH == 0) { if (h >= getHeight()) return; tallH = getHeight(); }
                if (h >= tallH) { winSize (tallH); tallH = 0; return; }      // STEPS / KEYS opened again: grow, never past the height you had
                winSize (juce::jmax (300, h));
            })
            .withEventListener ("setParam", [this] (juce::var v)
            {
                proc.presetName.clear();      // edited: the preset name no longer describes the sound (a patch pick sends its params first, then presetPicked)
                if (auto* prm = proc.apvts.getParameter (v.getProperty ("id", {}).toString()))
                {
                    float norm = 0.0f;
                    if (v.hasProperty ("norm")) norm = (float) (double) v.getProperty ("norm", 0.0);
                    else                                    // the page sends its own value: a choice name, a bool or a plain number
                    {
                        const auto val = v.getProperty ("value", {});
                        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (prm))
                        {
                            int idx = ch->choices.indexOf (val.toString());
                            if (idx < 0) idx = val.isBool() ? (bool) val ? 1 : 0 : (int) val;
                            norm = ch->convertTo0to1 ((float) juce::jlimit (0, ch->choices.size() - 1, idx));
                        }
                        else if (dynamic_cast<juce::AudioParameterBool*> (prm)) norm = (bool) val ? 1.0f : 0.0f;
                        else norm = prm->convertTo0to1 ((float) (double) val);
                    }
                    prm->beginChangeGesture(); prm->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, norm)); prm->endChangeGesture();
                }
            }));
        addAndMakeVisible (*web);
        addChildComponent (generic);
        addAndMakeVisible (imp); addAndMakeVisible (exp); addAndMakeVisible (mode); addAndMakeVisible (status);
        imp.setButtonText ("Import patch (.dub)"); exp.setButtonText ("Export patch (.dub)"); mode.setButtonText ("Generic view");
        status.setJustificationType (juce::Justification::centredLeft);
        mode.onClick = [this] { showGeneric = ! showGeneric; web->setVisible (! showGeneric); generic.setVisible (showGeneric);
                                mode.setButtonText (showGeneric ? "Web view" : "Generic view"); };
        imp.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Import a Dub Chords patch", juce::File(), "*.dub;*.json");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                if (! fc.getResult().existsAsFile()) return;
                const auto text = fc.getResult().loadFileAsString();
                if (web && juce::JSON::parse (text).getProperty ("kind", {}).toString() == "project") { sendText (text.toRawUTF8(), text.getNumBytesAsUTF8()); return; }      // a whole song: the page opens it
                const auto name = proc.importPatchJson (text);
                status.setText (name.isEmpty() ? "Could not read that file" : "Loaded: " + name, juce::dontSendNotification);
                if (name.isNotEmpty() && web) { proc.presetName.clear(); web->emitEventIfBrowserIsVisible ("patchImported", juce::var (new juce::DynamicObject())); }      // the preset menu no longer names the sound
            });
        };
        exp.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Export patch", juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("dub-chords-patch-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d") + ".dub"), "*.dub");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult(); if (f == juce::File()) return;
                const bool ok = f.replaceWithText (proc.exportPatchJson (f.getFileNameWithoutExtension()));
                status.setText (ok ? "Saved " + f.getFileName() : "Could not save", juce::dontSendNotification);
            });
        };
        // owner 4 Dec: the top bar can be folded to a thin strip (optional; saved with the song). The strip stays, so there is always a way back.
        addChildComponent (hideBar); addChildComponent (showBar);
        hideBar.setButtonText (juce::String::fromUTF8 ("Hide \xe2\x96\xb2")); showBar.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xbc"));
        showBar.setTitle ("Show top bar"); showBar.setTooltip ("Show top bar");
        hideBar.onClick = [this] { setBarHidden (true); };
        showBar.onClick = [this] { setBarHidden (false); };
        web->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
       #if JUCE_IN_APP_PURCHASES
        tips.emit = [this] (const juce::Identifier& id, juce::var v) { if (web) web->emitEventIfBrowserIsVisible (id, v); };
       #endif
        setResizable (true, true);
        if (onMobile)
        {   // iPhone / iPad: fill the screen, no desktop size limits; the page picks its own Simple view on a phone
            setResizeLimits (200, 200, 4000, 4000);
            for (auto* c : { (juce::Component*) &imp, (juce::Component*) &exp, (juce::Component*) &mode, (juce::Component*) &status }) c->setVisible (false);
            setSize (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getWidth(), juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getHeight());
        }
        else
        {
        setResizeLimits (960, 300, 3200, 2200);      // min height 300 (18 Nov): with the keyboard folded the window shrinks to the synth
        {   // default window 1600x900 (16:9); shrunk only if the screen is smaller (resizable, 960x620 .. 3200x2200)
            auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
            const int sw = proc.apvts.state.getProperty ("edW", 0), sh = proc.apvts.state.getProperty ("edH", 0);      // the size this song's window had (owner 11 Dec: a reopened song came back at 1600x900, "upscaled")
            if (sw >= 960 && sh >= 300) setSize (juce::jmin (sw, area.getWidth()), juce::jmin (sh, area.getHeight()));
            else setSize (juce::jmax (960, juce::jmin (1600, area.getWidth() - 40)), juce::jmax (620, juce::jmin (900, area.getHeight() - 90)));
        }
        keepSize = true;
        }
        if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone) dubAppStart();
        startTimerHz (30);
       #if JUCE_IOS
        haptics = std::make_unique<DubHaptics> (proc.haptic);
       #endif
        addChildComponent (update);
        update.setButtonText ("Update available"); update.setURL (juce::URL (UpdateCheck::downloadUrl));
        update.setFont (juce::FontOptions (14.0f, juce::Font::bold), false, juce::Justification::centredRight);
       #if ! JUCE_IOS      // the iPhone / iPad app is updated by Apple
        // owner 4 Dec: nothing goes online unless this is clicked
        addAndMakeVisible (check);
        const juce::Component::SafePointer<DubChordsEditor> self (this);      // made here: MSVC reads "this" inside a nested lambda's capture as the lambda
        // owner 6 Dec: check by itself when the window opens, unless "Auto" is switched off (saved for every project and host)
        autoChk.setToggleState (autoCheckOn(), juce::dontSendNotification); addAndMakeVisible (autoChk);
        autoChk.onClick = [this] { if (auto* f = settingsFile()) { f->setValue ("autoUpdateCheck", autoChk.getToggleState()); f->saveIfNeeded(); } };
        check.onClick = [this, self]
        {
            status.setText ("Checking dubchords106.com...", juce::dontSendNotification);
            juce::Thread::launch ([safe = self]
            {
                const auto remote = juce::URL (UpdateCheck::versionUrl).readEntireTextStream (false).upToFirstOccurrenceOf ("\n", false, false).trim();
                juce::MessageManager::callAsync ([safe, remote]
                {
                    if (safe == nullptr) return;
                    const bool newer = UpdateCheck::isNewer (remote, JucePlugin_VersionString);
                    safe->update.setVisible (newer); safe->resized();
                    const bool read = remote.isNotEmpty() && remote.containsOnly ("0123456789.");
                    safe->status.setText (newer ? "Version " + remote + " is out." : read ? juce::String ("You have the latest version (") + JucePlugin_VersionString + ")." : "Could not check. Try dubchords106.com/beta.", juce::dontSendNotification);
                    if (safe->isMacApp() && (newer || std::exchange (safe->manualCheck, false)))
                    {
                        if (newer) juce::NativeMessageBox::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, "Dub Chords 106", "Version " + remote + " is out.", "Download", "Later"),
                                                                    [] (int r) { if (r == 1) juce::URL (UpdateCheck::downloadUrl).launchInDefaultBrowser(); });
                        else juce::NativeMessageBox::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::InfoIcon, "Dub Chords 106", safe->status.getText()), nullptr);
                    }
                });
            });
        };
        if (autoCheckOn()) check.onClick();
       #endif
    }
    ~DubChordsEditor() override
    {
        stopTimer();
        if (autoPool != nullptr) autoPool->removeAllJobs (false, 10000);      // a song being saved is finished first
       #if JUCE_MAC
        if (appWin != nullptr) { appWin->removeKeyListener (this); juce::MenuBarModel::setMacMainMenu (nullptr); }
       #endif
    }
   #if JUCE_MAC
    // Mac app (owner 11 Dec): a real Mac window (native title bar, Audio/MIDI Settings in the app menu instead of JUCE's "Options" button),
    // and key presses the page did not use are swallowed here, else the Mac plays its alert sound on every computer-keyboard note
    struct MacMenus : juce::MenuBarModel
    {
        DubChordsEditor& ed; explicit MacMenus (DubChordsEditor& e) : ed (e) {}
        juce::StringArray getMenuBarNames() override { return { "File", "View" }; }
        juce::PopupMenu getMenuForIndex (int i, const juce::String&) override
        {
            juce::PopupMenu m;
            if (i == 0) { m.addItem ("Import Patch...", [this] { ed.imp.onClick(); }); m.addItem ("Export Patch...", [this] { ed.exp.onClick(); }); }
            else m.addItem ("Generic View", true, ed.showGeneric, [this] { ed.mode.onClick(); });
            return m;
        }
        void menuItemSelected (int, int) override {}
    } noMenus { *this };
    void setAppMenu()
    {
        juce::PopupMenu extra;
        extra.addItem ("Check for Updates...", [this] { manualCheck = true; check.onClick(); });
        extra.addItem ("Check Automatically", true, autoChk.getToggleState(), [this] { autoChk.setToggleState (! autoChk.getToggleState(), juce::dontSendNotification); autoChk.onClick(); setAppMenu(); });
        extra.addSeparator();
        extra.addItem ("Audio/MIDI Settings...", [] { if (auto* h = juce::StandalonePluginHolder::getInstance()) h->showAudioSettingsDialog(); });
        juce::MenuBarModel::setMacMainMenu (&noMenus, &extra);
    }
    juce::Component::SafePointer<juce::DocumentWindow> appWin;
    void parentHierarchyChanged() override
    {
        if (appWin != nullptr || proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone) return;
        auto* w = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent()); if (w == nullptr) return;
        appWin = w;
        juce::Component::SafePointer<DubChordsEditor> self (this);      // a moment later: the window is still being built now (switching here left it at its smallest size)
        juce::MessageManager::callAsync ([self]
        {
            if (self == nullptr || self->appWin == nullptr) return;
            auto* w = self->appWin.getComponent(); auto* me = self.getComponent();
            const auto size = me->getBounds().getBottomRight();
            for (auto* c : w->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Options") b->setVisible (false);
            w->setTitleBarButtonsRequired (juce::DocumentWindow::allButtons, true);
            w->setUsingNativeTitleBar (true);
            w->addKeyListener (me);
            me->macApp = true; me->setAppMenu(); me->resized();
            w->setContentComponentSize (size.x, size.y);
        });
    }
    bool keyPressed (const juce::KeyPress& k, juce::Component*) override      // Cmd shortcuts (Quit...) still reach the menu
    {
        const int c = k.getKeyCode();      // arrows reach the page (kit / patch stepping): macOS offers them to the window first, and claiming them here hid them from the web view
        const bool arrow = c == juce::KeyPress::leftKey || c == juce::KeyPress::rightKey || c == juce::KeyPress::upKey || c == juce::KeyPress::downKey;
        return ! k.getModifiers().isCommandDown() && ! arrow;
    }
   #else
    bool keyPressed (const juce::KeyPress&, juce::Component*) override { return false; }
   #endif
   #if JUCE_IOS || JUCE_ANDROID
    static constexpr bool onMobile = true;
   #else
    static constexpr bool onMobile = false;
   #endif
    int tallH = 0;      // the window height before the keyboard was folded (0 = not shrunk)

    static constexpr int gripH = 14;
    // the page folds KEYS / STEPS and the window resizes itself: the Mac web view kept its old place, so the picture and the clicks were ~100 px apart
    // (owner 15 Dec: MIDI title did nothing, more clicks opened FOCUS). A hand resize fixed it, so do the same a moment later: set the web view's bounds again.
    void winSize (int h)
    {
        setSize (getWidth(), h);
        juce::Component::SafePointer<DubChordsEditor> self (this);
        juce::Timer::callAfterDelay (80, [self] { if (self == nullptr || self->web == nullptr) return; auto b = self->web->getBounds(); self->web->setBounds (b.withTrimmedBottom (1)); self->web->setBounds (b); });
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff1b1c20)); }      // behind the bottom strip
    void resized() override
    {
        if (keepSize && ! onMobile) { proc.apvts.state.setProperty ("edW", getWidth(), nullptr); proc.apvts.state.setProperty ("edH", getHeight(), nullptr); }      // saved with the song
        auto r = getLocalBounds(); const bool hidden = barHidden(); auto top = r.removeFromTop (barH());
        if (! onMobile) r.removeFromBottom (gripH);      // the web view is a native view drawn over everything: keep a strip free so the resize corner can be grabbed (owner 11 Dec, GarageBand)
        for (juce::Component* c : { (juce::Component*) &imp, (juce::Component*) &exp, (juce::Component*) &mode, (juce::Component*) &status, (juce::Component*) &check, (juce::Component*) &autoChk })
            c->setVisible (! hidden && ! onMobile && ! isMacApp());
        hideBar.setVisible (! hidden && ! onMobile && ! isMacApp()); showBar.setVisible (hidden && ! onMobile && ! isMacApp());
        if (isMacApp()) { update.setBounds ({}); web->setBounds (r); generic.setBounds (r); return; }
        if (hidden) { showBar.setBounds (top); update.setBounds ({}); web->setBounds (r); generic.setBounds (r); return; }
        top = top.reduced (4); hideBar.setBounds (top.removeFromRight (70)); top.removeFromRight (6);
        imp.setBounds (top.removeFromLeft (150)); top.removeFromLeft (6); exp.setBounds (top.removeFromLeft (150)); top.removeFromLeft (6);
        mode.setBounds (top.removeFromLeft (110)); top.removeFromLeft (8); if (update.isVisible()) update.setBounds (top.removeFromRight (150)); check.setBounds (top.removeFromRight (140)); autoChk.setBounds (top.removeFromRight (62)); status.setBounds (top);
        web->setBounds (r); generic.setBounds (r);
    }

    bool keepSize = false;      // set once the constructor has chosen the size, so the default is never saved over the song's
    bool macApp = false, manualCheck = false;      // macApp: the Mac app (owner 11 Dec), whose top bar lives in the Mac menu bar instead
    bool isMacApp() const { return macApp; }
    bool barHidden() const { return ! onMobile && (bool) proc.apvts.state.getProperty ("barHidden", false); }
    int barH() const       { return onMobile || isMacApp() ? 0 : barHidden() ? 12 : 32; }
    void setBarHidden (bool h)
    {
        proc.apvts.state.setProperty ("barHidden", h, nullptr);
        if (h && showGeneric) mode.triggerClick();      // Generic view's way back lives in the bar
        resized();
    }

private:
    static std::optional<juce::WebBrowserComponent::Resource> resource (const juce::String& url)
    {
        const auto path = url.fromFirstOccurrenceOf ("?", false, false).isEmpty() ? url : url.upToFirstOccurrenceOf ("?", false, false);
        if (path == "/" || path == "/index.html")
        {
            auto* d = reinterpret_cast<const std::byte*> (DubUIData::index_html);
            return juce::WebBrowserComponent::Resource { std::vector<std::byte> (d, d + DubUIData::index_htmlSize), "text/html" };
        }
        return std::nullopt;
    }

    // every parameter whose normalised value changed since the last push (host automation, preset, patch import, the page itself)
    // looper status to the page (only when something changed)
    // ❄ FREEZE: the hidden copy renders on a worker thread; the layer is added here, then the page hears 'loopFrozen' (before the 'loop' update)
    bool freezing = false;
    static double loudness (const std::vector<float>& L, const std::vector<float>& R)      // as the page's midiLoud: average loudness of the parts that sound (MIDI STRIP DOWN balances its strips with it)
    {
        constexpr size_t W = 4800; double s = 0; int k = 0;
        for (size_t i = 0; i + W <= L.size(); i += W) { double e = 0; for (size_t j = i; j < i + W; j += 4) e += L[j] * L[j] + R[j] * R[j]; e /= W / 2.0; if (e > 1e-5) { s += e; ++k; } }
        return std::sqrt (k > 0 ? s / k : 1e-4);
    }
    void freeze (int at)
    {
        auto say = [this] (bool ok, const juce::String& msg, int at2, int grow, double secs, double loud = 0)
        {
            auto* o = new juce::DynamicObject(); o->setProperty ("ok", ok); o->setProperty ("msg", msg); o->setProperty ("at", at2); o->setProperty ("grow", grow); o->setProperty ("secs", secs); o->setProperty ("loud", loud);
            web->emitEventIfBrowserIsVisible ("loopFrozen", juce::var (o));
        };
        if (freezing) return;
        if (proc.looper.state.load() != HostLooper::Idle) { say (false, "Wait for the recording to finish first.", -1, 0, 0); return; }
        freezing = true; const double t0 = juce::Time::getMillisecondCounterHiRes(), loopNow = proc.looper.loopLength();
        std::shared_ptr<DubChordsProcessor> copy = proc.freezeCopy();
        juce::Component::SafePointer<DubChordsEditor> safe (this);
        juce::Thread::launch ([copy, loopNow, at, t0, safe, say]() mutable
        {
            auto L = std::make_shared<std::vector<float>>(), R = std::make_shared<std::vector<float>>(); double beats = 0, tempo = 120;
            const bool ok = copy->renderFreeze (loopNow, *L, *R, beats, tempo);
            juce::MessageManager::callAsync ([copy = std::move (copy), L, R, ok, beats, tempo, loopNow, at, t0, safe, say]() mutable
            {
                copy.reset();      // the hidden engine goes on the message thread, where it was made
                auto* e = safe.getComponent(); if (e == nullptr) return;
                e->freezing = false; const double secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
                if (! ok) { say (false, "The frozen pattern came out silent. Is the pattern empty, or the sound off?", -1, 0, secs); return; }
                if (std::abs (e->proc.looper.loopLength() - loopNow) > 1e-9) { say (false, "The loop changed while freezing. Try FREEZE again.", -1, 0, secs); return; }
                const int n0 = e->proc.looper.count.load(), at2 = at < 0 || at > n0 ? n0 : at;
                const int grow = e->proc.looper.addFrozen (*L, *R, beats, tempo, at2);
                if (grow == 0) { say (false, "Wait for the recording to finish first.", -1, 0, secs); return; }
                if (! e->proc.hostLock.load()) e->proc.looper.userPlay (false);      // FREEZE stops everything (owner 24 Dec): addFrozen starts the loop. While a DAW plays, the loop plays on with it
                say (true, {}, at2, grow, secs, loudness (*L, *R)); e->pushLoop (true); e->pushWaves (true);
            });
        });
    }
    // SONGS (24 Dec): the page asks, this answers with 'songsRe' {id}. Files are read here; a file's loops wait in songFileLoops until 'put'.
    void songs (const juce::var& v)
    {
        const int id = v.getProperty ("id", 0); const auto op = v.getProperty ("op", {}).toString(); auto& lo = proc.looper;
        auto answer = [this, id] (std::function<void (juce::DynamicObject&)> fill, bool err = false)
        { auto* o = new juce::DynamicObject(); o->setProperty ("id", id); if (err) o->setProperty ("err", true); if (fill) fill (*o); web->emitEventIfBrowserIsVisible ("songsRe", juce::var (o)); };
        if (op == "keep") proc.songLoops[v.getProperty ("key", {}).toString()] = lo.shelve();
        else if (op == "mine") { proc.songMine = v.getProperty ("json", {}).toString(); answer (nullptr); }
        else if (op == "mineGet") answer ([this] (juce::DynamicObject& o) { o.setProperty ("b64", juce::Base64::toBase64 (proc.songMine)); });      // b64: JUCE escapes long text with many quotes very slowly (7 s for one real song)
        else if (op == "put")
        {
            const auto key = v.getProperty ("key", {}).toString(); bool ok = true;
            if ((bool) v.getProperty ("none", false)) ok = lo.unshelve ({});
            else if (key.isNotEmpty()) { const auto it = proc.songLoops.find (key); ok = lo.unshelve (it != proc.songLoops.end() ? it->second : HostLooper::Shelf()); }      // not found (closed and opened again): no loops
            else { ok = lo.unshelve ({}); lo.loadLoops (songFileLoops); songFileLoops = juce::var(); }
            lo.setSong (0, 4, {}); proc.songJson.clear();
            pushLoop (true, true); pushWaves (true); answer (nullptr, ! ok);
        }
        else if (op == "read")
        {
            const int i = v.getProperty ("i", -1); if (i < 0 || i >= songFiles.size()) { answer (nullptr, true); return; }
            juce::Thread::launch ([safe = juce::Component::SafePointer<DubChordsEditor> (this), answer, u = songFiles[i], hold = songHold]      // on its own thread: the file may still have to come down from iCloud
            {
                juce::var loops; const auto o = songWithoutLoops (readSong (u), loops); const auto text = o.isObject() ? juce::JSON::toString (o, true) : juce::String();
                juce::MessageManager::callAsync ([safe, answer, loops, text]
                {
                    if (safe == nullptr) return;
                    if (text.isEmpty()) { answer (nullptr, true); return; }
                    safe->songFileLoops = loops; answer ([&text] (juce::DynamicObject& r) { r.setProperty ("b64", juce::Base64::toBase64 (text)); }, false);
                });
            });
        }
        else if (op == "autoLoad") autoLoad (answer);
        else if (op == "autoSave") autoSave (v, answer);
        else if (op == "autoClear") { const auto f = autoFile(); if (f.existsAsFile()) f.moveFileTo (f.getSiblingFile ("last-cleared.dub")); }      // LOOP CLEAR: one step back stays on the disk
       #if DUB_CLOUD
        else if (op == "cloudList")      // the songs in iCloud Drive/Dub Chords, newest first; opened only when picked
        {
            auto* st = settingsFile(); const auto mark = st != nullptr ? st->getValue ("cloudFolder") : juce::String();
            juce::Thread::launch ([safe = juce::Component::SafePointer<DubChordsEditor> (this), answer, mark]
            {
                auto h = std::make_shared<Cloud::Songs> (mark); juce::Array<juce::URL> urls; juce::Array<juce::var> names;
                if (h->dir.isDirectory())
                {
                    Cloud::fetch (h->dir); auto fs = h->dir.findChildFiles (juce::File::findFiles, false, "*.dub");
                    std::sort (fs.begin(), fs.end(), [] (const juce::File& x, const juce::File& y) { return x.getLastModificationTime() > y.getLastModificationTime(); });
                    for (auto& f : fs) { urls.add (juce::URL (f)); names.add (f.getFileName()); }
                }
                juce::MessageManager::callAsync ([safe, answer, h, urls, names]
                {
                    if (safe == nullptr) return;
                    if (! urls.isEmpty()) { safe->songFiles = urls; safe->songHold = h; }
                    answer ([&names] (juce::DynamicObject& o) { o.setProperty ("names", names); }, false);
                });
            });
        }
       #endif
        else if (op == "pick")
        {
           #if JUCE_IOS || JUCE_ANDROID
            const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems;
            chooser = std::make_unique<juce::FileChooser> ("Choose your saved songs", juce::File(), "*.dub;*.json");
           #else
            const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
            chooser = std::make_unique<juce::FileChooser> ("Choose the folder with your saved songs", cloudDir.isDirectory() ? cloudDir : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
           #endif
            chooser->launchAsync (flags, [this, answer] (const juce::FileChooser& fc) { songsFrom (fc.getURLResults(), answer); });
        }
    }
    template <typename Answer> void songsFrom (const juce::Array<juce::URL>& picked, Answer answer)      // a folder, or the files themselves (iPhone)
    {
        juce::Array<juce::URL> all;
        for (auto& u : picked)
        {
            if (! u.isLocalFile() || ! u.getLocalFile().isDirectory()) { all.add (u); continue; }
            auto fs = u.getLocalFile().findChildFiles (juce::File::findFiles, false, "*.dub;*.json");      // the folder itself, not the ones inside it
            std::sort (fs.begin(), fs.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
            for (auto& f : fs) all.add (juce::URL (f));
        }
        if (picked.isEmpty()) { answer (nullptr); return; }      // cancelled: nothing changes
        songFiles.clear(); juce::Array<juce::var> names;
        for (auto& u : all)      // saved songs only: the marks are in the first or last part of the file
            if (auto in = u.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)))
            {
                juce::MemoryBlock b; in->readIntoMemoryBlock (b); const char* p = static_cast<const char*> (b.getData()); const size_t n = b.getSize(), k = juce::jmin (n, (size_t) 400000);
                auto part = juce::String::fromUTF8 (p, (int) k) + juce::String::fromUTF8 (p + (n - k), (int) k); part = part.removeCharacters (" \t\r\n");
                if (part.contains ("\"app\":\"dub-chords-106\"") && part.contains ("\"kind\":\"project\"")) { songFiles.add (u); names.add (u.isLocalFile() ? u.getLocalFile().getFileName() : juce::URL::removeEscapeChars (u.getFileName())); }
            }
        answer ([&names] (juce::DynamicObject& o) { o.setProperty ("names", names); });
    }
    juce::Array<juce::URL> songFiles; juce::var songFileLoops; std::shared_ptr<void> songHold;      // songHold: iPhone / iPad, the permission for the iCloud folder
    static juce::var readSong (const juce::URL& u)
    {
       #if JUCE_MAC || JUCE_IOS
        if (u.isLocalFile()) { juce::MemoryBlock b; if (Cloud::readFile (u.getLocalFile(), b)) return juce::JSON::parse (b.toString()); }
       #endif
        auto in = u.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)); return in != nullptr ? juce::JSON::parse (in->readEntireStreamAsString()) : juce::var();
    }
    static juce::var songWithoutLoops (const juce::var& o, juce::var& loops)      // the page gets the names and switches, never the audio
    {
        auto* d = o.getDynamicObject(); if (d == nullptr) return {};
        loops = o.getProperty ("loops", {}); d->removeProperty ("loops");
        if (auto* ls = loops.getProperty ("layers", {}).getArray(); ls != nullptr && ! ls->isEmpty())
        {
            juce::Array<juce::var> t;
            for (auto& l : *ls) { auto* e = new juce::DynamicObject(); for (auto* k : { "tag", "mute", "solo", "notes", "frz" }) e->setProperty (k, l.getProperty (k, {})); t.add (juce::var (e)); }
            auto* m = new juce::DynamicObject(); m->setProperty ("bars", loops.getProperty ("bars", 4)); m->setProperty ("layers", t); d->setProperty ("loopTags", juce::var (m));
        }
        return o;
    }

    // AUTOSAVE (owner 24 Dec: "they should already"): the app keeps the song with its loops by itself; a DAW project never had them, that stays. The page says when (index.html, AUTOSAVE).
    // One file here, always the song you had last; with iCloud on also <iCloud Drive>/Dub Chords/<name>.dub.
    using SongAnswer = std::function<void (std::function<void (juce::DynamicObject&)>, bool)>;
    static juce::File autoFile() { auto* f = settingsFile(); return f == nullptr ? juce::File() : f->getFile().getSiblingFile ("Dub Chords 106 song").getChildFile ("autosave.dub"); }
    std::unique_ptr<juce::ThreadPool> autoPool;      // one worker: saves never overtake each other
    juce::ThreadPool& saver() { if (autoPool == nullptr) autoPool = std::make_unique<juce::ThreadPool> (1); return *autoPool; }
    void autoSave (const juce::var& v, SongAnswer answer)
    {
        auto shelf = proc.looper.shelve(); const auto file = autoFile(); auto* st = settingsFile();
        if (shelf.owned.empty() || file == juce::File() || proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone) { answer (nullptr, true); return; }
        saver().addJob ([safe = juce::Component::SafePointer<DubChordsEditor> (this), answer, shelf, file, sr = proc.getSampleRate(), json = v.getProperty ("json", {}).toString(), name = v.getProperty ("name", {}).toString(), base = v.getProperty ("base", {}).toString(),
                         mark = st != nullptr ? st->getValue ("cloudFolder") : juce::String()]
        {
            juce::var o = juce::JSON::parse (json); auto* d = o.getDynamicObject(); juce::String used; bool ok = false;
            if (d != nullptr)
            {
                const auto loops = HostLooper::dumpShelf (shelf, sr, d->getProperty ("loopMeta")); d->removeProperty ("loopMeta"); d->setProperty ("loops", loops);
                const auto text = juce::JSON::toString (o, true); const juce::MemoryBlock bytes (text.toRawUTF8(), text.getNumBytesAsUTF8());
                ok = file.getParentDirectory().createDirectory() && file.replaceWithData (bytes.getData(), bytes.getSize());      // written beside it first, then swapped in
               #if DUB_CLOUD
                if (name.isNotEmpty()) { Cloud::Songs h (mark); used = Cloud::saveSong (h.dir, name, base, bytes); }
               #endif
            }
            juce::MessageManager::callAsync ([safe, answer, ok, used] { if (safe != nullptr) answer ([&used] (juce::DynamicObject& r) { r.setProperty ("name", used); }, ! ok); });
        });
    }
    void autoLoad (SongAnswer answer)      // once, when the app opens; a page that only loads again finds its loops still in the engine
    {
        const auto file = autoFile();
        if (proc.autoLoaded || proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone || ! file.existsAsFile()) { proc.autoLoaded = true; answer (nullptr, false); return; }
        saver().addJob ([safe = juce::Component::SafePointer<DubChordsEditor> (this), answer, file]
        {
            juce::var loops; const auto o = songWithoutLoops (juce::JSON::parse (file.loadFileAsString()), loops); const auto text = o.isObject() ? juce::JSON::toString (o, true) : juce::String();
            juce::MessageManager::callAsync ([safe, answer, file, loops, text]
            {
                if (safe == nullptr) return;
                auto& p = safe->proc; auto& lo = p.looper; const bool first = ! p.autoLoaded; p.autoLoaded = true;
                const bool busy = lo.numLayers() != 0 || lo.state.load() != HostLooper::Idle; if (first && ! busy) lo.userPlay (false);      // opening the app never makes a sound: PLAY starts it. busy = already playing something new: the old song waits in its file
                if (! first || busy || text.isEmpty() || ! lo.loadLoops (loops))
                {
                    if (first && ! busy) lo.userPlay (true);      // nothing came back: as on any fresh start
                    if (first) file.copyFileTo (file.getSiblingFile (text.isEmpty() ? "unreadable.dub" : "last-cleared.dub"));
                    answer (nullptr, false); return;
                }
                const auto mine = juce::JSON::parse (p.songMine).getProperty ("rec", {}).getProperty ("key", {}).toString();      // closed while SONGS played another song: these loops belong to MY SONG
                const auto key = mine.isNotEmpty() ? mine : juce::String ("auto"); p.songLoops[key] = lo.shelve(); lo.unshelve ({});
                safe->pushLoop (true, true);
                answer ([&] (juce::DynamicObject& r) { r.setProperty ("key", key); r.setProperty ("mine", p.songMine.isNotEmpty()); r.setProperty ("b64", juce::Base64::toBase64 (text)); }, false);
            });
        });
    }
    juce::File cloudDir;      // desktop, iCloud on: <iCloud Drive>/Dub Chords, where SAVE FILE and SONGS start
   #if DUB_CLOUD
    // iCloud (24 Dec): the page asks 'cloud' {id, op}, this answers 'cloudRe' {id}. The files are moved on a thread of their own (CloudSync.h).
    std::shared_ptr<Cloud::Sent> cloudSent = std::make_shared<Cloud::Sent>(); bool cloudBusy = false;
    void cloudAnswer (int id, const juce::String& err, const juce::StringArray& texts)
    {
        auto* o = new juce::DynamicObject(); o->setProperty ("id", id); if (err.isNotEmpty()) o->setProperty ("err", err);
        juce::Array<juce::var> a; for (auto& t : texts) a.add (t); o->setProperty ("texts", a); web->emitEventIfBrowserIsVisible ("cloudRe", juce::var (o));
    }
    void cloud (const juce::var& v)
    {
        const int id = v.getProperty ("id", 0); auto* f = settingsFile();
        if (v.getProperty ("op", {}).toString() == "pick")      // iPhone / iPad: the folder is chosen once, iOS remembers the permission
        {
            if (f != nullptr && f->getValue ("cloudFolder").isNotEmpty()) { cloudAnswer (id, {}, {}); return; }      // already chosen
            chooser = std::make_unique<juce::FileChooser> ("Choose iCloud Drive", juce::File(), juce::String());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this, id, f] (const juce::FileChooser& fc)
            {
                juce::String mark;
               #if JUCE_IOS
                mark = Cloud::bookmarkOf (fc.getURLResult());
               #endif
                if (mark.isNotEmpty() && f != nullptr) { f->setValue ("cloudFolder", mark); f->saveIfNeeded(); }
                cloudAnswer (id, mark.isEmpty() ? "none" : "", {});
            });
            return;
        }
        if (cloudBusy) { cloudAnswer (id, "slow", {}); return; }      // the last one still waits (a download, or the Mac's own permission question)
        cloudBusy = true; if ((bool) v.getProperty ("first", false)) cloudSent = std::make_shared<Cloud::Sent>();      // a page that starts gets every file again
        juce::Thread::launch ([safe = juce::Component::SafePointer<DubChordsEditor> (this), sent = cloudSent, id, dev = v.getProperty ("dev", {}).toString(), text = v.getProperty ("text", {}).toString(), mark = f != nullptr ? f->getValue ("cloudFolder") : juce::String()]
        {
            const auto r = Cloud::sync (mark, dev, text, *sent);
            juce::MessageManager::callAsync ([safe, r, id]
            {
                if (safe == nullptr) return;
                safe->cloudBusy = false;
                if (r.err == "pick") if (auto* st = settingsFile()) { st->removeValue ("cloudFolder"); st->saveIfNeeded(); }      // the folder is gone: ask again
               #if ! JUCE_IOS
                safe->cloudDir = r.dir;
               #endif
                safe->cloudAnswer (id, r.err, r.texts);
            });
        });
    }
   #endif

    void pushLoop (bool force, bool fresh = false)      // fresh: other loops than before (SONGS), the page builds its strips anew
    {
        auto& lo = proc.looper;
        const int st = lo.state.load(), n = lo.count.load(), seq = lo.msgSeq.load(); const float ps = lo.pos.load();
        const bool pl = lo.playing.load(), kl = lo.kindLayer.load(); const float ph = pl ? lo.playPos.load() : -1.0f;
        if (! force && st == lastLoop[0] && n == lastLoop[1] && seq == lastLoop[2] && pl == (bool) lastLoop[3] && kl == (bool) lastLoop[4] && std::abs (ps - lastLoopPos) < 0.004f && std::abs (ph - lastPh) < 0.002f) return;
        lastLoop[0] = st; lastLoop[1] = n; lastLoop[2] = seq; lastLoop[3] = pl; lastLoop[4] = kl; lastLoopPos = ps; lastPh = ph;
        auto* o = new juce::DynamicObject();
        o->setProperty ("state", st); o->setProperty ("n", n); o->setProperty ("msg", lo.msg.load()); o->setProperty ("msgSeq", seq);
        o->setProperty ("pos", (double) ps); o->setProperty ("playing", pl); o->setProperty ("layer", kl);
        o->setProperty ("bars", lo.bars.load()); o->setProperty ("bpm", lo.bpm0.load()); o->setProperty ("ph", (double) ph);
        juce::Array<juce::var> ls;
        for (int i = 0; i < n; ++i) if (auto* ly = lo.layerIfAny (i))
        {
            auto* e = new juce::DynamicObject(); e->setProperty ("vol", (double) ly->vol.load()); e->setProperty ("mute", ly->btnM.load()); e->setProperty ("solo", ly->btnS.load());
            juce::Array<juce::var> eq, fx; for (auto& g : ly->strip.eq) eq.add ((double) g.load()); fx.add ((double) ly->strip.sendD.load() * 100.0); fx.add ((double) ly->strip.sendR.load() * 100.0); fx.add ((double) ly->strip.sendC.load() * 100.0); e->setProperty ("pre", ly->strip.pre.load());
            e->setProperty ("eq", eq); e->setProperty ("fx", fx); e->setProperty ("flt", (double) ly->strip.flt.load());      // the page shows the strips as the plugin has them (after the editor reopens)
            ls.add (juce::var (e));
        }
        o->setProperty ("layers", ls); if (fresh) o->setProperty ("fresh", true);
        web->emitEventIfBrowserIsVisible ("loop", juce::var (o));
    }
    // strip waveforms to the page ('loopWave'): every layer's peaks (0..100), sent again whenever the set of layers changes (new take, undo, clear, page reload)
    void pushWaves (bool force)
    {
        auto& lo = proc.looper; if (lo.state.load() != HostLooper::Idle) return;      // a take finishes (tail folded in) before its shape is read
        std::vector<const void*> key; for (int i = 0; i < lo.count.load(); ++i) key.push_back (lo.layerIfAny (i));
        if (! force && key == waveKey) return;
        waveKey = key; juce::Array<juce::var> all;
        for (int i = 0; i < (int) key.size(); ++i) { juce::Array<juce::var> p; for (float v : lo.wave (i)) p.add (juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 100.0f)); all.add (p); }
        auto* o = new juce::DynamicObject(); o->setProperty ("w", all); web->emitEventIfBrowserIsVisible ("loopWave", juce::var (o));
    }
    static void writeWav (const juce::File& f, const float* a, const float* b, int n, double rate, float gain)
    {
        f.deleteFile();
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (f), rate, 2, 24, {}, 0));
        if (! w) return;
        juce::AudioBuffer<float> buf (2, n);
        for (int i = 0; i < n; ++i) { buf.setSample (0, i, a[i] * gain); buf.setSample (1, i, b[i] * gain); }
        w->writeFromAudioSampleBuffer (buf, 0, n);
    }
    void exportLoop (bool stems, const juce::StringArray& song = {}, int loopBars = 4, int songEnd = 0)      // song = the ARRANGE rows: save the whole song (owner 24 Dec)
    {
        auto& lo = proc.looper; const int nl = lo.numLayers();
        if (nl == 0) { status.setText ("Nothing to export yet", juce::dontSendNotification); return; }
        const bool whole = ! song.isEmpty();
        const auto base = (whole ? "dub-chords-song-" : "dub-chords-loop-") + juce::String (juce::roundToInt (lo.bpm0.load())) + "bpm-" + juce::String (whole ? songEnd : lo.bars.load()) + "bars-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d");
        const double rate = lo.sampleRate();
        auto desk = juce::File::getSpecialLocation (juce::File::userDesktopDirectory);
        if (! stems)
        {
            chooser = std::make_unique<juce::FileChooser> (whole ? "Save the song" : "Save the loop mix", desk.getChildFile (base + ".wav"), "*.wav");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this, nl, rate, whole, song, loopBars] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult(); if (f == juce::File()) return;
                auto& lo2 = proc.looper; if (lo2.numLayers() != nl) return;
                std::vector<float> L, R; float pk = 0;
                const bool any = whole ? lo2.renderSong (song, loopBars, L, R) : lo2.renderMix (L, R); const int N = (int) L.size();      // EQ / FILTER / fader / DELAY + REVERB, like the live mix
                if (! any) { status.setText ("Every layer is muted, so the mix would be silent", juce::dontSendNotification); return; }
                for (int i = 0; i < N; ++i) pk = juce::jmax (pk, std::abs (L[(size_t) i]), std::abs (R[(size_t) i]));
                writeWav (f.withFileExtension ("wav"), L.data(), R.data(), N, rate, pk > 0 ? 0.891f / pk : 1.0f);   // peak at -1 dBFS
                status.setText ("Saved " + f.getFileName(), juce::dontSendNotification);
            });
        }
        else
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose a folder for the stems (one WAV per layer)", desk);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this, nl, rate, base] (const juce::FileChooser& fc)
            {
                auto dir = fc.getResult(); if (! dir.isDirectory()) return;
                auto& lo2 = proc.looper; if (lo2.numLayers() != nl) return;
                for (int k = 0; k < nl; ++k) { auto* ly = lo2.layer (k); writeWav (dir.getChildFile (base + "-layer" + juce::String (k + 1) + ".wav"), ly->d[0].data(), ly->d[1].data(), ly->N, rate, 1.0f); }
                status.setText ("Saved " + juce::String (nl) + " stem" + (nl > 1 ? "s" : "") + " to " + dir.getFileName(), juce::dontSendNotification);
            });
        }
    }
    void saveProject (const juce::String& json)
    {
        juce::var obj = juce::JSON::parse (json); auto* d = obj.getDynamicObject(); if (d == nullptr) { status.setText ("Could not save the project", juce::dontSendNotification); return; }
        const juce::var loops = proc.looper.dumpLoops (d->getProperty ("loopMeta")); d->removeProperty ("loopMeta"); if (! loops.isVoid()) d->setProperty ("loops", loops);
        const auto name = "dub-chords-project-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d") + ".dub";
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
        if (! tmp.replaceWithText (juce::JSON::toString (obj, true))) { status.setText ("Could not save the project", juce::dontSendNotification); return; }
        chooser = std::make_unique<juce::FileChooser> ("Save the project", cloudDir.isDirectory() ? cloudDir.getChildFile (name) : tmp, "*.dub");      // iOS: the file must exist; the picker copies it where the person chooses
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this, tmp] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult(); if (f == juce::File()) return;
           #if ! JUCE_IOS
            if (f != tmp && ! tmp.copyFileTo (f.withFileExtension ("dub"))) { status.setText ("Could not save the project", juce::dontSendNotification); return; }
           #endif
            status.setText ("Saved " + f.getFileName(), juce::dontSendNotification);
        });
    }
    void sendMidi (juce::MidiMessage m)
    {
        proc.queueUiMidi (m);
    }
    void pushInScale() { auto* o = new juce::DynamicObject(); o->setProperty ("on", proc.getInScale()); web->emitEventIfBrowserIsVisible ("inScale", juce::var (o)); }
    void pushPattern()
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("groove", proc.patchGroove); o->setProperty ("seq", proc.patchSeq);
        web->emitEventIfBrowserIsVisible ("pattern", juce::var (o));
    }

    void pushChanged()
    {
        for (auto* pp : proc.getParameters())
        {
            auto* prm = dynamic_cast<juce::RangedAudioParameter*> (pp); if (! prm) continue;
            const float v = prm->getValue();
            const auto it = sent.find (prm->paramID);
            if (it != sent.end() && it->second == v) continue;      // (a parameter at 0 still has to be announced the first time, or the page never learns it exists)
            sent[prm->paramID] = v;
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", prm->paramID);
            if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (prm)) o->setProperty ("value", ch->getCurrentChoiceName());
            else if (dynamic_cast<juce::AudioParameterBool*> (prm)) o->setProperty ("value", v > .5f);
            else o->setProperty ("value", (double) prm->convertFrom0to1 (v));
            web->emitEventIfBrowserIsVisible ("param", juce::var (o));
        }
    }
    void timerCallback() override
    {
        if (showGeneric) return;
        if (upTicks >= 0 && ++upTicks > 45 && proc.autoLoaded && dubPending().isNotEmpty() && proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone) openPending();
        pushChanged();
        if (auto* am = proc.appMidi.get())      // the app's MIDI keyboards: the list when it changes, then a copy of every message (the engine already played the notes)
        {
            if (am->version() != midiVer)
            {
                midiVer = am->version(); juce::Array<juce::var> nm; for (auto& s : am->names()) nm.add (s);
                auto* o = new juce::DynamicObject(); o->setProperty ("names", nm); juce::Array<juce::var> on; for (auto& s : am->outNames()) on.add (s); o->setProperty ("outs", on); web->emitEventIfBrowserIsVisible ("midiDevices", juce::var (o));
            }
            const auto got = am->take();
            if (! got.empty())
            {
                juce::Array<juce::var> ms;
                for (auto& [src, m] : got) { juce::Array<juce::var> a; a.add (src); for (int k = 0; k < m.getRawDataSize(); ++k) a.add ((int) m.getRawData()[k]); ms.add (a); }
                auto* o = new juce::DynamicObject(); o->setProperty ("m", ms); web->emitEventIfBrowserIsVisible ("midiIn", juce::var (o));
            }
        }
        if (proc.seqStopOut.exchange (false)) proc.apvts.getParameter ("seqOn")->setValueNotifyingHost (0.0f);
        pushLoop (false); pushWaves (false); proc.looper.purge();      // waves after 'loop': the page makes the layers there
        { const int nl = proc.looper.count.load();      // strip meters (21 Nov): each layer's peak after its fader since the last tick
          if (nl > 0 || proc.looper.mstSends()) { juce::Array<juce::var> pk; for (int i = 0; i < nl; ++i) pk.add ((double) proc.looper.takePeak (i)); auto* o = new juce::DynamicObject(); o->setProperty ("p", pk); float fe = 0, fr = 0, fc = 0; proc.looper.takeFxPeaks (fe, fr, fc); juce::Array<juce::var> fxp; fxp.add ((double) fe); fxp.add ((double) fr); fxp.add ((double) fc); o->setProperty ("fx", fxp); web->emitEventIfBrowserIsVisible ("loopMeters", juce::var (o)); } }
        const double sp = proc.seqPosition();
        if (sp != lastPos) { lastPos = sp; auto* o = new juce::DynamicObject(); o->setProperty ("pos", sp); o->setProperty ("abs", (juce::int64) proc.seqAbsolute()); web->emitEventIfBrowserIsVisible ("seqpos", juce::var (o)); }
        { const int sr2 = proc.takeSeqRec(); if (sr2 >= 0) { auto* o = new juce::DynamicObject(); o->setProperty ("go", sr2 == 1); web->emitEventIfBrowserIsVisible ("seqrec", juce::var (o)); } }
        { const int sk = proc.takeSongSlot(); if (sk >= 0) { auto* o = new juce::DynamicObject(); o->setProperty ("k", sk); web->emitEventIfBrowserIsVisible ("songslot", juce::var (o)); } }
        { const uint64_t lo = proc.seqLit (0), hi = proc.seqLit (1);
          if (lo != lastLitLo || hi != lastLitHi)
          {
              lastLitLo = lo; lastLitHi = hi;
              juce::Array<juce::var> ns; for (int k = 0; k < 128; ++k) if ((k < 64 ? lo : hi) >> (k & 63) & 1) ns.add (k);
              auto* o = new juce::DynamicObject(); o->setProperty ("notes", ns); web->emitEventIfBrowserIsVisible ("seqnotes", juce::var (o)); } }
        { const uint64_t lo = proc.played (0), hi = proc.played (1);      // DAW / keyboard notes: the page lights the keys and names the chord (owner 11 Dec: CHORD showed nothing)
          if (lo != lastPlLo || hi != lastPlHi)
          {
              lastPlLo = lo; lastPlHi = hi;
              juce::Array<juce::var> ns; for (int k = 0; k < 128; ++k) if ((k < 64 ? lo : hi) >> (k & 63) & 1) ns.add (k);
              auto* o = new juce::DynamicObject(); o->setProperty ("notes", ns); web->emitEventIfBrowserIsVisible ("played", juce::var (o)); } }
        { auto* o = new juce::DynamicObject(); o->setProperty ("l", (double) proc.takePeak (0)); o->setProperty ("r", (double) proc.takePeak (1)); o->setProperty ("bpm", proc.manualBpm.load()); o->setProperty ("host", proc.hostLock.load()); o->setProperty ("song", (double) proc.looper.songPos.load()); o->setProperty ("m", (double) proc.looper.mst.peak.exchange (0.0f)); web->emitEventIfBrowserIsVisible ("level", juce::var (o)); }
        { juce::Array<juce::var> wv; const int w = proc.scopePos.load();      // SCOPE: the newest samples as bytes (128 = silence), the form the page's scope draws
          for (int k = 0; k < proc.scopeLen; ++k) wv.add (juce::jlimit (0, 255, juce::roundToInt (128.0f + 128.0f * proc.scope[(w + k) % proc.scopeLen].load())));
          auto* o = new juce::DynamicObject(); o->setProperty ("w", wv); web->emitEventIfBrowserIsVisible ("scope", juce::var (o)); }
        if (! onMobile && showBar.isVisible() != barHidden()) resized();      // a song was reopened with the window already up
        if (seenVer != proc.patternVersion()) { seenVer = proc.patternVersion(); pushPattern(); pushInScale(); }   // a patch file was imported or the state restored
    }

    DubChordsProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
   #if JUCE_IN_APP_PURCHASES
    TipJar tips;      // after web: destroyed first, so no tip reply reaches a page that is gone
   #endif
   #if JUCE_IOS
    std::unique_ptr<DubHaptics> haptics;      // HAPTIC button (iPhone app)
   #endif
    juce::GenericAudioProcessorEditor generic;
    juce::TextButton imp, exp, mode;
    juce::Label status;
    juce::TextButton check { "Check for updates" }, hideBar, showBar;
    juce::ToggleButton autoChk { "Auto" };      // check for updates when the window opens (one public line from the site, nothing sent about the user)
    static juce::PropertiesFile* settingsFile()
    {
        static juce::ApplicationProperties props; static bool init = false;
        if (! init) { juce::PropertiesFile::Options o; o.applicationName = "Dub Chords 106"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support"; props.setStorageParameters (o); init = true; }
        return props.getUserSettings();
    }
    static bool autoCheckOn() { auto* f = settingsFile(); return f == nullptr || f->getBoolValue ("autoUpdateCheck", true); }
    juce::HyperlinkButton update;      // hidden until the site says a newer version exists
    std::unique_ptr<juce::FileChooser> chooser;
    void pickText()
    {
        chooser = std::make_unique<juce::FileChooser> ("Open a Dub Chords file", juce::File(), "*.dub;*.json");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            juce::MemoryBlock bytes;   // empty = cancelled or unreadable: the page still resumes its sound
            const auto u = fc.getURLResult();
            if (! u.isEmpty())
                if (auto in = u.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)))
                    in->readIntoMemoryBlock (bytes);
            sendText (bytes.getData(), bytes.getSize());
        });
    }
    // base64, not plain text: emitEvent's escaping (String::replace per quote/backslash) is quadratic and hung on an 11 MB project
    void sendText (const void* d, size_t n) { if (web) { auto* o = new juce::DynamicObject(); o->setProperty ("b64", juce::Base64::toBase64 (d, n)); web->emitEventIfBrowserIsVisible ("pickedText", juce::var (o)); } }
    void openPending()      // a double-clicked .dub (dubOpenFile), once the page is up; loops you have now are only replaced after a yes
    {
        const juce::File f (std::exchange (dubPending(), {}));
        juce::MemoryBlock bytes; if (! f.loadFileAsData (bytes)) { status.setText ("Could not read " + f.getFileName(), juce::dontSendNotification); return; }
        if (proc.looper.numLayers() == 0) { sendText (bytes.getData(), bytes.getSize()); return; }
        juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, "Open " + f.getFileName() + "?", "It replaces your song and the loops you have now. Save them first if you want to keep them.", "Open", "Cancel", this),
            [safe = juce::Component::SafePointer<DubChordsEditor> (this), bytes] (int ok) { if (ok == 1 && safe != nullptr) safe->sendText (bytes.getData(), bytes.getSize()); });
    }
    int upTicks = -1;      // timer ticks since the page came up
    juce::ScopedMessageBox shareBox;      // the open share sheet (iOS)
    std::map<juce::String, float> sent;
    bool showGeneric = false;
    int midiVer = -1;
    int seenVer = 0; double lastPos = -2.0; uint64_t lastLitLo = 0, lastLitHi = 0, lastPlLo = 0, lastPlHi = 0;
    int lastLoop[5] = { -1, -1, -1, -1, -1 }; float lastLoopPos = -1.0f, lastPh = -2.0f; std::vector<const void*> waveKey;
};
