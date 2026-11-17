#include "Sound/SLib/Mixer/Mixer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <cstdlib>
#include <string_view>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

// Mixer (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   kernel.cpp                         (no class of its own)
//   stats.cpp                          (no class of its own)

namespace LyN::Sound {

MixerKernel::MixerKernel(f32 fc) : cutoff(fc), rows(size_t(kPhases + 1) * kTaps) {
    for (int p = 0; p <= kPhases; p++) {
        const f64 frac = f64(p) / kPhases;
        f64 sum = 0;
        f32* row = &rows[size_t(p) * kTaps];

        for (int k = 0; k < kTaps; k++) {
            const f64 x = f64(k - (kHalfTaps - 1)) - frac;  // distance from the output point
            const f64 t = x / kHalfTaps;
            f64 h = 0;

            if (std::fabs(t) < 1) {
                const f64 a = M_PI * x * fc;
                const f64 sinc = std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
                const f64 w = 0.42 + 0.5 * std::cos(M_PI * t) + 0.08 * std::cos(2 * M_PI * t);

                h = fc * sinc * w;
            }

            row[k] = f32(h);
            sum += h;
        }

        for (int k = 0; k < kTaps; k++) row[k] = f32(row[k] / sum);
    }
}

namespace {

constexpr int kCutoffSteps = 64;

// Kernel n (1 to 64) has the cutoff n / 64
const std::array<std::unique_ptr<MixerKernel>, kCutoffSteps>& kernels() {
    static const auto table = [] {
        std::array<std::unique_ptr<MixerKernel>, kCutoffSteps> made;
        for (int n = 1; n <= kCutoffSteps; n++)
            made[size_t(n - 1)] = std::make_unique<MixerKernel>(f32(n) / kCutoffSteps);
        return made;
    }();

    return table;
}

}  // namespace

const MixerKernel& mixerKernelForStep(f64 step) {
    // Up to the output rate the full band; above it the cutoff falls to floor(64 / step) / 64, at least 1/64
    f32 cutoff = 1.0f;
    if (step > 1) cutoff = std::max(1.0f / kCutoffSteps, std::floor(f32(64.0 / step)) / kCutoffSteps);
    const int n = std::clamp(int(cutoff * kCutoffSteps + 0.5f), 1, kCutoffSteps);

    return *kernels()[size_t(n - 1)];
}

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
