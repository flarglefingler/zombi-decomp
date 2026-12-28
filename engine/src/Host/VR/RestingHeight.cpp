#include "VR/RestingHeight.h"

#include <algorithm>
#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kStillWithin = 0.08f;  // metres: a head that stays
constexpr f32 kApart = 0.05f;        // metres from the resting height that count
constexpr f32 kUpAfter = 0.8f;       // seconds: got up, or the headset was put on
constexpr f32 kDownAfter = 2.5f;     // seconds: sat down, and not a crouch
constexpr f32 kMoveTime = 0.3f;      // seconds
constexpr f32 kArrived = 0.01f;      // metres

}  // namespace

void RestingHeight::reset(f32 height) {
    resting_ = level_ = height;
    stayed_ = 0;
    moving_ = false;
}

f32 RestingHeight::update(f32 height, f32 dt) {
    if (std::fabs(height - level_) > kStillWithin) {
        level_ = height;
        stayed_ = 0;
        moving_ = false;
    }

    stayed_ += dt;
    const f32 apart = level_ - resting_;
    if (std::fabs(apart) > kApart && stayed_ > (apart > 0 ? kUpAfter : kDownAfter)) moving_ = true;
    if (moving_) {
        resting_ += apart * std::min(dt / kMoveTime, 1.0f);
        moving_ = std::fabs(level_ - resting_) > kArrived;
    }

    return resting_;
}

}  // namespace Host::VR
