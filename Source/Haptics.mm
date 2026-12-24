#import <UIKit/UIKit.h>
#include "Haptics.h"

DubHaptics::DubHaptics (HapticBeat& b) : beat (b)
{
}

DubHaptics::~DubHaptics()
{
    setMode (HapticBeat::off);
}

bool DubHaptics::available()
{
    return [[UIDevice currentDevice] userInterfaceIdiom] == UIUserInterfaceIdiomPhone;
}

void DubHaptics::setMode (int mode)
{
    beat.mode.store (mode); stopTimer();
    [(UIImpactFeedbackGenerator*) generator release]; generator = nullptr;      // a tap still queued on the main thread holds its own reference
    if (mode == HapticBeat::off) return;
    generator = [[UIImpactFeedbackGenerator alloc] initWithStyle: mode == HapticBeat::kick ? UIImpactFeedbackStyleHeavy : UIImpactFeedbackStyleLight];
    seen = beat.count.load();      // no tap from before the button was pressed
    [(UIImpactFeedbackGenerator*) generator prepare];
    startTimer (2);
}

void DubHaptics::hiResTimerCallback()
{
    const unsigned c = beat.count.load (std::memory_order_acquire);
    if (c == seen || juce::Time::getMillisecondCounterHiRes() < beat.dueMs.load (std::memory_order_relaxed)) return;
    seen = c;
    UIImpactFeedbackGenerator* g = (UIImpactFeedbackGenerator*) generator;
    dispatch_async (dispatch_get_main_queue(), ^{ [g impactOccurred]; [g prepare]; });
}
