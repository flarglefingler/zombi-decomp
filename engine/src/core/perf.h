#pragma once

// Optional live CPU timings. ZD_CPU_PROFILE=1 reports 240-frame windows without allocating in
// the frame. The slots are shared by the SDL loop, viewer, and engine update; an unprofiled run
// pays only the cached environment check at each scope.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace core::perf {

enum Slot : size_t {
    Frame, Events, DrawableWait, Input, Update, ObjectPass, Universe, WorldObjects,
    Motion, Queries, ObjectEnd, RenderUpdate, AiSound, Fire, Sound, SceneUpdate,
    RenderEncode, RenderTargets, VisualCollect, Shadows, EnvCaptures, SceneEncode,
    PostEncode, FireEncode, PresentCommit, Count
};

inline constexpr std::array<const char*, Count> names = {
    "frame", "events", "drawable wait", "input", "update", "object pass", "universe",
    "world objects", "MOTION", "queries", "object end", "render update", "AI sound",
    "FIRe", "sound mixer", "scene update", "render encode", "render targets",
    "visual collect", "shadows", "env captures", "scene encode", "post encode",
    "FIRe encode", "present commit"
};

inline bool enabled() {
    static const bool on = std::getenv("ZD_CPU_PROFILE") != nullptr;
    return on;
}

using Clock = std::chrono::steady_clock;
inline std::array<double, Count> current{};
inline std::array<std::array<double, Count>, 240> samples{};
inline size_t sampled = 0;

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
    current[Frame] = frameMs;
    samples[sampled++] = current;
    if (sampled != samples.size()) return;
    std::fprintf(stderr, "ZD_CPU_PROFILE %zu frames (ms: median / p95 / p99 / max)\n", sampled);
    for (size_t s = 0; s < Count; ++s) {
        std::array<double, 240> sorted{};
        for (size_t i = 0; i < sampled; ++i) sorted[i] = samples[i][s];
        std::sort(sorted.begin(), sorted.end());
        std::fprintf(stderr, "  %-15s %6.2f %6.2f %6.2f %6.2f\n", names[s], sorted[119], sorted[227],
                     sorted[237], sorted[239]);
    }
    sampled = 0;
}

}  // namespace core::perf
