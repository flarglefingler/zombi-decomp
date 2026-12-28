#include "VR/Shove.h"

#include <algorithm>
#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kShoveSpeed = 1.2f;   // metres a second, each hand
constexpr f32 kRestSpeed = 0.4f;    // under it the hands have stopped
constexpr f32 kShoveReach = 0.3f;   // metres ahead of the head: the arms are stretching out
constexpr f32 kSmoothing = 0.04f;   // seconds: a pose is not new in every game frame
constexpr f32 kImpossible = 15.0f;  // metres a second: the tracking jumped

}  // namespace

bool Shove::update(const HandPoses& hands, const Pose& head, f32 dt) {
    if (dt <= 0) return false;
    if (!hands.valid[HandPoses::kLeft] || !hands.valid[HandPoses::kRight]) {
        *this = {};
        return false;
    }

    const EyePose looking{head};
    const f32 yaw = headOriginOf(looking, looking).yaw;
    bool pushed = true, rested = true;
    for (int hand = 0; hand < HandPoses::kHandCount; ++hand) {
        const Gear::Vec3 away = hands.grip[hand].position - head.position;
        const f32 reach = -away.x * std::sin(yaw) - away.z * std::cos(yaw);
        const f32 speed = known_ ? (reach - reach_[hand]) / dt : 0.0f;
        reach_[hand] = reach;
        if (std::fabs(speed) > kImpossible)
            speed_[hand] = 0;
        else
            speed_[hand] += (speed - speed_[hand]) * std::min(dt / kSmoothing, 1.0f);
        pushed = pushed && speed_[hand] > kShoveSpeed && reach > kShoveReach;
        rested = rested && speed_[hand] < kRestSpeed;
    }

    known_ = true;
    if (rested) armed_ = true;
    if (!pushed || !armed_) return false;
    armed_ = false;
    return true;
}

}  // namespace Host::VR
