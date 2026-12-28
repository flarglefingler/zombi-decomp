#include "VR/RecentreTwist.h"

#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kHold = 0.4f;     // seconds
constexpr f32 kTwisted = 0.6f;  // the cosine: within 53 degrees of turned right over

// The grip pose's x, across the palm: to the player's right with the palms facing each other, to the left turned over
Gear::Vec3 acrossPalm(const Pose& grip) {
    const f32 x = grip.orientation[0], y = grip.orientation[1], z = grip.orientation[2], w = grip.orientation[3];
    return {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
}

}  // namespace

bool RecentreTwist::update(const HandPoses& hands, const Pose& head, f32 dt) {
    const EyePose looking{head};
    const f32 yaw = headOriginOf(looking, looking).yaw;
    const Gear::Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
    bool twisted = true;
    for (int hand = 0; hand < HandPoses::kHandCount; ++hand)
        twisted = twisted && hands.valid[hand] && Gear::dot(acrossPalm(hands.grip[hand]), right) < -kTwisted;
    if (!twisted) {
        *this = {};
        return false;
    }

    held_ += dt;
    if (made_ || held_ < kHold) return false;
    made_ = true;
    return true;
}

}  // namespace Host::VR
