#include "Sound/SLib/Mixer/stats.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Sound {

namespace {

// Raises `maximum` to `value` (the audio thread is the only writer)
void raise(std::atomic<i64>& maximum, i64 value) {
    if (value > maximum.load(std::memory_order_relaxed)) maximum.store(value, std::memory_order_relaxed);
}

double ms(i64 ns) { return double(ns) / 1e6; }

}  // namespace

MixerStats::MixerStats() {
    const char* value = Gear::switchGet("ZD_AUDIO_STATS");
    if (!value || !*value || std::string_view(value) == "0") return;
    enabled_ = true;
    const int seconds = std::atoi(value);
    if (seconds > 1) period_ = std::chrono::seconds(seconds);
    lastReport_ = Clock::now();
}

MixerStats::~MixerStats() {
    if (enabled_) report(true);
}

void MixerStats::record(u32 frames, u32 outputRate, Clock::duration duration, Clock::duration lockWait) {
    const i64 ns = std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
    const i64 lockNs = std::chrono::duration_cast<std::chrono::nanoseconds>(lockWait).count();
    const i64 budget = outputRate ? i64(1e9 * double(frames) / double(outputRate)) : 0;

    callbacks_.fetch_add(1, std::memory_order_relaxed);
    if (ns > maxNs_.load(std::memory_order_relaxed)) {
        maxNs_.store(ns, std::memory_order_relaxed);
        budgetNs_.store(budget, std::memory_order_relaxed);
    }

    raise(maxLockNs_, lockNs);
    if (budget > 0 && ns * 2 > budget) overHalf_.fetch_add(1, std::memory_order_relaxed);
    if (budget > 0 && ns > budget) overBudget_.fetch_add(1, std::memory_order_relaxed);
}

void MixerStats::report(bool final) {
    if (!enabled_) return;
    const auto now = Clock::now();
    if (!final && now - lastReport_ < period_) return;
    lastReport_ = now;
    const u64 callbacks = callbacks_.exchange(0);
    const i64 maxNs = maxNs_.exchange(0);
    const i64 maxLockNs = maxLockNs_.exchange(0);
    const i64 budgetNs = budgetNs_.exchange(0);
    const u64 overHalf = overHalf_.exchange(0);
    const u64 overBudget = overBudget_.exchange(0);

    totalCallbacks_ += callbacks;
    totalMaxNs_ = std::max(totalMaxNs_, maxNs);
    totalMaxLockNs_ = std::max(totalMaxLockNs_, maxLockNs);
    totalOverHalf_ += overHalf;
    totalOverBudget_ += overBudget;
    if (!final) {
        if (!callbacks) return;
        LOG_INFO("ZD_AUDIO_STATS callbacks %llu, max %.3f ms (of %.3f ms), max lock wait %.1f us, over half the budget "
                 "%llu, over it %llu",
                 (unsigned long long)callbacks, ms(maxNs), ms(budgetNs), double(maxLockNs) / 1e3,
                 (unsigned long long)overHalf, (unsigned long long)overBudget);

        return;
    }

    LOG_INFO("ZD_AUDIO_STATS total: callbacks %llu, max %.3f ms, max lock wait %.1f us, over half the budget %llu, "
             "over it %llu",
             (unsigned long long)totalCallbacks_, ms(totalMaxNs_), double(totalMaxLockNs_) / 1e3,
             (unsigned long long)totalOverHalf_, (unsigned long long)totalOverBudget_);
}

}  // namespace LyN::Sound
