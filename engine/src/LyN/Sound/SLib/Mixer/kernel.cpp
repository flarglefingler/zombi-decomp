#include "Sound/SLib/Mixer/kernel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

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

}  // namespace LyN::Sound
