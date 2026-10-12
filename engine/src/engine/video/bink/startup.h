#pragma once

#include <memory>

#include "big/archive.h"
#include "bink/player.h"

namespace bink {

// ZOMBI.exe's boot splash table (0xD920F0), advanced by 0xBC1F10 before
// rabbids::GameFlow leaves its logo state. The table is EXE-owned rather than
// an EVE list, so it has a separate player from the world's event modifiers.
class Startup {
public:
    enum class Phase { Ubisoft, SteelSeries, LaunchImage, Done };

    Startup(const big::Library& library, snd::Mixer* mixer = nullptr);
    void update(double dt);
    Phase phase() const { return phase_; }
    const Frame* frame() const { return video_ ? video_->frame() : nullptr; }
    u32 imageKey() const { return phase_ == Phase::LaunchImage ? 0xCCC00C00u : 0; }
    float imageAlpha() const { return float(alpha_) / 255.0f; }
    bool done() const { return phase_ == Phase::Done; }

private:
    void next();

    const big::Library& library_;
    snd::Mixer* mixer_ = nullptr;
    std::unique_ptr<Player> video_;
    Phase phase_ = Phase::Ubisoft;
    double phaseTime_ = 0;
    double imageStepTime_ = 0;  // 0xBC1F10's Sleep(0x21) redraw cadence
    int alpha_ = 0;
    int alphaStep_ = 15;
};

}  // namespace bink
