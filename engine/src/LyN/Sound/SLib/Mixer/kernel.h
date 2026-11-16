#pragma once

#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::Sound {

constexpr int kHalfTaps = 8;          // zero crossings each side
constexpr int kTaps = 2 * kHalfTaps;  // input frames per output frame
constexpr int kPhases = 128;          // table rows; linear interpolation between rows

// Windowed-sinc interpolation kernel (Blackman window), one row per fractional phase. Each row is normalised
// to unit DC gain.
struct MixerKernel {
    f32 cutoff = 1;         // relative to the source's Nyquist frequency
    std::vector<f32> rows;  // (kPhases + 1) x kTaps

    explicit MixerKernel(f32 fc);
};

// The kernels a voice can use. A source played faster than the output rate needs a lower cutoff against
// aliasing; cutoffs are rounded to 1/64, so there are 64 of them and a pitch change picks one of them. They
// are all made once (the first mixer of the process), so a pitch change on the audio thread never has to
// compute one.
const MixerKernel& mixerKernelForStep(f64 step);

}  // namespace LyN::Sound
