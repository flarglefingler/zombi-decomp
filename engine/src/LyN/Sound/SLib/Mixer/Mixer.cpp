#include "Sound/SLib/Mixer/Mixer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string_view>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

// The audio mixer's own parts (Mixer.h): the interpolation kernels and the ZD_AUDIO_STATS report. The command list
// has no code of its own (it is all inline in the header).
//   MixerKernel / mixerKernelForStep   the windowed-sinc table, built once for every cutoff a pitch change can pick.
//   MixerStats                         the render callback's timing (ZD_AUDIO_STATS), printed from the game thread.
// Was: kernel.cpp (MixerKernel, mixerKernelForStep), stats.cpp (MixerStats).
// Docs: docs/engine.md (Profiling and loading: ZD_AUDIO_STATS), docs/performance_report.md (the audio thread).

namespace LyN::Sound {

namespace {

// The Blackman window's three terms: w(t) = 0.42 + 0.5 cos(pi t) + 0.08 cos(2 pi t)
constexpr f64 kBlackmanConstant = 0.42;
constexpr f64 kBlackmanFirstCosine = 0.5;
constexpr f64 kBlackmanSecondCosine = 0.08;

// Below this the sinc's argument counts as zero (sinc(0) is 1)
constexpr f64 kSincZeroLimit = 1e-9;

}  // namespace

MixerKernel::MixerKernel(f32 cutoffFraction) : cutoff(cutoffFraction), rows(size_t(kPhases + 1) * kTaps) {
    for (int phase = 0; phase <= kPhases; phase++) {
        const f64 frac = f64(phase) / kPhases;
        f64 sum = 0;
        f32* row = &rows[size_t(phase) * kTaps];

        for (int k = 0; k < kTaps; k++) {
            const f64 x = f64(k - (kHalfTaps - 1)) - frac;  // distance from the output point
            const f64 t = x / kHalfTaps;
            f64 tap = 0;

            if (std::fabs(t) < 1) {
                const f64 argument = M_PI * x * cutoffFraction;
                const f64 sinc = std::fabs(argument) < kSincZeroLimit ? 1.0 : std::sin(argument) / argument;
                const f64 window = kBlackmanConstant + kBlackmanFirstCosine * std::cos(M_PI * t) +
                                   kBlackmanSecondCosine * std::cos(2 * M_PI * t);

                tap = cutoffFraction * sinc * window;
            }

            row[k] = f32(tap);
            sum += tap;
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
    if (step > 1) cutoff = std::max(1.0f / kCutoffSteps, std::floor(f32(kCutoffSteps / step)) / kCutoffSteps);
    const int n = std::clamp(int(cutoff * kCutoffSteps + 0.5f), 1, kCutoffSteps);

    return *kernels()[size_t(n - 1)];
}

namespace {

constexpr f64 kNanosecondsPerSecond = 1e9;
constexpr f64 kNanosecondsPerMillisecond = 1e6;
constexpr f64 kNanosecondsPerMicrosecond = 1e3;

// Raises `maximum` to `value` (the audio thread is the only writer)
void raise(std::atomic<i64>& maximum, i64 value) {
    if (value > maximum.load(std::memory_order_relaxed)) maximum.store(value, std::memory_order_relaxed);
}

double toMilliseconds(i64 nanoseconds) { return double(nanoseconds) / kNanosecondsPerMillisecond; }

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
    const i64 nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
    const i64 lockNanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(lockWait).count();
    const i64 budget = outputRate ? i64(kNanosecondsPerSecond * double(frames) / double(outputRate)) : 0;

    callbacks_.fetch_add(1, std::memory_order_relaxed);
    if (nanoseconds > maxNs_.load(std::memory_order_relaxed)) {
        maxNs_.store(nanoseconds, std::memory_order_relaxed);
        budgetNs_.store(budget, std::memory_order_relaxed);
    }

    raise(maxLockNs_, lockNanoseconds);
    if (budget > 0 && nanoseconds * 2 > budget) overHalf_.fetch_add(1, std::memory_order_relaxed);
    if (budget > 0 && nanoseconds > budget) overBudget_.fetch_add(1, std::memory_order_relaxed);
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
        Gear::trace(
            Gear::Channel::AudioStats,
            "ZD_AUDIO_STATS callbacks %llu, max %.3f ms (of %.3f ms), max lock wait %.1f us, over half the budget "
            "%llu, over it %llu\n",
            (unsigned long long)callbacks, toMilliseconds(maxNs), toMilliseconds(budgetNs),
            double(maxLockNs) / kNanosecondsPerMicrosecond, (unsigned long long)overHalf,
            (unsigned long long)overBudget);

        return;
    }

    Gear::trace(Gear::Channel::AudioStats,
                "ZD_AUDIO_STATS total: callbacks %llu, max %.3f ms, max lock wait %.1f us, over half the budget %llu, "
                "over it %llu\n",
                (unsigned long long)totalCallbacks_, toMilliseconds(totalMaxNs_),
                double(totalMaxLockNs_) / kNanosecondsPerMicrosecond, (unsigned long long)totalOverHalf_,
                (unsigned long long)totalOverBudget_);
}

}  // namespace LyN::Sound
