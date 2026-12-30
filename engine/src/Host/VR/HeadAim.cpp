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
constexpr f32 kResponseMin = 0.1f, kResponseMax = 10.0f;  // the option's 5 to 100 give 0.15 to 8.2
constexpr f32 kFirstAsk = 5.0f * kDegrees;  // the largest turn asked for before the response is known
constexpr f32 kAgreement = 0.05f;
constexpr f32 kOtherAsk = 0.1f;  // an ask this much larger or smaller is another one
constexpr int kAgreedFirst = 3, kAgreedAgain = 10;
constexpr f32 kApart = 20.0f * kDegrees;  // a camera further from the head than this for kApartTime is the game's own
constexpr f32 kApartTime = 0.25f;

f32 wrapped(f32 angle) { return std::remainder(angle, 2.0f * kPi); }

}  // namespace

// The response is learned from different asks that agree with each other. A turn the game makes by itself (the recoil, the
// player getting up from the bed, who does not take the mouse's yaw yet) must not be taken for the mouse's: it does not grow
// with the ask, though a steady one looks like an answer to the same ask again and again. Only the pitch can be inverted
void HeadAim::Axis::measure(f32 now, bool inverts) {
    const f32 turned = wrapped(now - last);
    last = now;
    if (std::fabs(asked) < kMeasuredAsk) return;
    const f32 ratio = turned / asked;
    const f32 size = std::fabs(ratio);
    const bool agrees = std::fabs(ratio - measured) < kAgreement * size;
    if (agrees && std::fabs(asked - measuredAsk) < kOtherAsk * std::fabs(measuredAsk)) return;
    agreed = agrees ? agreed + 1 : 0;
    measured = ratio;
    measuredAsk = asked;
    if (size < kResponseMin || size > kResponseMax || (ratio < 0 && !inverts) ||
        agreed < (known ? kAgreedAgain : kAgreedFirst))
        return;
    response = ratio;
    known = true;
}

f32 HeadAim::Axis::ask(f32 error) {
    asked = std::fabs(error) < kSmallestAsk ? 0.0f : error / response;
    if (!known) asked = std::clamp(asked, -kFirstAsk, kFirstAsk);
    return asked;
}

void HeadAim::turnStep(f32 turnStick) {
    const f32 pushed = std::fabs(turnStick);
    if (pushed < kStickRearms) stickArmed_ = true;
    if (!stickArmed_ || pushed < kStickTurns) return;
    stickArmed_ = false;
    heading_ = wrapped(heading_ + (turnStick < 0 ? kTurnStep : -kTurnStep));
}

// A cinematic's turn: the view goes with it when it is a cut, or when the camera has left the head's direction for a while.
// No other turn moves the view (the recoil, the aim assist, a vault, the U-turn): the player comes back to the head after it
void HeadAim::followCamera(const GameLook& game, f32 wantedYaw, f32 dt) {
    const f32 cameraYaw = game.cameraYaw;
    f32 least = 0, most = 0;
    for (const f32 ask : asks_) (ask < 0 ? least : most) += ask;
    const f32 turned = wrapped(cameraYaw - cameraLast_);
    const f32 own = turned - std::clamp(turned, least, most);
    cameraLast_ = cameraYaw;
    const bool followed = game.cinematic || cinematic_;  // the cut back to the player comes with the end
    cinematic_ = game.cinematic;
    if (!followed) {
        apartFor_ = 0;
        return;
    }

    apartFor_ = std::fabs(wrapped(wantedYaw - cameraYaw)) > kApart ? apartFor_ + dt : 0.0f;
    if (std::fabs(own) > kApart || apartFor_ > kApartTime) heading_ = wrapped(heading_ + own);
}

MouseMove HeadAim::update(const HeadLook& head, const GameLook& game, f32 turnStick, f32 dt) {
    if (!head.valid || !game.player) {
        started_ = false;
        heading_ = game.cameraYaw;
        tilt_ = game.player ? 0.0f : game.cameraPitch;
        return {};
    }

    tilt_ = 0;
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

    followCamera(game, heading_ + head.yaw, dt);
    turnStep(turnStick);

    yaw_.measure(game.yaw, false);
    pitch_.measure(game.pitch, true);
    const f32 yawError = wrapped(heading_ + head.yaw - game.yaw);
    const f32 pitchError = head.pitch - game.pitch;
    if (!game.looks) {
        yaw_.asked = pitch_.asked = 0;
        asks_[askNext_] = 0;
    } else {
        largestError_ = std::max({largestError_, std::fabs(yawError), std::fabs(pitchError)});
        yaw_.ask(yawError);
        pitch_.ask(pitchError);
        asks_[askNext_] = yawError;
    }

    askNext_ = (askNext_ + 1) % kAsksKept;
    return {-yaw_.asked / kRadiansPerCount, -pitch_.asked / kRadiansPerCount};
}

f32 HeadAim::largestErrorTake() {
    const f32 error = largestError_;
    largestError_ = 0;
    return error;
}

}  // namespace Host::VR
