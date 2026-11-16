#pragma once

#include <atomic>
#include <chrono>

#include "Gear/Core/Types.h"

namespace LyN::Sound {

// ZD_AUDIO_STATS=1 (off by default): how the mixer's render callback is doing, for a check of crackle on
// the player's own machine. The callback costs `render`'s time against the time its block lasts (frames /
// rate: the budget before CoreAudio runs dry); a callback over the whole budget is a dropout. The numbers
// are kept with atomics by the audio thread, and printed from the game thread's calls (every
// ZD_AUDIO_STATS seconds when the value is more than 1, else every 10) and when the mixer ends:
//   ZD_AUDIO_STATS callbacks N, max X ms (of Y ms), max lock wait Z us, over half the budget K, over it J
// Nothing here is the game's: the mixer's output doesn't depend on it.
class MixerStats {
public:
    using Clock = std::chrono::steady_clock;

    MixerStats();
    ~MixerStats();

    bool enabled() const { return enabled_; }

    // Audio thread: one finished callback
    void record(u32 frames, u32 outputRate, Clock::duration duration, Clock::duration lockWait);

    // Game thread: prints (and restarts the maxima) when the period has passed
    void report(bool final = false);

private:
    bool enabled_ = false;
    Clock::duration period_ = std::chrono::seconds(10);
    Clock::time_point lastReport_;
    std::atomic<u64> callbacks_{0};
    std::atomic<i64> maxNs_{0};
    std::atomic<i64> maxLockNs_{0};
    std::atomic<i64> budgetNs_{0};  // the block of the longest callback
    std::atomic<u64> overHalf_{0};
    std::atomic<u64> overBudget_{0};
    u64 totalCallbacks_ = 0;        // the periods before this one (game thread)
    i64 totalMaxNs_ = 0;
    i64 totalMaxLockNs_ = 0;
    u64 totalOverHalf_ = 0;
    u64 totalOverBudget_ = 0;
};

}  // namespace LyN::Sound
