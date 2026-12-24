#pragma once
// iPhone only (built for iOS, see CMakeLists.txt): taps the Taptic Engine at the times in HapticBeat.
#include <juce_events/juce_events.h>
#include "HapticBeat.h"

class DubHaptics : private juce::HighResolutionTimer
{
public:
    explicit DubHaptics (HapticBeat& b);
    ~DubHaptics() override;

    static bool available();      // an iPhone: iPads have no Taptic Engine
    void setOn (bool on);

private:
    void hiResTimerCallback() override;

    HapticBeat& beat;
    void* generator = nullptr;      // UIImpactFeedbackGenerator
    unsigned seen = 0;
};
