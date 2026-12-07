#include "Rabbids/Behaviours/Player/PlayerMovement.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"

// The player's ground movement behaviours (their classes and what each one does: PlayerMovement.h):
// walk 0x18, run 0x2D, stand still 0x1B, forced move 0x19 and its end 0x1A, the U-turn 0x2F, the
// stamina's refill 0x3C and the fatal fall 0x29.
// Was: behaviour_walk.cpp, behaviour_run.cpp, behaviour_stand_still.cpp, behaviour_forced_move.cpp,
// behaviour_uturn.cpp, behaviour_stamina_refill.cpp, behaviour_fatal_fall.cpp (Behaviours/Player/).
// Specified in docs/player.md (Movement, Behaviours, The U-turn, Stamina and breathing).

namespace Rabbids {

namespace {
// The walk (0x10100CC0)
constexpr i32 kFirstMoveSoundItem = 69;         // PC_Fol_Walk_FirstMove, the first move's foley
constexpr i32 kCrouchBreathVoiceItem = 15;      // the crouched breath (voice kit)
constexpr f32 kCrouchBreathMinSpeed = 0.0001f;  // the breath stops once the speed (vt+0x6C) has dropped to this
constexpr i32 kFirstPersonPuppetKind = 1;       // vt+0x94(1): the first person's puppet

// The gaits (the puppet's +0x2B0)
constexpr i32 kWalkingGait = 0;
constexpr i32 kRunningGait = 1;

// The run (0x2D)
constexpr i32 kRushBegin = 0x2002E;   // generic action: 44 Weapon_Rush_Begin
constexpr i32 kRushCycle = 0x2002F;   // generic action: 53 Weapon_Rush_Cycle
constexpr i32 kStaminaDrainKind = 0;  // 0x100E0870's kind for the run's drain

// The stamina's refill (0x3C)
constexpr i32 kStaminaRefillKind = 3;  // 0x100E0870's kind 3: the refill

// Stand still (0x1B)
constexpr f32 kStayWithin = 0.0001f;  // 0x10104110: the go-to's tolerance around the actor's own position

// The U-turn (0x2F)
constexpr f32 kPi = 3.1415927f;              // [0x1031AFD8]
constexpr f32 kDefaultSpeed = 5.0f;          // [0x1031EE48]: the angular speed without a curve
constexpr f32 kStickDeadZone = 0.1f;         // [0x1031DC50]: the look stick's x that lets the turn overshoot
constexpr f32 kMoveAllowedDot = 0.25f;       // [0x1031E734]: the sight against the way round for the move
constexpr f32 kTurningSteeringScale = 5.0f;  // 0x100F8410: the steering's scale while it turns
constexpr f32 kRestSteeringScale = 1.0f;     // 0x100FA450
constexpr i32 kSoundItem = 77;               // 0x100F8410: the U-turn's foley (docs/player.md, Footsteps)
constexpr i32 kUTurnCommandF50 = 2;          // the command's +0x50, as the walk and the run set it

// The fatal fall (0x29)
constexpr i32 kFallSoundItem = 0x18;           // 0x100F79D0: item 24 of sound kit 1
constexpr f32 kFallWeaponLowerSpeed = 3.0f;    // 0x100F79D0: the weapon lowered at speed 3
constexpr i32 kFallAction = 10;                // 0x100F79D0: the puppet's action 10, driven by the command
}  // namespace

void BehaviourWalk::enter(bool) {
    // 0x100F7DF0: the first-move foley armed
    firstMoveTimer_ = -1.0f;
}

i32 BehaviourWalk::update(f32 dt, bool abort) {
    // 0x10100CC0: the move and the turn (0x100F5A50), then the foley
    PlayableActor& actor = *actor_;
    actor.walkCommand();

    // Moving faster than m_FoleyWalkFirstMoveSpeed (compared with the squared speed) while armed:
    // item 69 (PC_Fol_Walk_FirstMove) through vt+0x98, and the first-person puppet (vt+0x94(1))
    // steps on its next frame; at or below it, re-armed once m_FoleyWalkFirstMoveTime has passed
    const Gear::Vec3 velocity = actor.moveVelocity();  // +0x864
    const f32 speedSquared = (velocity.y * velocity.y + velocity.x * velocity.x) + velocity.z * velocity.z;

    if (speedSquared < actor.firstMoveSpeed() || speedSquared == actor.firstMoveSpeed()) {
        if (actor.firstMoveTime() <= firstMoveTimer_ && firstMoveTimer_ != actor.firstMoveTime()) {
            firstMoveTimer_ = -1.0f;
        }
    } else if (firstMoveTimer_ <= 0.0f && firstMoveTimer_ != 0.0f) {
        SoundInstanceList firstMoveSound{{0}, 0};  // 0x1000D3F0
        actor.playSound(kFirstMoveSoundItem, firstMoveSound, -1, -1, 0);

        // (0x10100CC0 writes +0x7B8 / +0x7BC of the actor's puppet's kind 1, vt+0x94(1): the first
        // person's, when there's one)
        if (HumanPuppet* puppet = actor.puppet()) {
            auto* firstPerson = dynamic_cast<HumanPuppetFPS*>(puppet->puppetOfKind(kFirstPersonPuppetKind));
            if (firstPerson) firstPerson->footstepForce();
        }

        firstMoveTimer_ = 0.0f;
    }

    // The crouched breath: in a crouch area (vt+0x134), voice item 15 on the frame of the first
    // move's foley (+8 = 0) into the walk's own list; stopped (0x1025C080) when it holds one and
    // the speed (vt+0x6C) has dropped to 1e-4, or out of the area
    bool stopBreath = false;
    if (actor.inCrouchArea()) {
        if (firstMoveTimer_ == 0.0f) {
            actor.playSound(kCrouchBreathVoiceItem, breath_, -1, -1, 1);
        } else if (breath_.item != -1 && !(kCrouchBreathMinSpeed < std::fabs(actor.speed()))) {
            stopBreath = true;
        }
    } else if (breath_.item != -1) {
        stopBreath = true;
    }

    if (stopBreath) {
        CoopLink::entitySoundStopOut(actor, breath_, 1);  // ours (co-op, coop.md 12.67): the body's breath stops too
        soundListStop(breath_);
    }
    if (0.0f <= firstMoveTimer_) firstMoveTimer_ = firstMoveTimer_ + dt;

    return abort ? kAborted : kRunning;
}

void BehaviourWalk::exit(bool) {
    // 0x100F9930: the crouched breath's list stopped
    if (breath_.item != -1) {
        CoopLink::entitySoundStopOut(*actor_, breath_, 1);  // ours (co-op, coop.md 12.67)
        soundListStop(breath_);
    }
}

namespace {
void rushEnded(void* context, i32, i32 reason) {
    // 0x100FA880: the rush's begin ended by itself (reason 0): its cycle
    if (reason != 0) return;
    if (HumanPuppet* puppet = static_cast<PlayableActor*>(context)->puppet())
        puppet->playGenericAction(kRushCycle, true, false, 0);
}
}  // namespace

void BehaviourRun::enter(bool) {
    // 0x100F7FD0: the running gait (0x100E0780), the rush's begin (0x1025BF90: the generic action
    // 0x2002E, b1), its end callback (0x1025BC10; the action from the map, 0x1025BCF0) on the actor
    PlayableActor& actor = *actor_;
    actor.setGait(kRunningGait);
    HumanPuppet* puppet = actor.puppet();
    if (!puppet) return;

    puppet->playGenericAction(kRushBegin, true, false, 0);
    (void)puppet->genericLookup(kRushBegin);  // the end callback's action (0x1025BCF0; only the no-puppet path uses it)
    puppet->actions().endCallbackSet(&actor, &rushEnded);
}

i32 BehaviourRun::update(f32 dt, bool abort) {
    // 0x101027A0
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (!puppet || puppet->gait() != kRunningGait) return kFailed;  // (vt+0x90 -> vt+0x1A4)
    if (actor.staminaLow()) return kDone;  // +0xC30

    actor.runCommand();  // 0x100F6020
    actor.updateStamina(kStaminaDrainKind, dt);  // 0x100E0870

    return abort ? kAborted : kRunning;
}

void BehaviourRun::exit(bool) {
    // 0x100F9F30: the walking gait back when it was running; the rush's end callback forgotten
    // while its begin is the generic action asked for (0x1025BCA0)
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (!puppet) return;
    if (puppet->gait() == kRunningGait) actor.setGait(kWalkingGait);
    if (puppet->actions().generic() == kRushBegin) puppet->actions().endCallbackClear();
}

i32 BehaviourStandStill::update(f32, bool abort) {
    // 0x10104110: go to the actor's own position (within 1e-4, arriving at 0; 0x1025A460), the
    // sight's default (0x1025A520: type 0), submitted; then the same target resolved (0x10259D50,
    // 0x1025A840) and tested (vt+0xE8 against the actor's up, within its radius)
    PlayableActor& actor = *actor_;
    const Gear::Vec3 position = actor.object->posGet();
    EntityCommand command;

    command.goToValue(position, kStayWithin, 0.0f);
    command.sight.type = 0;
    actor.commandSubmit(command);

    EntityCommand resolved;
    resolved.merge(command);
    resolved.resolveTarget(actor.object->posGet(), actor.maxSpeed());

    Gear::Mat4 matrix;
    actor.object->matrixGetM44(&matrix);
    const Gear::Vec3 up{matrix.m[8], matrix.m[9], matrix.m[10]};
    const bool there = actor.reached(resolved.targetPos, up, resolved.targetRadius);  // 0x10259B90, 0x10259BF0
    if (there) return kDone;

    return abort ? kAborted : kRunning;
}

i32 BehaviourForcedMove::update(f32, bool abort) {
    // 0x10100E90: even an interrupted update submits and consumes this
    // frame's command before returning its status.
    actor_->forcedMoveApply();
    return abort ? kAborted : kRunning;
}

void BehaviourUTurn::enter(bool) {
    // 0x100F8410: the way round, the sign of the pad's last turn, the steering's scale and the
    // foley
    PlayableActor& actor = *actor_;
    Gear::Mat4 matrix;
    actor.object->matrixGetM44(&matrix);

    // The matrix's rows: 0 the body's X, 4 the sight (its Y), 8 the up (its Z)
    const Gear::Vec3 sight{matrix.m[4], matrix.m[5], matrix.m[6]};  // vt+0x2C
    const Gear::Vec3 up{matrix.m[8], matrix.m[9], matrix.m[10]};  // vt+0x34
    target_ = rotateCW(sight, kPi, up);  // FUN_10301500(this+8, sight, pi, up)
    direction_ = 0.0f < actor.lastPadYaw() ? 1.0f : -1.0f;
    angle_ = 0.0f;
    if (HumanPuppet* puppet = actor.puppet()) puppet->steeringScaleSet(kTurningSteeringScale);  // actor vt+0x80

    SoundInstanceList foley{{0}, 0};
    actor.playSound(kSoundItem, foley, -1, -1, 0);  // vt+0x98
}

BehaviourUTurn::LookStick BehaviourUTurn::lookStick() const {
    // 0x10104401.. / 0x1010465C..: the game player's controller (the actor's +0x328 -> +0x34) has
    // a pad (+4 != -1), the game manager lets input through (0x10288D60), the controller's set is
    // the gameplay's with its look stick enabled (+0x250 == 0, +8 & 0x20000) and the look stick's
    // device (+0x70, vt+0x18) answers: PlayerManager::lookStick (0x100050A0)
    LookStick stick;
    Gear::Vec3 value;
    PlayerManager* playerManager = actor_->manager();

    if (playerManager && playerManager->lookStick(&value)) {
        stick.read = true;
        stick.x = value.x;
    }

    return stick;
}

i32 BehaviourUTurn::update(f32 dt, bool) {
    // 0x10104300. (Its first command, built and never used, and the dot product it stores at +0x14
    // are dropped: nothing reads them.) `abort` isn't looked at: the turn runs to its end.
    PlayableActor& actor = *actor_;
    Gear::Mat4 matrix;
    actor.object->matrixGetM44(&matrix);  // vt+0x3C (the same matrix as vt+0x2C's row)
    const Gear::Vec3 sight{matrix.m[4], matrix.m[5], matrix.m[6]};

    if (angle_ == kPi) {
        // The turn is complete: with the look stick untouched the steering's yaw and pitch rates are
        // zeroed (actor vt+0x88(0, 0) -> the puppet's vt+0xCC), and the behaviour ends
        const LookStick stick = lookStick();
        if (stick.read && std::fabs(stick.x) < kStickDeadZone) {
            if (HumanPuppet* puppet = actor.puppet()) puppet->steeringRatesSet(0.0f, 0.0f);
        }

        return kDone;
    }

    EntityCommand command;
    command.stay();  // 0x1025A5D0

    // The angular speed for the angle turned so far: Uturn.crv, or 5 rad/s without one
    const f32 rate = actor.uturnCurve() ? evalCurve(actor.uturnCurve(), std::fabs(angle_), 0.0f) : kDefaultSpeed;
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
    const Gear::Vec3 bodyX{matrix.m[0], matrix.m[1], matrix.m[2]};
    const Gear::Vec3 turnedY{sight.x * cosine - bodyX.x * sine, sight.y * cosine - bodyX.y * sine,
                             sight.z * cosine - bodyX.z * sine};

    actor.uturnStepSet(step);  // +0xC4C
    command.sight.direction(turnedY);  // 0x1025A4C0
    command.sight.exact = true;  // +0x80
    command.f50 = kUTurnCommandF50;

    // The move input counts once the sight is within about 75 degrees of the way round
    const f32 dot = (target_.y * sight.y + sight.x * target_.x) + target_.z * sight.z;
    if (dot < kMoveAllowedDot) {
        command.stay();
    } else {
        const Gear::Vec3 velocity = actor.moveVelocity();  // +0x864
        if (velocity.x == 0.0f && velocity.y == 0.0f && velocity.z == 0.0f) {
            command.stay();
        } else {
            command.relativeMove(velocity);  // 0x1025A360

            const f32 moveSpeed =
                std::sqrt(((velocity.y * velocity.y) + (velocity.x * velocity.x)) + velocity.z * velocity.z);
            command.speed.value1(moveSpeed);  // 0x1025A590
        }
    }

    actor.commandSubmit(command);  // 0x1025B880
    return kRunning;
}

i32 BehaviourUTurn::stop(i32 reason) {
    // 0x100FA450
    if (HumanPuppet* puppet = actor_->puppet()) puppet->steeringScaleSet(kRestSteeringScale);
    return reason;
}

i32 BehaviourStaminaRefill::update(f32 dt, bool abort) {
    // 0x101040D0: the refill (0x100E0870 kind 3), until stopped
    actor_->updateStamina(kStaminaRefillKind, dt);
    return abort ? kAborted : kRunning;
}

void BehaviourFatalFall::enter(bool) {
    // 0x100F79D0: the fall sound, weapon lowered at speed 3, action 10 driven by the command.
    actor_->playSound(kFallSoundItem, sound_, -1, -1, 1);
    actor_->lowerWeapon(kFallWeaponLowerSpeed);
    if (HumanPuppet* puppet = actor_->puppet()) puppet->playAction(kFallAction, true, false, 0);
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
