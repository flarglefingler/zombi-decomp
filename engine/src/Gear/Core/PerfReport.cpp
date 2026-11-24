#include "Gear/Perf.h"

#include "Gear/Logging/Trace.h"

// The reports of the CPU profile and the benchmark (ZD_CPU_PROFILE, ZD_BENCH): tool output, kept out of the header the
// frame's scopes include. Nothing in the original.
// Was: perf_report.cpp.

namespace Gear::perf {

namespace {

// The positions in a sorted window of kWindowFrames (240) samples that the report prints
constexpr size_t kMedianIndex = 119;
constexpr size_t kPercentile95Index = 227;
constexpr size_t kPercentile99Index = 237;
constexpr size_t kMaximumIndex = 239;

}  // namespace

void windowReport() {
    Gear::trace(Gear::Channel::Profile, "ZD_CPU_PROFILE %zu frames (ms: median / p95 / p99 / max)\n", sampled);

    for (size_t slot = 0; slot < kCount; ++slot) {
        std::array<double, kWindowFrames> sorted{};
        for (size_t frame = 0; frame < sampled; ++frame) sorted[frame] = samples[frame][slot];

        std::sort(sorted.begin(), sorted.end());
        Gear::trace(Gear::Channel::Profile, "  %-15s %6.2f %6.2f %6.2f %6.2f\n", names[slot], sorted[kMedianIndex],
                    sorted[kPercentile95Index], sorted[kPercentile99Index], sorted[kMaximumIndex]);
    }
}

void summary(std::FILE* out) {
    for (size_t slot = 0; slot < kCount && !all.empty(); ++slot) {
        std::vector<double> milliseconds;
        milliseconds.reserve(all.size());

        double sum = 0;
        for (const auto& frame : all) {
            milliseconds.push_back(frame[slot]);
            sum += frame[slot];
        }

        std::sort(milliseconds.begin(), milliseconds.end());
        std::fprintf(out, "ZD_BENCH_CPU %s | %.4f %.4f %.4f %.4f\n", names[slot], sum / double(milliseconds.size()),
                     milliseconds[milliseconds.size() / 2],
                     milliseconds[size_t(double(milliseconds.size() - 1) * 0.95)], milliseconds.back());
    }
}

}  // namespace Gear::perf
