#include "Gear/Core/Perf.h"

// The reports of the CPU profile and the benchmark (ZD_CPU_PROFILE, ZD_BENCH): tool output, kept out of the header the
// frame's scopes include.
namespace Gear::perf {

void windowReport() {
    std::fprintf(stderr, "ZD_CPU_PROFILE %zu frames (ms: median / p95 / p99 / max)\n", sampled);
    for (size_t s = 0; s < kCount; ++s) {
        std::array<double, 240> sorted{};
        for (size_t i = 0; i < sampled; ++i) sorted[i] = samples[i][s];
        std::sort(sorted.begin(), sorted.end());
        std::fprintf(stderr, "  %-15s %6.2f %6.2f %6.2f %6.2f\n", names[s], sorted[119], sorted[227], sorted[237],
                     sorted[239]);
    }
}

void summary(std::FILE* out) {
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
