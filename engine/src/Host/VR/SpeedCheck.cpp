#include "VR/SpeedCheck.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"

namespace Host::VR {
namespace {

constexpr f32 kWindow = 0.25f;       // seconds over which the ways are compared: a pose may stand still for a frame
constexpr f32 kLongestGap = 0.1f;    // seconds without a pose: the hand was lost
constexpr f32 kMost = 2.0f;          // the told way may be so many times the gone one
constexpr f32 kMovedSlack = 0.1f;    // and so much more: metres
constexpr f32 kTurnedSlack = 0.75f;  // radians

f32 lengthOf(Gear::Vec3 value) { return std::sqrt(Gear::dot(value, value)); }

f32 angleBetween(const Pose& a, const Pose& b) {
    f32 cosine = 0;
    for (int i = 0; i < 4; ++i) cosine += a.orientation[i] * b.orientation[i];
    return 2.0f * std::acos(std::min(std::fabs(cosine), 1.0f));
}

}  // namespace

void SpeedCheck::Way::add(f32 toldNow, f32 goneNow, f32 kept) {
    told = told * kept + toldNow;
    gone = gone * kept + goneNow;
}

bool SpeedCheck::Way::wrong(f32 slack) const { return told > gone * kMost + slack; }

void SpeedCheck::update(HandPoses& hands) {
    const f32 dt = f32(hands.time - time_);
    const bool fresh = hands.time != time_;  // a pose is not new in every game frame
    time_ = hands.time;
    for (int side = 0; side < HandPoses::kHandCount; ++side) {
        Hand& hand = hands_[side];
        if (!hands.valid[side]) {
            hand.known = false;
            continue;
        }

        const f32 speed = lengthOf(hands.linear[side]), turn = lengthOf(hands.angular[side]);
        if (!hands.moving[side]) continue;
        if (!std::isfinite(speed) || !std::isfinite(turn)) {
            hands.moving[side] = false;
            continue;
        }

        if (fresh) {
            if (hand.known && dt > 0 && dt <= kLongestGap) {
                const f32 kept = std::exp(-dt / kWindow);
                hand.moved.add(speed * dt, lengthOf(hands.grip[side].position - hand.grip.position), kept);
                hand.turned.add(turn * dt, angleBetween(hand.grip, hands.grip[side]), kept);
                hand.wrong = hand.moved.wrong(kMovedSlack) || hand.turned.wrong(kTurnedSlack);
            } else {
                hand.moved = hand.turned = {};
                hand.wrong = true;  // nothing to go by yet
            }

            hand.known = true;
            hand.grip = hands.grip[side];
        }

        if (!hand.wrong) continue;
        hands.moving[side] = false;
        if (reported_ || hand.moved.told == 0) continue;
        reported_ = true;
        LOG_INFO(
            "vr: the runtime's speeds are not its poses' (hand %d: %.2f m told, %.2f gone; %.2f rad told, %.2f gone)",
            side, hand.moved.told, hand.moved.gone, hand.turned.told, hand.turned.gone);
    }
}

}  // namespace Host::VR
