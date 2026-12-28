#include "VR/HeadAim.h"

#include <algorithm>
#include <cmath>

namespace Host::VR {
namespace {

constexpr f32 kPi = 3.14159265f;
constexpr f32 kDegrees = kPi / 180.0f;
constexpr f32 kTurnStep = 45.0f * kDegrees;
constexpr f32 kStickTurns = 0.7f;   // the stick turns the view once past this
constexpr f32 kStickRearms = 0.4f;  // and again once it has been back under this
// A mouse count's turn at the default sensitivity: the game's 3.33e-05 (PlayerControllerLook.cpp, 0x100EFA70) times the
// option's factor (PlayerOptions::mouseMul), about 102. Another setting, or the inversion, is measured (Axis::response)
constexpr f32 kRadiansPerCount = 3.3333334e-05f * 102.0f;
constexpr f32 kSmallestAsk = 0.005f * kDegrees;
constexpr f32 kMeasuredAsk = 0.2f * kDegrees;  // the smallest turn the response is measured on
constexpr f32 kResponseMin = 0.02f, kResponseMax = 20.0f;
constexpr f32 kFirstAsk = 5.0f * kDegrees;  // the largest turn asked for before the response is known
constexpr f32 kResponseBlend = 0.5f;
constexpr f32 kApart = 20.0f * kDegrees;  // a camera further from the head than this for kApartTime is the game's own
constexpr f32 kApartTime = 0.25f;

f32 wrapped(f32 angle) { return std::remainder(angle, 2.0f * kPi); }

}  // namespace

f32 HeadAim::Axis::ask(f32 error, f32 now) {
    const f32 turned = wrapped(now - last);
    last = now;
    if (std::fabs(asked) > kMeasuredAsk) {
        const f32 measured = turned / asked;
        const f32 size = std::fabs(measured);
        if (size > kResponseMin && size < kResponseMax) {
            response = known ? response + (measured - response) * kResponseBlend : measured;
            known = true;
        }
    }

    asked = std::fabs(error) < kSmallestAsk ? 0.0f : error / response;
    if (!known) asked = std::clamp(asked, -kFirstAsk, kFirstAsk);
    return asked;
}

void HeadAim::turnStep(f32 turnStick, bool turnAround) {
    if (turnAround && !aroundHeld_) heading_ = wrapped(heading_ + kPi);
    aroundHeld_ = turnAround;

    const f32 pushed = std::fabs(turnStick);
    if (pushed < kStickRearms) stickArmed_ = true;
    if (!stickArmed_ || pushed < kStickTurns) return;
    stickArmed_ = false;
    heading_ = wrapped(heading_ + (turnStick < 0 ? kTurnStep : -kTurnStep));
}

// A turn the head did not ask for: a cinematic, a teleport. The view goes with it when it is a cut, or when the camera has
// left the head's direction for a while. Smaller ones (the recoil, the aim assist) leave the view still
void HeadAim::followCamera(f32 cameraYaw, f32 wantedYaw, f32 dt) {
    f32 least = 0, most = 0;
    for (const f32 ask : asks_) (ask < 0 ? least : most) += ask;
    const f32 turned = wrapped(cameraYaw - cameraLast_);
    const f32 own = turned - std::clamp(turned, least, most);
    cameraLast_ = cameraYaw;

    apartFor_ = std::fabs(wrapped(wantedYaw - cameraYaw)) > kApart ? apartFor_ + dt : 0.0f;
    if (std::fabs(own) > kApart || apartFor_ > kApartTime) heading_ = wrapped(heading_ + own);
}

MouseMove HeadAim::update(const HeadLook& head, const GameLook& game, f32 turnStick, bool turnAround, f32 dt) {
    if (!head.valid || !game.player) {
        started_ = false;
        heading_ = game.cameraYaw;
        return {};
    }

    if (!started_ || head.origin != origin_) {
        // The view starts, or was recentred: straight ahead is where the game looks
        started_ = true;
        origin_ = head.origin;
        heading_ = cameraLast_ = game.cameraYaw;
        yaw_.last = game.yaw;
        pitch_.last = game.pitch;
        yaw_.asked = pitch_.asked = apartFor_ = 0;
        std::fill(std::begin(asks_), std::end(asks_), 0.0f);
    }

    followCamera(game.cameraYaw, heading_ + head.yaw, dt);
    turnStep(turnStick, turnAround);

    const f32 yawError = wrapped(heading_ + head.yaw - game.yaw);
    const f32 pitchError = head.pitch - game.pitch;
    largestError_ = std::max({largestError_, std::fabs(yawError), std::fabs(pitchError)});

    const f32 yawAsk = yaw_.ask(yawError, game.yaw);
    const f32 pitchAsk = pitch_.ask(pitchError, game.pitch);
    asks_[askNext_] = yawError;
    askNext_ = (askNext_ + 1) % kAsksKept;
    return {-yawAsk / kRadiansPerCount, -pitchAsk / kRadiansPerCount};
}

f32 HeadAim::largestErrorTake() {
    const f32 error = largestError_;
    largestError_ = 0;
    return error;
}

}  // namespace Host::VR
