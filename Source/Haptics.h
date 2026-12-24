#pragma once
// iPhone only (built for iOS, see CMakeLists.txt): taps the Taptic Engine at the times in HapticBeat (a beat light, a kick stronger).
#include <juce_events/juce_events.h>
#include "HapticBeat.h"

class DubHaptics : private juce::HighResolutionTimer
{
public:
    explicit DubHaptics (HapticBeat& b);
    ~DubHaptics() override;

    static bool available();      // an iPhone: iPads have no Taptic Engine
    void setMode (int mode);

private:
    void hiResTimerCallback() override;

    HapticBeat& beat;
    void* generator = nullptr;      // UIImpactFeedbackGenerator
    unsigned seen = 0;
};
