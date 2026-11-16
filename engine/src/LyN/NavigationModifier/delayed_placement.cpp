#include "NavigationModifier/Nmob/delayed_placement.h"

#include <cmath>

namespace LyN::NavigationModifier {

void DelayedPlacement::reset(const Gear::Mat4& frame) {
    // 0x76C850 / 0x76C700: clocks reset to zero, second matrix takes the owner.
    frame_ = frame;
    lastCheck_ = 0;
    lastPlacement_ = 0;
}

bool DelayedPlacement::take(const Gear::Mat4& frame, f32 now, const Nmob& tuning) {
    // 0x76CC10: both comparisons are strictly greater, including the exact-position timer.
    if (!(now - lastCheck_ > tuning.minimumDelayToCheck)) return false;
    lastCheck_ = now;

    // 0x76C090: compare the 3x3 basis, translation and three basis-w lanes;
    // the homogeneous bottom-right value is not compared.
    bool withinError = true;
    for (u32 axis = 0; axis < 3; axis++)
        for (u32 row = 0; row < 3; row++) {
            const u32 i = axis * 4 + row;
            if (tuning.maxAllowedError < std::fabs(frame_.m[i] - frame.m[i])) withinError = false;
        }
    for (u32 i : {3u, 7u, 11u, 12u, 13u, 14u})
        if (!(std::fabs(frame_.m[i] - frame.m[i]) <= tuning.maxAllowedError)) withinError = false;

    if (withinError) {
        if (!(now - lastPlacement_ > tuning.minimumDelayToApply)) return false;
        lastPlacement_ = now;  // updated even when 0x75D7B0 finds an identical matrix
        bool equal = true;
        for (u32 i = 0; i < 15; i++)
            if (frame_.m[i] != frame.m[i]) equal = false;
        if (equal) return false;
    } else {
        lastPlacement_ = now;
    }

    frame_ = frame;  // 0x476350, then 0x834030 and EditorInterface vt+0x3C
    return true;
}

}  // namespace LyN::NavigationModifier
