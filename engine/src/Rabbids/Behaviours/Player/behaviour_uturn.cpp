#include "Rabbids/Behaviours/Player/behaviour_uturn.h"

#include <cmath>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Entity/entity_command.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

namespace {
constexpr f32 kPi = 3.1415927f;              // [0x1031AFD8]
constexpr f32 kDefaultSpeed = 5.0f;          // [0x1031EE48]: the angular speed without a curve
constexpr f32 kStickDeadZone = 0.1f;         // [0x1031DC50]: the look stick's x that lets the turn overshoot
constexpr f32 kMoveAllowedDot = 0.25f;       // [0x1031E734]: the sight against the way round for the move
constexpr f32 kTurningSteeringScale = 5.0f;  // 0x100F8410: the steering's scale while it turns
constexpr f32 kRestSteeringScale = 1.0f;     // 0x100FA450
constexpr i32 kSoundItem = 77;               // 0x100F8410: the U-turn's foley (docs/player.md, Footsteps)
}  // namespace

void BehaviourUTurn::enter(bool) {
    // 0x100F8410: the way round, the sign of the pad's last turn, the steering's scale and the
    // foley
    PlayableActor& a = *actor_;
    core::Mat4 m;
    a.object->matrixGetM44(&m);
    const core::Vec3 sight{m.m[4], m.m[5], m.m[6]};  // vt+0x2C
    const core::Vec3 up{m.m[8], m.m[9], m.m[10]};    // vt+0x34
    target_ = rotateCW(sight, kPi, up);              // FUN_10301500(this+8, sight, pi, up)
    direction_ = 0.0f < a.lastPadYaw() ? 1.0f : -1.0f;
    angle_ = 0.0f;
    if (HumanPuppet* p = a.puppet()) p->steeringScaleSet(kTurningSteeringScale);  // actor vt+0x80
    SoundInstanceList list{{0}, 0};
    a.playSound(kSoundItem, list, -1, -1, 0);  // vt+0x98
}

BehaviourUTurn::LookStick BehaviourUTurn::lookStick() const {
    // 0x10104401.. / 0x1010465C..: the game player's controller (the actor's +0x328 -> +0x34) has
    // a pad (+4 != -1), the game manager lets input through (0x10288D60), the controller's set is
    // the gameplay's with its look stick enabled (+0x250 == 0, +8 & 0x20000) and the look stick's
    // device (+0x70, vt+0x18) answers: PlayerManager::lookStick (0x100050A0)
    LookStick s;
    core::Vec3 v;
    PlayerManager* pm = actor_->manager();

    if (pm && pm->lookStick(&v)) {
        s.read = true;
        s.x = v.x;
    }

    return s;
}

i32 BehaviourUTurn::update(f32 dt, bool) {
    // 0x10104300. (Its first command, built and never used, and the dot product it stores at +0x14
    // are dropped: nothing reads them.) `abort` isn't looked at: the turn runs to its end.
    PlayableActor& a = *actor_;
    core::Mat4 m;
    a.object->matrixGetM44(&m);  // vt+0x3C (the same matrix as vt+0x2C's row)
    const core::Vec3 sight{m.m[4], m.m[5], m.m[6]};

    if (angle_ == kPi) {
        // The turn is complete: with the look stick untouched the steering's yaw and pitch rates are
        // zeroed (actor vt+0x88(0, 0) -> the puppet's vt+0xCC), and the behaviour ends
        const LookStick stick = lookStick();
        if (stick.read && std::fabs(stick.x) < kStickDeadZone) {
            if (HumanPuppet* p = a.puppet()) p->steeringRatesSet(0.0f, 0.0f);
        }

        return kDone;
    }

    EntityCommand c;
    c.stay();  // 0x1025A5D0

    // The angular speed for the angle turned so far: Uturn.crv, or 5 rad/s without one
    const f32 rate = a.uturnCurve() ? evalCurve(a.uturnCurve(), std::fabs(angle_), 0.0f) : kDefaultSpeed;
    f32 step = rate * direction_;
    step = step * dt;
    angle_ = step + angle_;

    // Past pi the last step is cut to end exactly there, unless the look stick is pushed sideways
    // (a pad's turn): then the whole step is taken and the turn still ends
    if (kPi <= std::fabs(angle_)) {
        const LookStick stick = lookStick();
        const bool carryOn = stick.read && kStickDeadZone < std::fabs(stick.x);
        if (!carryOn) {
            // 0x101047B4: what is left of the half turn
            f32 remaining = direction_ * rate;
            remaining = remaining * dt;
            const f32 over = angle_ - direction_ * kPi;
            step = remaining - over;
        }

        angle_ = kPi;
    }

    // The body's X and Y rows turned about the vertical by the step
    const f32 cosine = std::cos(step);
    const f32 sine = std::sin(step);
    const core::Vec3 x{m.m[0], m.m[1], m.m[2]};
    const core::Vec3 turnedY{sight.x * cosine - x.x * sine, sight.y * cosine - x.y * sine,
                             sight.z * cosine - x.z * sine};

    a.uturnStepSet(step);  // +0xC4C
    c.sight.direction(turnedY);  // 0x1025A4C0
    c.sight.exact = true;        // +0x80
    c.f50 = 2;

    // The move input counts once the sight is within about 75 degrees of the way round
    const f32 dot = (target_.y * sight.y + sight.x * target_.x) + target_.z * sight.z;
    if (dot < kMoveAllowedDot) {
        c.stay();
    } else {
        const core::Vec3 v = a.moveVelocity();  // +0x864
        if (v.x == 0.0f && v.y == 0.0f && v.z == 0.0f) {
            c.stay();
        } else {
            c.relativeMove(v);                                                    // 0x1025A360
            c.speed.value1(std::sqrt(((v.y * v.y) + (v.x * v.x)) + v.z * v.z));  // 0x1025A590
        }
    }

    a.commandSubmit(c);  // 0x1025B880
    return kRunning;
}

i32 BehaviourUTurn::stop(i32 reason) {
    // 0x100FA450
    if (HumanPuppet* p = actor_->puppet()) p->steeringScaleSet(kRestSteeringScale);
    return reason;
}

}  // namespace rabbids
