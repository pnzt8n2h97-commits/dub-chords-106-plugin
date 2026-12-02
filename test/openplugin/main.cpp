// OpenPlugin: opens any Mac AU (.component) or VST3 (.vst3) in a window with sound (default output) and every MIDI keyboard,
// so a build can be seen and played without a DAW. Usage: open OpenPlugin.app --args "<plugin path>"  (no path: a file dialog)
#include <juce_audio_utils/juce_audio_utils.h>
using namespace juce;

class OpenPluginApp : public JUCEApplication
{
public:
    const String getApplicationName() override    { return "OpenPlugin"; }
    const String getApplicationVersion() override { return "1.0"; }
    bool moreThanOneInstanceAllowed() override    { return true; }

    void initialise (const String&) override
    {
        addDefaultFormatsToManager (formats);
        const auto err = devices.initialiseWithDefaultDevices (0, 2);
        if (err.isNotEmpty()) { fail ("No audio output: " + err); return; }
        for (auto& d : MidiInput::getAvailableDevices()) { devices.setMidiInputDeviceEnabled (d.identifier, true); devices.addMidiInputDeviceCallback (d.identifier, &player); }
        devices.addAudioCallback (&player);

        for (auto& a : getCommandLineParameterArray())          // macOS may add its own -psn_... argument
            if (! a.startsWith ("-") && File (a).exists()) { load (File (a)); return; }
        chooser = std::make_unique<FileChooser> ("Open a plugin (.component or .vst3)", File ("~/Library/Audio/Plug-Ins"), "*.component;*.vst3");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories,
                              [this] (const FileChooser& fc) { if (fc.getResult().exists()) load (fc.getResult()); else quit(); });
    }

    void shutdown() override
    {
        window.reset();                         // the editor goes before the plugin
        player.setProcessor (nullptr);
        devices.removeAudioCallback (&player);
        for (auto& d : MidiInput::getAvailableDevices()) devices.removeMidiInputDeviceCallback (d.identifier, &player);
        plugin.reset();
    }
    void systemRequestedQuit() override { quit(); }

private:
    struct Window : DocumentWindow
    {
        Window (const String& name, AudioProcessorEditor* ed) : DocumentWindow (name, Colours::black, DocumentWindow::closeButton | DocumentWindow::minimiseButton)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (ed, true);
            setResizable (ed->isResizable(), false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { JUCEApplication::quit(); }
    };

    void fail (const String& msg)
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "OpenPlugin", msg, "Quit", nullptr,
                                          ModalCallbackFunction::create ([] (int) { JUCEApplication::quit(); }));
    }

    void load (const File& f)
    {
        OwnedArray<PluginDescription> found;
        for (auto* fmt : formats.getFormats())
            if (fmt->fileMightContainThisPluginType (f.getFullPathName())) fmt->findAllTypesForFile (found, f.getFullPathName());
        if (found.isEmpty()) { fail ("No AU or VST3 plugin found in\n" + f.getFullPathName()); return; }

        auto* setup = devices.getCurrentAudioDevice();
        String err;
        plugin = formats.createPluginInstance (*found[0], setup->getCurrentSampleRate(), setup->getCurrentBufferSizeSamples(), err);
        if (! plugin) { fail ("Could not load " + f.getFileName() + ":\n" + err); return; }
        player.setProcessor (plugin.get());

        auto* ed = plugin->createEditorIfNeeded();
        if (ed == nullptr) ed = new GenericAudioProcessorEditor (*plugin);
        window = std::make_unique<Window> (found[0]->name + " (" + found[0]->pluginFormatName + ") - " + f.getFileName(), ed);
    }

    AudioPluginFormatManager formats;
    AudioDeviceManager devices;
    AudioProcessorPlayer player;
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<Window> window;
    std::unique_ptr<FileChooser> chooser;
};

START_JUCE_APPLICATION (OpenPluginApp)
