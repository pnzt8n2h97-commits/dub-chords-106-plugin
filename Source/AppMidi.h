#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <vector>

// iPhone / iPad app on its own (5 Dec 2026, owner: "we made the app so people can use their keyboard"). iOS web views have no Web MIDI, so the website's
// MIDI section cannot open the keyboards itself. This opens every MIDI input (USB, or Bluetooth once paired with CONNECT BLUETOOTH), plays the notes on the
// engine directly (no trip through the page, so no extra delay) and keeps a copy of every message for the page: input list, lit keys, MIDI Learn, templates.
// The page picks the input (by name, "" = all) and the channel (0 = omni), like the website.
struct AppMidi : private juce::Timer, private juce::MidiInputCallback
{
    juce::MidiMessageCollector collector;      // audio thread reads it each block

    // engineNotes: the app plays the keyboards itself; in a DAW the host already sends them (playing them too = every note twice), so the plugin
    // keeps the devices only for the page: Juno-106 / DeepMind SysEx, MIDI Learn, lit keys, MIDI out + clock (owner 11 Dec).
    // openNow false = wait for open() (Windows plugin: Windows lets one program hold a MIDI device, so we open only after ENABLE MIDI).
    AppMidi (bool engineNotes_ = true, bool openNow = true) : engineNotes (engineNotes_) { collector.reset (44100.0); if (openNow) open(); }
    void open() { if (isTimerRunning()) return; startTimer (1000); timerCallback(); }
    bool isOpen() const { return isTimerRunning(); }
    ~AppMidi() override
    {
        stopTimer();
        std::vector<std::unique_ptr<juce::MidiInput>> gone;
        { const juce::ScopedLock l (lock); gone.swap (ins); }      // closed outside the lock: a callback may be waiting on it
    }

    void select (const juce::String& name, int ch) { const juce::ScopedLock l (lock); want = name; chan = juce::jlimit (0, 16, ch); }
    int version() const { return ver.load(); }
    // MIDI out (note + clock) to the device the page picked: built on the audio thread, sent with timestamps by JUCE's output thread
    void outCfg (const juce::String& n, int ch, bool clk, bool one) { const juce::ScopedLock l (lock); outName = n; outChan = juce::jlimit (0, 15, ch); clock = clk; rootOnly = one; }
    bool outWanted (int& ch, bool& clk, bool& one) { const juce::ScopedTryLock l (lock); if (! l.isLocked() || outName.isEmpty()) return false; ch = outChan; clk = clock; one = rootOnly; return true; }
    void sendOut (const juce::MidiBuffer& b, double sr) { const juce::ScopedTryLock l (lock); if (! l.isLocked()) return; for (auto& o : outs) if (o->getName() == outName) { o->sendBlockOfMessages (b, juce::Time::getMillisecondCounterHiRes() + 1.0, sr); return; } }
    static bool pageOnly (const juce::String& src) { return src.containsIgnoreCase ("vci") && src.contains ("400"); }      // Vestax VCI-400: the page's own setup plays its pads and lights them
    juce::StringArray outNames() { const juce::ScopedLock l (lock); juce::StringArray s; for (auto& o : outs) s.addIfNotAlreadyThere (o->getName()); return s; }
    void send (const juce::String& name, const juce::MidiMessage& m) { const juce::ScopedLock l (lock); for (auto& o : outs) if (o->getName() == name) o->sendMessageNow (m); }
    juce::StringArray names() { const juce::ScopedLock l (lock); juce::StringArray s; for (auto& i : ins) s.addIfNotAlreadyThere (i->getName()); return s; }
    std::vector<std::pair<juce::String, juce::MidiMessage>> take() { const juce::ScopedLock l (lock); std::vector<std::pair<juce::String, juce::MidiMessage>> v; v.swap (copy); return v; }

    // does this message reach the engine? notes, controllers, bend, pressure from the chosen input and channel (not clock / SysEx: the page handles those)
    static bool forEngine (const juce::MidiMessage& m, const juce::String& src, const juce::String& want, int chan)
    {
        if (m.isSysEx() || m.getRawDataSize() < 2 || m.getRawData()[0] >= 0xF0) return false;
        if (pageOnly (src)) return false;
        if (want.isNotEmpty() && src != want) return false;
        return chan == 0 || m.getChannel() == chan;
    }

private:
    void timerCallback() override      // plugged in / unplugged / newly paired: open the new inputs, drop the gone ones
    {
        const auto avail = juce::MidiInput::getAvailableDevices(), oav = juce::MidiOutput::getAvailableDevices();
        if (avail == last && oav == lastOut) return;
        last = avail; lastOut = oav;
        {      // every output: controller lights and hellos (VCI-400, Impulse, Launchkey, nanoKONTROL), Juno-106 / DeepMind SysEx
            std::vector<std::unique_ptr<juce::MidiOutput>> keep;
            for (auto& d : oav) if (auto o = juce::MidiOutput::openDevice (d.identifier)) keep.push_back (std::move (o));
            const juce::ScopedLock l (lock); outs.swap (keep);
        }
        std::vector<std::unique_ptr<juce::MidiInput>> gone;
        {
            const juce::ScopedLock l (lock);
            for (auto it = ins.begin(); it != ins.end();)
                if (! avail.contains ((*it)->getDeviceInfo())) { gone.push_back (std::move (*it)); it = ins.erase (it); } else ++it;
        }
        for (auto& d : avail)
        {
            bool have = false;
            { const juce::ScopedLock l (lock); for (auto& i : ins) if (i->getIdentifier() == d.identifier) have = true; }
            if (have) continue;
            if (auto in = juce::MidiInput::openDevice (d.identifier, this)) { in->start(); const juce::ScopedLock l (lock); ins.push_back (std::move (in)); }
        }
        ++ver;
    }

    void handleIncomingMidiMessage (juce::MidiInput* src, const juce::MidiMessage& m) override
    {
        if (m.isActiveSense()) return;
        const juce::String name = src != nullptr ? src->getName() : juce::String();
        bool play;
        {
            const juce::ScopedLock l (lock);
            play = engineNotes && forEngine (m, name, want, chan);
            if (copy.size() < 4000) copy.emplace_back (name, m);      // the page reads it 30 times a second
        }
        if (play) collector.addMessageToQueue (m);
    }

    juce::CriticalSection lock;
    std::vector<std::unique_ptr<juce::MidiInput>> ins;
    std::vector<std::unique_ptr<juce::MidiOutput>> outs;
    std::vector<std::pair<juce::String, juce::MidiMessage>> copy;
    juce::Array<juce::MidiDeviceInfo> last, lastOut;
    juce::String want; int chan = 0;
    juce::String outName; int outChan = 0; bool clock = false, rootOnly = false;
    std::atomic<int> ver { 0 };
    const bool engineNotes;
};
