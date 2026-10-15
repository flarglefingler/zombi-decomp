#include "bink/startup.h"

#include <algorithm>

namespace bink {

Startup::Startup(const big::Library& library, snd::Mixer* mixer)
    : library_(library), mixer_(mixer) {
    // 0xD920F0 entry 0 has type 0; 0xBC1F10 advances it immediately to
    // entry 1, type 1, and opens this Bink key through 0xBC1DD0.
    video_ = std::make_unique<Player>(library_, 0xD4D00086u, mixer_);
}

void Startup::next() {
    video_.reset();
    phaseTime_ = 0;
    switch (phase_) {
        case Phase::Ubisoft:
            phase_ = Phase::SteelSeries;
            video_ = std::make_unique<Player>(library_, 0x000001C2u, mixer_);
            break;
        case Phase::SteelSeries:
            phase_ = Phase::LaunchImage;
            alpha_ = 0;
            alphaStep_ = 15;
            imageStepTime_ = 0;
            break;
        case Phase::LaunchImage:
            phase_ = Phase::Done;
            break;
        case Phase::Done: break;
    }
}

void Startup::update(double dt) {
    if (done() || dt <= 0) return;
    phaseTime_ += dt;
    if (video_) {
        video_->update(dt);  // 0x6AF890: frame wait, copy and audio routing
        if (video_->finished()) next();  // 0xBC1E10: vtable +0x1C completion
        return;
    }
    // 0xBC1F10, type-2 entry: the alpha changes by 15 on each draw followed
    // by Sleep(0x21). Keep that cadence independent of the host's display rate. [I, T114] The
    // image's UV orientation and its fit outside 16:9 are the renderer's (render/metal/video.mm).
    // The EXE switches to -15 after elapsed time exceeds 5 - 1.
    if (phaseTime_ > 4.0) alphaStep_ = -15;
    imageStepTime_ += dt;
    constexpr double kStep = 0.033;
    while (imageStepTime_ >= kStep) {
        imageStepTime_ -= kStep;
        alpha_ = std::clamp(alpha_ + alphaStep_, 0, 255);
        if (alpha_ == 0 || alpha_ == 255) alphaStep_ = 0;
    }
    if (phaseTime_ >= 5.0) next();
}

}  // namespace bink
