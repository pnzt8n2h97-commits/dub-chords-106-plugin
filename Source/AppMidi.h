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

    AppMidi() { collector.reset (44100.0); startTimer (1000); timerCallback(); }
    ~AppMidi() override
    {
        stopTimer();
        std::vector<std::unique_ptr<juce::MidiInput>> gone;
        { const juce::ScopedLock l (lock); gone.swap (ins); }      // closed outside the lock: a callback may be waiting on it
    }

    void select (const juce::String& name, int ch) { const juce::ScopedLock l (lock); want = name; chan = juce::jlimit (0, 16, ch); }
    int version() const { return ver.load(); }
    juce::StringArray names() { const juce::ScopedLock l (lock); juce::StringArray s; for (auto& i : ins) s.addIfNotAlreadyThere (i->getName()); return s; }
    std::vector<std::pair<juce::String, juce::MidiMessage>> take() { const juce::ScopedLock l (lock); std::vector<std::pair<juce::String, juce::MidiMessage>> v; v.swap (copy); return v; }

    // does this message reach the engine? notes, controllers, bend, pressure from the chosen input and channel (not clock / SysEx: the page handles those)
    static bool forEngine (const juce::MidiMessage& m, const juce::String& src, const juce::String& want, int chan)
    {
        if (m.isSysEx() || m.getRawDataSize() < 2 || m.getRawData()[0] >= 0xF0) return false;
        if (want.isNotEmpty() && src != want) return false;
        return chan == 0 || m.getChannel() == chan;
    }

private:
    void timerCallback() override      // plugged in / unplugged / newly paired: open the new inputs, drop the gone ones
    {
        const auto avail = juce::MidiInput::getAvailableDevices();
        if (avail == last) return;
        last = avail;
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
            play = forEngine (m, name, want, chan);
            if (copy.size() < 4000) copy.emplace_back (name, m);      // the page reads it 30 times a second
        }
        if (play) collector.addMessageToQueue (m);
    }

    juce::CriticalSection lock;
    std::vector<std::unique_ptr<juce::MidiInput>> ins;
    std::vector<std::pair<juce::String, juce::MidiMessage>> copy;
    juce::Array<juce::MidiDeviceInfo> last;
    juce::String want; int chan = 0;
    std::atomic<int> ver { 0 };
};
