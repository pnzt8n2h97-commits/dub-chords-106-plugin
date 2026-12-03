#pragma once
// "Update available": the editor reads one line ("0.2.0") from the site once per window open, off the audio thread; no internet = nothing shown.
#include <juce_core/juce_core.h>

namespace UpdateCheck
{
    inline const char* versionUrl  = "https://dubchords106.com/plugin-version.txt";
    inline const char* downloadUrl = "https://dubchords106.com/beta";

    // true when remote "a.b.c" is newer than local; junk (a 404 page, empty text) is never newer
    inline bool isNewer (const juce::String& remote, const juce::String& local)
    {
        const auto r = juce::StringArray::fromTokens (remote.trim(), ".", {}), l = juce::StringArray::fromTokens (local.trim(), ".", {});
        if (r.isEmpty() || ! r.joinIntoString ("").containsOnly ("0123456789")) return false;
        for (int i = 0; i < juce::jmax (r.size(), l.size()); ++i)
        {
            const int a = r[i].getIntValue(), b = l[i].getIntValue();
            if (a != b) return a > b;
        }
        return false;
    }
}
