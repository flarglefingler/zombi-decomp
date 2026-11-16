#pragma once

#include "Gear/Math/Math.h"
#include "NavigationModifier/Nmob/nmob.h"

namespace LyN::NavigationModifier {

// NMOB's second matrix (+0x88) and its two check clocks (+0xC8/+0xCC).
class DelayedPlacement {
public:
    void reset(const Gear::Mat4& frame);
    bool take(const Gear::Mat4& frame, f32 now, const Nmob& tuning);
    const Gear::Mat4& frame() const { return frame_; }

private:
    Gear::Mat4 frame_;
    f32 lastCheck_ = 0;
    f32 lastPlacement_ = 0;
};

}  // namespace LyN::NavigationModifier
