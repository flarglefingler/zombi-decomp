#include "VR/Swing.h"

#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kReach = 0.65f;      // metres from the hand to where the speed counts: the bat's thick part
constexpr f32 kStart = 5.5f;       // metres a second: over what a hand does while it only carries the bat
constexpr f32 kEnd = 3.0f;
constexpr f32 kStartPath = 0.2f;   // metres: a shake is fast but goes nowhere
constexpr f32 kPulledBack = 0.8f;  // of the motion, towards the player: the bat is being drawn back
constexpr f32 kLongestGap = 0.1f;  // seconds without a pose: the hand was lost

}  // namespace

void Swing::update(const HandPoses& hands, const Pose& head) {
    if (!hands.valid[HandPoses::kRight]) {
        *this = {};
        return;
    }

    if (hands.time == time_) return;  // a pose is not new in every game frame
    const Pose& grip = hands.grip[HandPoses::kRight];
    const Gear::Vec3 along = turned(grip, {0, 0, -1}) * kReach;
    const Gear::Vec3 point = grip.position + along;
    const f32 dt = f32(hands.time - time_);
    Gear::Vec3 velocity;
    if (hands.moving[HandPoses::kRight])  // measured in the controller
        velocity = hands.linear[HandPoses::kRight] + Gear::cross(hands.angular[HandPoses::kRight], along);
    else if (known_ && dt > 0)
        velocity = (point - point_) * (1.0f / dt);
    if (!known_ || dt <= 0 || dt > kLongestGap) *this = {};
    const f64 before = known_ ? time_ : hands.time;
    known_ = true;
    time_ = hands.time;
    point_ = point;
    speed_ = std::sqrt(Gear::dot(velocity, velocity));
    if (speed_ < kEnd) {
        moving_ = swinging_ = false;
        return;
    }

    if (!moving_) {
        moving_ = true;
        began_ = before;
        path_ = 0;
    }

    path_ += speed_ * f32(time_ - before);
    if (speed_ < kStart || path_ < kStartPath) return;
    const EyePose looking{head};
    const f32 yaw = headOriginOf(looking, looking).yaw;
    if (velocity.x * std::sin(yaw) + velocity.z * std::cos(yaw) < kPulledBack * speed_) swinging_ = true;
}

}  // namespace Host::VR
