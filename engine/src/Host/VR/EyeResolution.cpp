#include "VR/EyeResolution.h"

#include <algorithm>
#include <iterator>

namespace Host::VR {
namespace {

constexpr f32 kSteps[] = {1.0f, 0.91f, 0.83f, 0.75f, 0.67f};
constexpr int kMeanFrames = 24;
constexpr f32 kHeavy = 0.8f;  // of the period: the rest is the runtime's, which makes the stream on the same GPU
constexpr f32 kFits = 0.68f;  // what a larger size may come to
constexpr f32 kPerPixel = 0.8f;  // of a frame's time, the part that goes with its pixels
constexpr f32 kLightFor = 3.0f;  // seconds before growing: a size's change makes the targets again

}  // namespace

f32 EyeResolution::scale() const { return kSteps[step_]; }

void EyeResolution::update(f32 gpu, f32 period) {
    if (gpu <= 0 || period <= 0) return;
    const f32 weight = 1.0f / f32(std::min(++frames_, kMeanFrames));
    mean_ += (std::min(gpu, period * 2) - mean_) * weight;  // a hitch counts for no more than two frames
    if (frames_ < kMeanFrames) return;
    if (mean_ > kHeavy * period && step_ + 1 < int(std::size(kSteps))) {
        ++step_;
        frames_ = 0;
        light_ = 0;
        return;
    }

    if (step_ == 0) return;
    const f32 larger = kSteps[step_ - 1] / kSteps[step_];
    const bool fits = mean_ * (1 + kPerPixel * (larger * larger - 1)) < kFits * period;
    light_ = fits ? light_ + period : 0;
    if (light_ < kLightFor) return;
    --step_;
    frames_ = 0;
    light_ = 0;
}

}  // namespace Host::VR
