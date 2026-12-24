#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
// iCloud Drive sync of saved sounds (24 Dec 2026). The page decides what to merge (index.html, "iCloud"); this only moves files:
//   <iCloud Drive>/Dub Chords/            songs (SAVE FILE and SONGS start here)
//   <iCloud Drive>/Dub Chords/Saved sounds/sounds-<device>.json      one file per device; a device writes only its own
// Mac: the iCloud Drive folder itself. Windows: Apple's "iCloud for Windows" folder. iPhone / iPad: a folder the person chooses once (a saved permission, "bookmark"). Not on Linux / Android.
// Runs on its own thread: reading a file that is still in the cloud waits for the download.
#if JUCE_MAC || JUCE_IOS || JUCE_WINDOWS
 #define DUB_CLOUD 1
#else
 #define DUB_CLOUD 0
#endif

namespace Cloud
{
    struct Result { juce::String err; juce::StringArray texts; juce::File dir; };
    using Sent = std::map<juce::String, juce::int64>;      // files the page already has, by date

   #if JUCE_MAC || JUCE_IOS      // CloudSync.mm
    bool readFile (const juce::File&, juce::MemoryBlock&);
    bool writeFile (const juce::File&, const juce::MemoryBlock&);
    juce::File realHome();      // the person's own folder, also inside a sandboxed host
    juce::String bookmarkOf (const juce::URL&);
    struct Access { explicit Access (const juce::String& bookmark); ~Access(); juce::File dir; void* url = nullptr; };
    void fetch (const juce::File& dir);      // asks iCloud for files that are not on this device yet
   #else
    inline bool readFile (const juce::File& f, juce::MemoryBlock& b) { return f.loadFileAsData (b); }
    inline bool writeFile (const juce::File& f, const juce::MemoryBlock& b) { return f.replaceWithData (b.getData(), b.getSize()); }
    inline void fetch (const juce::File&) {}
   #endif

    inline juce::File drive()      // desktop only
    {
        const auto test = juce::SystemStats::getEnvironmentVariable ("DUB_CLOUD_ROOT", {});      // tests: a stand-in folder
        if (test.isNotEmpty()) return juce::File (test);
       #if JUCE_MAC
        return realHome().getChildFile ("Library/Mobile Documents/com~apple~CloudDocs");
       #else
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("iCloudDrive");
       #endif
    }

    inline Result syncIn (const juce::File& root, const juce::String& dev, const juce::String& text, Sent& sent)
    {
        Result r; const auto songs = root.getFileName() == "Dub Chords" ? root : root.getChildFile ("Dub Chords"), dir = songs.getChildFile ("Saved sounds");
        if (! dir.createDirectory()) { r.err = "denied"; return r; }
        r.dir = songs;
        const auto mine = dir.getChildFile ("sounds-" + juce::File::createLegalFileName (dev) + ".json");
        if (text.isNotEmpty()) { const auto u = text.toRawUTF8(); if (! writeFile (mine, juce::MemoryBlock (u, text.getNumBytesAsUTF8()))) { r.err = "denied"; return r; } }
        fetch (dir);
        auto files = dir.findChildFiles (juce::File::findFiles, false, "sounds-*.json"); files.sort();
        for (int i = 0; i < juce::jmin (50, files.size()); ++i)
        {
            const auto& f = files.getReference (i); const auto t = f.getLastModificationTime().toMilliseconds();
            if (f == mine || f.getSize() > 20 * 1024 * 1024) continue;
            const auto it = sent.find (f.getFileName()); if (it != sent.end() && it->second == t) continue;
            juce::MemoryBlock b; if (readFile (f, b) && b.getSize() > 0) { sent[f.getFileName()] = t; r.texts.add (juce::Base64::toBase64 (b.getData(), b.getSize())); }
        }
        return r;
    }

    // the folder with the songs, kept open while you hold it (iPhone / iPad: the permission ends with it)
    struct Songs
    {
       #if JUCE_IOS
        explicit Songs (const juce::String& bookmark) : a (bookmark) { if (a.dir != juce::File()) dir = a.dir.getFileName() == "Dub Chords" ? a.dir : a.dir.getChildFile ("Dub Chords"); }
        Access a;
       #else
        explicit Songs (const juce::String&) { if (drive().isDirectory()) dir = drive().getChildFile ("Dub Chords"); }
       #endif
        juce::File dir;
    };
    inline juce::String revOf (const juce::File& f)      // the mark of the last save, at the very start of an autosaved song
    {
        juce::MemoryBlock b; if (! readFile (f, b)) return "?";
        const auto head = juce::String::fromUTF8 (static_cast<const char*> (b.getData()), (int) juce::jmin (b.getSize(), (size_t) 600));
        return head.fromFirstOccurrenceOf ("\"rev\"", false, false).fromFirstOccurrenceOf ("\"", false, false).upToFirstOccurrenceOf ("\"", false, false);
    }
    // writes a song under its name; when somebody else changed that file since we last had it (base), ours goes beside it as "Name 2". Returns the name used, "" = could not write.
    inline juce::String saveSong (const juce::File& dir, const juce::String& name, const juce::String& base, const juce::MemoryBlock& text)
    {
        if (dir == juce::File() || ! dir.createDirectory()) return {};
        const auto clean = juce::File::createLegalFileName (name).trim().substring (0, 60); auto use = clean.isEmpty() ? juce::String ("Song") : clean; const auto stem = use;
        for (int k = 2; k < 1000; ++k)
        {
            const auto f = dir.getChildFile (use + ".dub"); const bool there = f.exists() || dir.getChildFile ("." + use + ".dub.icloud").exists();      // .icloud: it has to come down first (revOf waits for it)
            if (! there || (base.isNotEmpty() && revOf (f) == base)) return writeFile (f, text) ? use : juce::String();
            use = stem + " " + juce::String (k);
        }
        return {};
    }

    inline Result sync ([[maybe_unused]] const juce::String& bookmark, const juce::String& dev, const juce::String& text, Sent& sent)
    {
       #if JUCE_IOS
        Access a (bookmark); if (a.dir == juce::File()) return { "pick", {}, {} };
        return syncIn (a.dir, dev, text, sent);
       #else
        const auto root = drive();
        if (! root.isDirectory())
        {
           #if JUCE_MAC
            if (realHome() != juce::File::getSpecialLocation (juce::File::userHomeDirectory)) return { "denied", {}, {} };      // a sandboxed music program cannot look there
           #endif
            return { "off", {}, {} };
        }
        return syncIn (root, dev, text, sent);
       #endif
    }
}
