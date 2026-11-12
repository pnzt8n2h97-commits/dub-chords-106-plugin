#pragma once
// Editor: the web UI in a WebView (UI/index.html, embedded) with the generic parameter list as a fallback, plus Import / Export of
// the web app's patch file. The page talks to the plugin through events: 'ready' (page -> plugin, asks for all values),
// 'setParam' {id, norm} (page -> plugin), 'param' {id, norm, text} (plugin -> page, sent for every parameter that changed).
#include "PluginProcessor.h"
#include <DubUIData.h>

class DubChordsEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DubChordsEditor (DubChordsProcessor& p) : juce::AudioProcessorEditor (p), proc (p), generic (p)
    {
        using Opt = juce::WebBrowserComponent::Options;
        web = std::make_unique<juce::WebBrowserComponent> (Opt{}
            .withNativeIntegrationEnabled()
            .withKeepPageLoadedWhenBrowserIsHidden()
            .withResourceProvider ([] (const juce::String& url) { return resource (url); })
            .withEventListener ("ready", [this] (juce::var)
            {
                sent.clear(); pushChanged();
                if (proc.patchGroove.isNotEmpty() || proc.patchSeq.isNotEmpty()) pushPattern();
                seenVer = proc.patternVersion();
                web->emitEventIfBrowserIsVisible ("initDone", juce::var (new juce::DynamicObject()));
            })
            .withEventListener ("note", [this] (juce::var v)
            {
                const int n = juce::jlimit (0, 127, (int) v.getProperty ("note", 60));
                sendMidi (v.getProperty ("on", false) ? juce::MidiMessage::noteOn (1, n, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, n));
            })
            .withEventListener ("cc", [this] (juce::var v)
                { sendMidi (juce::MidiMessage::controllerEvent (1, (int) v.getProperty ("cc", 0), (int) v.getProperty ("val", 0))); })
            .withEventListener ("bend", [this] (juce::var v)
                { sendMidi (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + (int) std::lround ((double) v.getProperty ("v", 0.0) * 8191)))); })
            .withEventListener ("pattern", [this] (juce::var v)
            {
                proc.setPatternsFromUi (v.getProperty ("groove", {}).toString(), v.getProperty ("seq", {}).toString());
                seenVer = proc.patternVersion();
            })
            .withEventListener ("setParam", [this] (juce::var v)
            {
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
        imp.setButtonText ("Import patch (.json)"); exp.setButtonText ("Export patch (.json)"); mode.setButtonText ("Generic view");
        status.setJustificationType (juce::Justification::centredLeft);
        mode.onClick = [this] { showGeneric = ! showGeneric; web->setVisible (! showGeneric); generic.setVisible (showGeneric);
                                mode.setButtonText (showGeneric ? "Web view" : "Generic view"); };
        imp.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Import a Dub Chords patch", juce::File(), "*.json");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                if (! fc.getResult().existsAsFile()) return;
                const auto name = proc.importPatchJson (fc.getResult().loadFileAsString());
                status.setText (name.isEmpty() ? "Could not read that file" : "Loaded: " + name, juce::dontSendNotification);
            });
        };
        exp.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Export patch", juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("dub-chords-patch.json"), "*.json");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult(); if (f == juce::File()) return;
                const bool ok = f.replaceWithText (proc.exportPatchJson (f.getFileNameWithoutExtension()));
                status.setText (ok ? "Saved " + f.getFileName() : "Could not save", juce::dontSendNotification);
            });
        };
        web->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
        setResizable (true, true);
        setSize (1100, 780);
        startTimerHz (30);
    }
    ~DubChordsEditor() override { stopTimer(); }

    void resized() override
    {
        auto r = getLocalBounds(); auto top = r.removeFromTop (32).reduced (4);
        imp.setBounds (top.removeFromLeft (150)); top.removeFromLeft (6); exp.setBounds (top.removeFromLeft (150)); top.removeFromLeft (6);
        mode.setBounds (top.removeFromLeft (110)); top.removeFromLeft (8); status.setBounds (top);
        web->setBounds (r); generic.setBounds (r);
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
    void sendMidi (juce::MidiMessage m)
    {
        proc.queueUiMidi (m);
    }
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
        pushChanged();
        const double sp = proc.seqPosition();
        if (sp != lastPos) { lastPos = sp; auto* o = new juce::DynamicObject(); o->setProperty ("pos", sp); o->setProperty ("abs", (juce::int64) proc.seqAbsolute()); web->emitEventIfBrowserIsVisible ("seqpos", juce::var (o)); }
        if (seenVer != proc.patternVersion()) { seenVer = proc.patternVersion(); pushPattern(); }   // a patch file was imported or the state restored
    }

    DubChordsProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    juce::GenericAudioProcessorEditor generic;
    juce::TextButton imp, exp, mode;
    juce::Label status;
    std::unique_ptr<juce::FileChooser> chooser;
    std::map<juce::String, float> sent;
    bool showGeneric = false;
    int seenVer = 0; double lastPos = -2.0;
};
