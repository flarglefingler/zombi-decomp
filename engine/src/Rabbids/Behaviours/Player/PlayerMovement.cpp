#include "Rabbids/Behaviours/Player/PlayerMovement.h"

#include <cmath>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Puppet/HumanPuppet.h"

// PlayerMovement (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerMovement.cpp                 (no class of its own)
//   PlayerMovement.cpp                  (no class of its own)
//   PlayerMovement.cpp          (no class of its own)
//   PlayerMovement.cpp          (no class of its own)
//   PlayerMovement.cpp                (no class of its own)
//   PlayerMovement.cpp       (no class of its own)
//   PlayerMovement.cpp           (no class of its own)

namespace Rabbids {

void BehaviourWalk::enter(bool) {
    // 0x100F7DF0: the first-move foley armed
    firstMoveTimer_ = -1.0f;
}

i32 BehaviourWalk::update(f32 dt, bool abort) {
    // 0x10100CC0: the move and the turn (0x100F5A50), then the foley
    PlayableActor& a = *actor_;
    a.walkCommand();

    // Moving faster than m_FoleyWalkFirstMoveSpeed (compared with the squared speed) while armed:
    // item 69 (PC_Fol_Walk_FirstMove) through vt+0x98, and the first-person puppet (vt+0x94(1))
    // steps on its next frame; at or below it, re-armed once m_FoleyWalkFirstMoveTime has passed
    const Gear::Vec3 v = a.moveVelocity();  // +0x864
    const f32 v2 = (v.y * v.y + v.x * v.x) + v.z * v.z;
    if (v2 < a.firstMoveSpeed() || v2 == a.firstMoveSpeed()) {
        if (a.firstMoveTime() <= firstMoveTimer_ && firstMoveTimer_ != a.firstMoveTime()) firstMoveTimer_ = -1.0f;
    } else if (firstMoveTimer_ <= 0.0f && firstMoveTimer_ != 0.0f) {
        SoundInstanceList list{{0}, 0};  // 0x1000D3F0
        a.playSound(69, list, -1, -1, 0);

        // (0x10100CC0 writes +0x7B8 / +0x7BC of the actor's puppet's kind 1, vt+0x94(1): the first
        // person's, when there's one)
        if (HumanPuppet* p = a.puppet())
            if (auto* first = dynamic_cast<HumanPuppetFPS*>(p->puppetOfKind(1))) first->footstepForce();
        firstMoveTimer_ = 0.0f;
    }

    // The crouched breath: in a crouch area (vt+0x134), voice item 15 on the frame of the first
    // move's foley (+8 = 0) into the walk's own list; stopped (0x1025C080) when it holds one and
    // the speed (vt+0x6C) has dropped to 1e-4, or out of the area
    bool stop = false;
    if (a.inCrouchArea()) {
        if (firstMoveTimer_ == 0.0f) {
            a.playSound(15, breath_, -1, -1, 1);
        } else if (breath_.item != -1 && !(0.0001f < std::fabs(a.speed()))) {
            stop = true;
        }
    } else if (breath_.item != -1) {
        stop = true;
    }

    if (stop) soundListStop(breath_);
    if (0.0f <= firstMoveTimer_) firstMoveTimer_ = firstMoveTimer_ + dt;
    return abort ? kAborted : kRunning;
}

void BehaviourWalk::exit(bool) {
    // 0x100F9930: the crouched breath's list stopped
    if (breath_.item != -1) soundListStop(breath_);
}

namespace {
constexpr i32 kRushBegin = 0x2002E, kRushCycle = 0x2002F;

void rushEnded(void* context, i32, i32 reason) {
    // 0x100FA880: the rush's begin ended by itself (reason 0): its cycle
    if (reason != 0) return;
    if (HumanPuppet* p = static_cast<PlayableActor*>(context)->puppet())
        p->playGenericAction(kRushCycle, true, false, 0);
}
}  // namespace

void BehaviourRun::enter(bool) {
    // 0x100F7FD0: the running gait (0x100E0780), the rush's begin (0x1025BF90: the generic action
    // 0x2002E, b1), its end callback (0x1025BC10; the action from the map, 0x1025BCF0) on the actor
    PlayableActor& a = *actor_;
    a.setGait(1);
    HumanPuppet* p = a.puppet();
    if (!p) return;
    p->playGenericAction(kRushBegin, true, false, 0);
    (void)p->genericLookup(kRushBegin);  // the end callback's action (0x1025BCF0; only the no-puppet path uses it)
    p->actions().endCallbackSet(&a, &rushEnded);
}

i32 BehaviourRun::update(f32 dt, bool abort) {
    // 0x101027A0
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p || p->gait() != 1) return kFailed;  // (vt+0x90 -> vt+0x1A4)
    if (a.staminaLow()) return kDone;          // +0xC30
    a.runCommand();                            // 0x100F6020
    a.updateStamina(0, dt);                    // 0x100E0870

