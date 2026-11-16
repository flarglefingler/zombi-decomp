#pragma once

#include "Gear/Math/Math.h"
#include "NavigationModifier/Nmob/nmob.h"

namespace nav {

// NMOB's second matrix (+0x88) and its two check clocks (+0xC8/+0xCC).
class DelayedPlacement {
public:
    void reset(const core::Mat4& frame);
    bool take(const core::Mat4& frame, f32 now, const Nmob& tuning);
    const core::Mat4& frame() const { return frame_; }

private:
    core::Mat4 frame_;
    f32 lastCheck_ = 0;
    f32 lastPlacement_ = 0;
};

}  // namespace nav
