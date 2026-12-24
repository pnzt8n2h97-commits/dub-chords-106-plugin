#import <UIKit/UIKit.h>
#include "Haptics.h"

DubHaptics::DubHaptics (HapticBeat& b) : beat (b)
{
    generator = [[UIImpactFeedbackGenerator alloc] initWithStyle: UIImpactFeedbackStyleLight];
}

DubHaptics::~DubHaptics()
{
    setOn (false);
   #if ! __has_feature(objc_arc)
    [(UIImpactFeedbackGenerator*) generator release];      // a tap still queued on the main thread holds its own reference
   #endif
}

bool DubHaptics::available()
{
    return [[UIDevice currentDevice] userInterfaceIdiom] == UIUserInterfaceIdiomPhone;
}

void DubHaptics::setOn (bool on)
{
    beat.on.store (on);
    if (! on) { stopTimer(); return; }
    seen = beat.count.load();      // no tap for a beat from before the button was pressed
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
