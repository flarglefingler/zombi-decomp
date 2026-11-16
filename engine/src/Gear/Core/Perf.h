#pragma once

// Optional live CPU timings. ZD_CPU_PROFILE=1 reports 240-frame windows without allocating in
// the frame. The slots are shared by the SDL loop, viewer, and engine update; an unprofiled run
// pays only the cached environment check at each scope.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "Gear/Logging/DebugSwitches.h"

namespace Gear::perf {

enum Slot : size_t {
    kFrame,
    kEvents,
    kDrawableWait,
    kInput,
    kUpdate,
    kObjectPass,
    kUniverse,
    kWorldObjects,
    kMotion,
    kQueries,
    kObjectEnd,
    kRenderUpdate,
    kAiSound,
    kFire,
    kSound,
    kSceneUpdate,
    kRenderEncode,
    kRenderTargets,
    kVisualCollect,
    kShadows,
    kEnvCaptures,
    kSceneEncode,
    kPostEncode,
    kFireEncode,
    kPresentCommit,
    kAudioMixer,
    kViewerSets,
    kParticles,
    kCount
};

inline constexpr std::array<const char*, kCount> names = {
    "frame",          "events",         "drawable wait",     "input",
    "update",         "object pass",    "universe",          "world objects",
    "MOTION",         "queries",        "object end",        "render update",
    "AI sound",       "FIRe",           "sound mixer",       "scene update",
    "render encode",  "render targets", "visual collect",    "shadows",
    "env captures",   "scene encode",   "post encode",       "FIRe encode",
    "present commit", "audio mixer",    "state to renderer", "particles"};

inline bool enabled() {
    static const bool on = Gear::switchGet("ZD_CPU_PROFILE") != nullptr;
    return on;
}

using Clock = std::chrono::steady_clock;
inline std::array<double, kCount> current{};
inline std::array<std::array<double, kCount>, 240> samples{};
inline size_t sampled = 0;

// Every frame since the benchmark run began (tools/perf_bench.py): kept only when asked for
inline bool keepAll = false;
inline std::vector<std::array<double, kCount>> all;

struct Scope {
    Slot slot;
    Clock::time_point start;
    explicit Scope(Slot s) : slot(s), start(enabled() ? Clock::now() : Clock::time_point{}) {}
    ~Scope() {
        if (enabled()) current[slot] += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
};

inline void frameBegin() {
    if (enabled()) current.fill(0);
}

inline void frameEnd(double frameMs) {
    if (!enabled()) return;
    current[kFrame] = frameMs;
    if (keepAll) all.push_back(current);
    samples[sampled++] = current;
    if (sampled != samples.size()) return;
    std::fprintf(stderr, "ZD_CPU_PROFILE %zu frames (ms: median / p95 / p99 / max)\n", sampled);
    for (size_t s = 0; s < kCount; ++s) {
        std::array<double, 240> sorted{};
        for (size_t i = 0; i < sampled; ++i) sorted[i] = samples[i][s];
        std::sort(sorted.begin(), sorted.end());
        std::fprintf(stderr, "  %-15s %6.2f %6.2f %6.2f %6.2f\n", names[s], sorted[119], sorted[227], sorted[237],
                     sorted[239]);
    }

    sampled = 0;
}

// The kept frames' mean, median and 95th percentile of every slot, one line each ("ZD_BENCH_CPU slot
// mean median p95 max", milliseconds), for the benchmark harness to read
inline void summary(std::FILE* out) {
    for (size_t s = 0; s < kCount && !all.empty(); ++s) {
        std::vector<double> v;
        v.reserve(all.size());
        double sum = 0;
        for (const auto& f : all) {
            v.push_back(f[s]);
            sum += f[s];
        }

        std::sort(v.begin(), v.end());
        std::fprintf(out, "ZD_BENCH_CPU %s | %.4f %.4f %.4f %.4f\n", names[s], sum / double(v.size()), v[v.size() / 2],
                     v[size_t(double(v.size() - 1) * 0.95)], v.back());
    }
}

}  // namespace Gear::perf
