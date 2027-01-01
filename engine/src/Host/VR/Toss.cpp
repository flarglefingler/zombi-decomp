#include "VR/Toss.h"

#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kReach = 0.08f;       // metres from the controller's middle to what the hand holds
constexpr f32 kStart = 3.2f;        // metres a second: over a quick reach
constexpr f32 kEnd = 1.5f;
constexpr f32 kStartPath = 0.2f;    // metres
constexpr f32 kAway = 0.3f;         // of the motion, away from the player or up
constexpr f32 kSlowed = 0.85f;      // of the fastest: the hand opens
constexpr f32 kLongestGap = 0.1f;   // seconds without a pose: the hand was lost
constexpr f32 kImpossible = 20.0f;  // metres a second: the tracking jumped

}  // namespace

bool Toss::update(const HandPoses& hands, const Pose& head) {
    if (!hands.valid[HandPoses::kRight]) {
        *this = {};
        return false;
    }

    if (hands.time == time_) return false;  // a pose is not new in every game frame
    const Pose& grip = hands.grip[HandPoses::kRight];
    const Gear::Vec3 along = turned(grip, {0, 0, -1}) * kReach;
    const Gear::Vec3 point = grip.position + along;
    const f32 dt = f32(hands.time - time_);
    Gear::Vec3 now;
    if (hands.moving[HandPoses::kRight])  // measured in the controller
        now = hands.linear[HandPoses::kRight] + Gear::cross(hands.angular[HandPoses::kRight], along);
    else if (known_ && dt > 0)
        now = (point - point_) * (1.0f / dt);
    if (!known_ || dt <= 0 || dt > kLongestGap) *this = {};
    const bool first = !known_;
    known_ = true;
    time_ = hands.time;
    point_ = point;
    const f32 speed = std::sqrt(Gear::dot(now, now));
    if (first || speed < kEnd || speed > kImpossible) {
        fastest_ = {};
        fastestSpeed_ = path_ = 0;
        thrown_ = false;
        return false;
    }

    path_ += speed * dt;
    const EyePose looking{head};
    const f32 yaw = headOriginOf(looking, looking).yaw;
    const f32 ahead = -now.x * std::sin(yaw) - now.z * std::cos(yaw);
    if (speed > fastestSpeed_ && std::fmax(ahead, now.y) > kAway * speed && ahead > 0) {
        fastest_ = now;
        fastestSpeed_ = speed;
    }

    if (thrown_ || fastestSpeed_ < kStart || path_ < kStartPath || speed > kSlowed * fastestSpeed_) return false;
    thrown_ = true;
    return true;
}

}  // namespace Host::VR
