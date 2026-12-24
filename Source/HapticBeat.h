#pragma once
// HAPTIC (iPhone app): the audio thread notes when the next beat (BEAT) or kick drum (KICK) will be heard; Source/Haptics.mm taps the phone then.
#include <algorithm>
#include <atomic>
#include <cmath>

struct HapticBeat
{
    enum { off, beat, kick };
    std::atomic<int> mode { off };           // the page's HAPTIC button
    std::atomic<double> dueMs { 0.0 };       // when to tap (same clock as the nowMs passed in)
    std::atomic<unsigned> count { 0 };       // goes up once per tap

    // audio thread: a block of n samples starting at beat ppq, pps beats per sample
    void block (double ppq, double pps, int n, double sr, double nowMs)
    {
        const double k = std::ceil (ppq - 1e-9);
        if (k >= ppq + n * pps - 1e-9) return;      // no quarter note in this block
        at (std::max (0.0, (k - ppq) / pps), n, sr, nowMs);
    }
    void at (double offset, int n, double sr, double nowMs)      // a tap for the sound at this sample of the block
    {
        dueMs.store (nowMs + (offset + n) / sr * 1000.0, std::memory_order_relaxed);      // + one buffer: what is rendered now is heard a buffer later
        count.fetch_add (1, std::memory_order_release);
    }
};