    return abort ? kAborted : kRunning;
}

void BehaviourRun::exit(bool) {
    // 0x100F9F30: the walking gait back when it was running; the rush's end callback forgotten
    // while its begin is the generic action asked for (0x1025BCA0)
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p) return;
    if (p->gait() == 1) a.setGait(0);
    if (p->actions().generic() == kRushBegin) p->actions().endCallbackClear();
}

i32 BehaviourStandStill::update(f32, bool abort) {
    // 0x10104110: go to the actor's own position (within 1e-4, arriving at 0; 0x1025A460), the
    // sight's default (0x1025A520: type 0), submitted; then the same target resolved (0x10259D50,
    // 0x1025A840) and tested (vt+0xE8 against the actor's up, within its radius)
    PlayableActor& a = *actor_;
    const Gear::Vec3 pos = a.object->posGet();
    EntityCommand c;

    c.goToValue(pos, 0.0001f, 0.0f);
    c.sight.type = 0;
    a.commandSubmit(c);
    EntityCommand r;
    r.merge(c);
    r.resolveTarget(a.object->posGet(), a.maxSpeed());
    Gear::Mat4 m;
    a.object->matrixGetM44(&m);
    const Gear::Vec3 up{m.m[8], m.m[9], m.m[10]};
    const bool there = a.reached(r.targetPos, up, r.targetRadius);  // 0x10259B90, 0x10259BF0
    if (there) return kDone;

    return abort ? kAborted : kRunning;
}

i32 BehaviourForcedMove::update(f32, bool abort) {
    // 0x10100E90: even an interrupted update submits and consumes this
    // frame's command before returning its status.
    actor_->forcedMoveApply();
    return abort ? kAborted : kRunning;
}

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
    Gear::Mat4 m;
    a.object->matrixGetM44(&m);
    const Gear::Vec3 sight{m.m[4], m.m[5], m.m[6]};  // vt+0x2C
    const Gear::Vec3 up{m.m[8], m.m[9], m.m[10]};    // vt+0x34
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
    Gear::Vec3 v;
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
    Gear::Mat4 m;
    a.object->matrixGetM44(&m);  // vt+0x3C (the same matrix as vt+0x2C's row)
    const Gear::Vec3 sight{m.m[4], m.m[5], m.m[6]};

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
    const Gear::Vec3 x{m.m[0], m.m[1], m.m[2]};
    const Gear::Vec3 turnedY{sight.x * cosine - x.x * sine, sight.y * cosine - x.y * sine,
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
        const Gear::Vec3 v = a.moveVelocity();  // +0x864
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

i32 BehaviourStaminaRefill::update(f32 dt, bool abort) {
    // 0x101040D0: the refill (0x100E0870 kind 3), until stopped
    actor_->updateStamina(3, dt);
    return abort ? kAborted : kRunning;
}

void BehaviourFatalFall::enter(bool) {
    // 0x100F79D0: the fall sound, weapon lowered at speed 3, action 10 driven by the command.
    actor_->playSound(0x18, sound_, -1, -1, 1);
    actor_->lowerWeapon(3.0f);
    if (HumanPuppet* p = actor_->puppet()) p->playAction(10, true, false, 0);
}

i32 BehaviourFatalFall::update(f32, bool abort) {
    // 0x100FF280: stay, keeping both the sight and look on the actor's sight. No ground/death test.
    EntityCommand command;
    command.stay();
    const Gear::Vec3 sight = actor_->object->sightGet();
    command.sight.direction(sight);
    command.look.direction(sight);
    actor_->commandSubmit(command);

    return abort ? kAborted : kRunning;
}

i32 BehaviourFatalFall::stop(i32 reason) {
    // 0x100F9640: stop the loop, re-equip without waiting, and convert an abort to failure.
    soundListStop(sound_);
    actor_->raiseWeapon(false);
    return reason == kAborted ? kFailed : reason;
}

}  // namespace Rabbids
