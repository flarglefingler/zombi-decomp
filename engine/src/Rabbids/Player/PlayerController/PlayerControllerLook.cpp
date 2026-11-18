// The PlayableActor's controller's look input (0x100EFA70) and the state it keeps: the look stick through the
// rotation tweaks' curves, damped springs and ramp timers into the turn rates, the aim assist's slow-down,
// strafe tracking and snap (docs/gameplay/firearms.md 7.4), and the yaw and pitch input the actor gets.
// docs/player.md, The pad.
// Was: player_controller_look.cpp
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayerController/PlayerController.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

namespace {
constexpr Gear::Vec3 kZ{0, 0, 1};  // DAT_1035C0E8

// The mouse's counts in radians (1/30000, 0x1032AF50), the turn's wrap 2π (0x1032AF88)
constexpr f32 kMouseToRadians = 3.3333334e-05f;
constexpr double kTwoPi = 6.2831854820251465;
constexpr f32 kDegreesToRadians = 0.017453292f;
constexpr f32 kRadiansToDegrees = 57.295776f;

// A stick below this isn't pushed (the turn rates' lerps aim at the target; 0x1032AF68, a double)
constexpr double kStickPushed = 0.001;

// The change of direction that restarts the ramps: the stick turned more than 150 degrees from the turn (cos 150°)
constexpr double kCosineTurnedBack = -0.8660253882408142;  // 0x1032AF98

// The two sticks' squared length from which a pushed axis counts for the 90 degree timers (0x1032AF70)
constexpr double kStickAlongSquared = 0.098;
constexpr f32 kStickAlong = 0.9f;
constexpr double kStickFull = 0.95;  // 0x1032AF80

// The U-turn's seed of the pad's yaw rate: 0.05 turned the way the last step went (0x100EFA70)
constexpr f32 kUturnNudge = 0.05f;

// The one shape of the damped springs 0x100EFA70 uses (10 per second)
constexpr f32 kSpringRate = 10.0f;

// 0x0.0001: the assist's strength under which it is out (0x100F0278)
constexpr f32 kAssistMin = 0.0001f;
constexpr f32 kAssistSlowRate = -100.0f;  // 0x1032AFA0: exp(-100 h dt)

// The flags (+0x1A0) 0x100EFA70 tests: the Wii U pad's, the PC controller never sets one (0x100EE8B0 writes 0). The
// first and the 0x10 are the header's; [I] the others are named by what the bit does in the look input
constexpr u32 kLookFlagNoAxisTimers = 1;       // no 90 degree timers
constexpr u32 kLookFlagRampAlways = 2;         // the acceleration ramp is taken whatever the stick's length
constexpr u32 kLookFlagRampFull = 4;           // [I] both ramp timers set to 1 before the curves
constexpr u32 kLookFlagNoFlipLimit = 8;        // [I] no 1 rad/s limit on a stick flipped at full deflection
constexpr u32 kLookFlagRemaps = 0x10;          // the remap curves instead of the speed curves
constexpr u32 kLookFlagSpringToTargets = 0x20; // [I] the wanted rates eased toward their targets by the springs

// The angle remap's scale: its folded value over 90 degrees (0x100EFA70)
constexpr f32 kInverseQuarterTurn = 0.011111111f;

// The snap's tolerances (0x100EFA70): the pull toward the target under which the aim counts as on it, the stick
// deflection over which the player moves the aim himself
constexpr f32 kSnapOnTarget = 0.01f;
constexpr f32 kSnapStickMoved = 0.2f;

// A tweak curve value, 0 without one (FUN_100F3C20 and its family: the profile's curve, else element 0's)
f32 curveOr(MathCurve* curve, f32 x, f32 ifNull) { return evalCurve(curve, x, ifNull); }

f32 clamp01(f32 value) {
    // The DLL's clamp, as its comiss / jae pairs make it (0x100F14AE..): not at least 0 (a NaN too) gives 0, then
    // one minus the result not at least 0 gives 1
    f32 clamped = value;
    if (!(clamped >= 0.0f)) clamped = 0.0f;
    if (!(1.0f - clamped >= 0.0f)) clamped = 1.0f;

    return clamped;
}

// One step of a critically damped spring about 1 (the position's offset x from 1, its velocity v): the new
// position and velocity (0x100EFA70's three, the same arithmetic): k = 1 / (1 + f + 0.48 f² + 0.235 f³)
void springStep(f32& position, f32& velocity, f32 dt) {
    const f32 rate = dt * kSpringRate;  // f
    const f32 x = position - 1.0f;
    const f32 divisor = 1.0f / (rate * 0.48f * rate + rate + 1.0f + rate * 0.235f * rate * rate);  // k
    const f32 step = (x * kSpringRate + velocity) * dt;
    const f32 newPosition = (step + x) * divisor + 1.0f;

    velocity = (velocity - step * kSpringRate) * divisor;
    position = newPosition;
}
}  // namespace

void PlayerController::reset() {
    // 0x100EE8B0 (and the constructor's 0x100EB9C0: +0x1C 1)
    uturnLatch_ = false;
    stick_ = {};
    stickPrevious_ = {};
    yawRate_ = 0;
    pitchRate_ = 0;
    stickLengthPrevious_ = 0;
    springTurn_ = 1;
    springTurnVelocity_ = 0;
    springYaw_ = 1;
    springYawVelocity_ = 0;
    springPitch_ = 1;
    springPitchVelocity_ = 0;

    snapOn_ = false;
    snapTimer_ = 0;
    snapTarget_ = nullptr;
    rawLook_ = {};
    timeAlongX_ = 0;
    alongYDone_ = false;
    timeAlongY_ = 0;
    alongXDone_ = false;
    look_ = {};
    flags_ = 0;
    uturnMask_ = 1;
    uturnMaskYaw_ = 0;
}

void PlayerController::targetsSet(f32 yaw, f32 pitch) {
    // 0x100F4460
    if (yawTarget_ != yaw) {
        yawTarget_ = yaw;
        springYaw_ = 0;
        springYawVelocity_ = 0;
    }

    if (pitchTarget_ != pitch) {
        pitchTarget_ = pitch;
        springPitch_ = 0;
        springPitchVelocity_ = 0;
    }
}

void PlayerController::lookInput(bool run, const Gear::Vec3& moveStick, const ControlInput& input) {
    // 0x100EFA70. One function on purpose, about 480 lines: the file is built with -ffp-contract=off and the
    // function calls the vector helpers of Vector.h, so a cut into steps would change which copy of them the
    // compiler inlines (docs/after-finishing/rewrite-brief.md, 4.1: `BehaviourPairedAction::align`)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 dt = ai.TIME_GetDT();
    const RotationTweakData& tweak = actor_.rotationTweak();

    // [I, deviations.md T24 (2)] The tweak profile (the input map's +0x2C58) is 0: the tweaks' elements are read
    // at index 0 (the DLL falls back to index 0's curve where the profile's is null)
    // 0x100F38C0: the move and look sticks are read unless the controller's +0x33A8 bit 14 is set; nothing in the
    // DLL stores it (docs/open-traces: OT-0257)
    const bool canMove = true;

    // The springs' targets back to 0 where they aren't (their springs start over, as targetsSet does)
    auto targetsClear = [this] {
        if (yawTarget_ != 0.0f) {
            yawTarget_ = 0;
            springYaw_ = 0;
            springYawVelocity_ = 0;
        }

        if (pitchTarget_ != 0.0f) {
            pitchTarget_ = 0;
            springPitch_ = 0;
            springPitchVelocity_ = 0;
        }
    };

    // The look stick (group 18's binding, 0x100050A0, or the sniper's 0x107: PlayerManager::controlInput's padLook,
    // which is 0 while the inputs are locked or the set isn't the look's), times the calibration curve (0x100E33B0)
    Gear::Vec3 look{};
    if (canMove) {
        look = {input.padLook.x, input.padLook.y, 0.0f};
        const f32 calibration = PlayableActor::calibrationFactor(actor_.viewCalibration(), look);
        look = {look.x * calibration, look.y * calibration, calibration * look.z};
    }

    const bool aiming = actor_.aiming();  // vt+0x1CC
    const int profile = aiming ? 1 : 0;   // the IS_ fields of the same tweak
    rawLook_ = look;                      // +0x180
    const Gear::Vec3 stickIn = look;
    const f32 lengthSquared0 = (stickIn.y * stickIn.y + stickIn.x * stickIn.x) + stickIn.z * stickIn.z;
    const f32 length = std::sqrt(lengthSquared0);  // local_2c, local_10

    // The stick's length through the speed-max curve, and its angle remapped (0x100EE740)
    f32 padValue;  // local_24: the angle remap's value (the speed curves' argument)
    if ((flags_ & kLookFlagRemaps) == 0) {
        const f32 speedMax = curveOr(tweak.speedMax[profile], length, 0.0f);  // 0x100F3CA0 / 0x100F4020
        const f32 stickMagnitude = std::sqrt((look.y * look.y + look.x * look.x) + look.z * look.z);
        if (stickMagnitude == 0.0f) {
            look = {0, 0, 0};
        } else {
            const f32 inverse = 1.0f / stickMagnitude;
            look = {look.x * inverse, look.y * inverse, look.z * inverse};
        }

        look = {look.x * speedMax, speedMax * look.y, speedMax * look.z};
        padValue = angleRemap(look, speedMax, aiming);
    } else {
        Gear::Vec3 copy = stickIn;
        padValue = angleRemap(copy, length, aiming);

        // 0x100EE5C0: the axes through the remap curves
        const f32 signX = look.x < 0.0f ? -1.0f : 1.0f;
        look.x = curveOr(tweak.padXRemap[profile], std::fabs(look.x), 0.0f) * signX;
        const f32 signY = look.y < 0.0f ? -1.0f : 1.0f;
        look.y = curveOr(tweak.padYRemap[profile], std::fabs(look.y), 0.0f) * signY;
    }

    const f32 lengthSquared = (look.y * look.y + look.x * look.x) + look.z * look.z;  // local_18

    // The ramp timers: they run while the stick keeps its direction (within 150 degrees of the turn's), else they
    // and the springs' targets start over
    const Gear::Vec3 turn{-yawRate_, pitchRate_, 0.0f};  // local_dc: the turn so far, in the stick's frame
    const Gear::Vec3 direction{look.x, look.y, 0.0f};
    if (tweak.joyNullEpsilon * tweak.joyNullEpsilon < lengthSquared) {
        const f32 directionLength = std::sqrt(direction.y * direction.y + direction.x * direction.x);
        const f32 turnLength = std::sqrt(turn.y * turn.y + turn.x * turn.x);
        const f32 dot = (direction.x * turn.x + direction.y * turn.y) + direction.z * turn.z;

        if (double(directionLength) * kCosineTurnedBack * double(turnLength) < double(dot)) {
            rampYaw_ += dt;
            rampPitch_ += dt;
        } else {
            rampYaw_ = 0;
            rampPitch_ = 0;
            targetsClear();

            yawRate_ = 0;
            pitchRate_ = 0;
        }
    } else {
        rampYaw_ = 0;
        rampPitch_ = 0;
        targetsClear();
    }

    // The aim assist (the manager's best target for the screen's centre, from the player's main view)
    const Gear::Vec2 centre{0.5f, 0.5f};  // local_7c
    Player* player = actor_.player();
    const View* view = player ? player->view : nullptr;
    AimingHelpManager* manager = AimingHelpManager::instance();
    AimingHelper* target = nullptr;      // *param_5
    AimingHelper* snapHelper = nullptr;  // local_10
    f32 strength = 0.0f;                 // local_28
    bool decay = view == nullptr || manager == nullptr;

    if (!decay) {
        const f32 score = manager->aimingUpdate(centre, view->index, actor_);
        const f32 factor = manager->rotationStickFactor(lengthSquared);  // 0x102B4590 at the stick's squared length
        strength = factor * score;
        target = manager->best();         // 0x102B4570
        snapHelper = manager->bestSnap();  // 0x102B4580
        if (strength <= kAssistMin) {
            decay = true;
        } else {
            assistBlend_ = actor_.aimingHelperBlendSpeed() * dt + assistBlend_;
            if (1.0f - assistBlend_ < 0.0f) assistBlend_ = 1.0f;
            strength = assistBlend_ * strength;
            assist_ = strength;
        }
    }

    if (decay) {
        // 0x100F0278: while the blend is above 0 the assist fades out at m_NoAimingHelper_BlendSpeed; the turn
        // rates take the targets' values (the springs' ends) meanwhile
        if (0.0f < assistBlend_) {
            targetsSet(yawRate_ * turnFactor_, pitchRate_ * turnFactor_);
            yawRate_ = yawTarget_;
            pitchRate_ = pitchTarget_;
            assistBlend_ = assistBlend_ - actor_.noAimingHelperBlendSpeed() * dt;
            if (assistBlend_ < 0.0f) assistBlend_ = 0.0f;
            strength = assist_ * assistBlend_;
        }
    }

    // The strafe tracking: without a target or a move it fades out; with both it takes the bearing change the
    // player's own move makes to the target, times the manager's shape, speed and distance factors
    const bool moved =
        !(std::fabs(moveStick.x) <= 1e-07f && std::fabs(moveStick.y) <= 1e-07f && std::fabs(moveStick.z) <= 1e-07f);
    if (!canMove || !moved || target == nullptr) {
        if (!ai.MTH_FloatNullEpsilon(strafe_)) {
            const f32 magnitude = ai.MTH_FloatAbs(strafe_);
            const f32 step = ai.MTH_FloatMin(actor_.noAimingHelperBlendSpeed() * dt, magnitude);
            const f32 sign = strafe_ < 0.0f ? -1.0f : 1.0f;  // MTH_FloatSign

            strafe_ = sign * (magnitude - step);
        }
    } else {
        const f32 ratio = target->ratio();         // the record's +0x1C: +0x110
        const f32 distance = target->distance();  // +0x18: +0x10C
        const Gear::Vec3 velocity = actor_.velocity();  // vt+0x70
        Gear::Vec3 local;

        ai.OBJ_VecGlobalToLocal(actor_.object, &velocity, &local);
        const f32 speed = ai.MTH_FloatAbs(local.x);
        const f32 factor = manager->strafeFactor(ratio, speed, distance);  // 0x102B45C0
        HumanPuppet* puppet = actor_.puppet();
        Puppet* body = puppet ? puppet->puppetOfKind(0) : nullptr;  // vt+0x94(0)

        if (body == nullptr) {
            strafe_ = 0.0f;  // (the DLL reads the missing puppet's object: not reachable, the player always has one)
        } else {
            const Gear::Vec3 bodyPosition = body->object->posGet();
            const Gear::Vec3 targetPosition = target->object->posGet();
            const Gear::Vec3 offset{targetPosition.x - bodyPosition.x, targetPosition.y - bodyPosition.y, 0.0f};
            const Gear::Vec3 sight = body->object->sightGet();  // vt+0x2C
            const Gear::Vec3 sightFlat{sight.x, sight.y, 0.0f};
            const f32 along = (sight.y * offset.y + sight.x * offset.x) + offset.z * 0.0f;

            // The point on the player's sight line level with the target, and where the move takes the player
            const Gear::Vec3 ahead{bodyPosition.x + along * sight.x, bodyPosition.y + along * sight.y,
                                   bodyPosition.z + along * 0.0f};
            const f32 deltaTime = ai.TIME_GetDT();
            const Gear::Vec3 next{bodyPosition.x + velocity.x * deltaTime, bodyPosition.y + velocity.y * deltaTime,
                                  bodyPosition.z + velocity.z * deltaTime};
            const Gear::Vec3 toLine{ahead.x - next.x, ahead.y - next.y, ahead.z - next.z};

            if (1e-07f < std::fabs(toLine.x) || 1e-07f < std::fabs(toLine.y)) {
                const f32 inverse = 1.0f / std::sqrt(toLine.y * toLine.y + toLine.x * toLine.x);
                const Gear::Vec3 unit{toLine.x * inverse, toLine.y * inverse, inverse * 0.0f};
                strafe_ = vecAngle(unit, sightFlat, kZ) * factor;  // FUN_10300540
            } else {
                strafe_ = 0.0f;
            }
        }
    }

    // The ramp factor `ramp` (param_5): the acceleration curves at the timers, blended by the stick's angle
    f32 ramp;
    if (rampYaw_ < 0.0f) {
        rampYaw_ = 0;
        rampPitch_ = 0;
        ramp = curveOr(tweak.accelerationHor[1], 0.0f, 1.0f);  // 0x100F3E20(profile, 0)
    } else {
        if ((flags_ & kLookFlagNoAxisTimers) == 0) {
            // The 90 degree timers: how long the stick has been pushed along one axis (from 0.9)
            const f32 x = std::fabs(rawLook_.x);
            const f32 y = std::fabs(rawLook_.y);
            const f32 squared = y * y + x * x;

            if (double(squared) < kStickAlongSquared || x < kStickAlong) {
                timeAlongX_ = 0;
            } else {
                timeAlongX_ = timeAlongX_ + dt;
                if (tweak.timeSameDirection <= timeAlongX_ && timeAlongX_ != tweak.timeSameDirection) {
                    alongXDone_ = true;
                    alongYDone_ = false;
                    rampPitch_ = 0;
                    targetsSet(yawTarget_, pitchRate_);
                }
            }

            if (double(squared) < kStickAlongSquared || y < kStickAlong) {
                timeAlongY_ = 0;
            } else {
                timeAlongY_ = timeAlongY_ + dt;
                if (tweak.timeSameDirection <= timeAlongY_ && timeAlongY_ != tweak.timeSameDirection) {
                    alongYDone_ = true;
                    alongXDone_ = false;
                    rampYaw_ = 0;
                    targetsSet(yawRate_, pitchTarget_);
                }
            }
        }

        if ((flags_ & kLookFlagRampAlways) != 0 || tweak.changeDirection90 < length ||
            0.5f < std::fabs(length - stickLengthPrevious_)) {
            if ((flags_ & kLookFlagRampFull) != 0) {
                rampYaw_ = 1.0f;
                rampPitch_ = 1.0f;
            }

            f32 hor;
            f32 ver;
            if (!aiming) {
                hor = curveOr(tweak.accelerationHor[0], rampYaw_, 1.0f);    // 0x100F3AA0
                ver = curveOr(tweak.accelerationVer[0], rampPitch_, 1.0f);  // 0x100F3B20
            } else {
                hor = curveOr(tweak.accelerationHor[1], rampYaw_, 1.0f);    // 0x100F3E20
                ver = curveOr(tweak.accelerationVer[1], rampPitch_, 1.0f);  // 0x100F3EA0
            }

            ramp = ((ver - hor) * padValue * kInverseQuarterTurn + hor);  // the stick's angle remap over 90
        } else {
            ramp = 1.0f;
            rampYaw_ = 0;
            rampPitch_ = 0;
            targetsSet(yawRate_, pitchRate_);
        }
    }

    // The U-turn's latch: the pad's turn starts over, seeded 0.05 the way the last step went
    if (!uturnLatch_) {
        if (uturnMask_ == 0.0f) {
            uturnMask_ = 1.0f;
            rampYaw_ = 0;
        }
    } else {
        rampYaw_ = 0;
        rampPitch_ = 0;
        targetsClear();

        yawRate_ = 0;
        pitchRate_ = 0;
        ramp = curveOr(tweak.accelerationHor[1], 0.0f, 1.0f);  // 0x100F3E20(profile, 0)
        uturnMaskYaw_ = 0;
        uturnMask_ = 0;
        if (std::fabs(look.x) <= 0.0f) {
            targetsSet(0.0f, pitchTarget_);
            yawRate_ = 0;
        } else {
            const f32 side = actor_.uturnStep() < 0.0f ? -1.0f : 1.0f;
            targetsSet(side * kUturnNudge, pitchTarget_);
            yawRate_ = yawTarget_;
        }
    }

    stick_ = {look.x, look.y};
    stickLengthPrevious_ = length;

    // The stick's x (negated) and y by the controller's turn factors (the shove's), and the running coefficient
    f32 yawWanted = stick_.x * -1.0f * actor_.rotationModifier();   // param_4
    f32 pitchWanted = actor_.rotationModifier() * stick_.y;         // param_3
    if (run) {
        f32 coefficient = tweak.runningCoef;  // the profile's, else element 0's (the same here)
        yawWanted = yawWanted * coefficient;
        pitchWanted = pitchWanted * coefficient;
    }

    f32 increaseRate;
    f32 decreaseRate;
    if ((flags_ & kLookFlagRemaps) == 0) {
        if (aiming) {
            const f32 speed = curveOr(tweak.speedFromAngle[1], padValue, 0.0f);  // 0x100F3FA0
            const f32 yawIs = speed * ramp * yawWanted;
            const f32 pitchIs = speed * ramp * pitchWanted;
            const f32 coef = actor_.aimRotationCoef();

            yawWanted = coef * yawIs;
            pitchWanted = pitchIs * coef;
            decreaseRate = tweak.blendDecrease[1];
            increaseRate = tweak.blendIncrease[1];
        } else {
            const f32 speed = curveOr(tweak.speedFromAngle[0], padValue, 0.0f);  // 0x100F3C20
            yawWanted = speed * ramp * yawWanted;
            pitchWanted = speed * ramp * pitchWanted;
            decreaseRate = tweak.blendDecrease[0];
            increaseRate = tweak.blendIncrease[0];
        }
    } else {
        if (aiming) {
            const f32 coef = actor_.aimRotationCoef();
            yawWanted = coef * ramp * yawWanted;
            pitchWanted = pitchWanted * coef * ramp;
            decreaseRate = tweak.blendDecrease[1];
            increaseRate = tweak.blendIncrease[1];
        } else {
            decreaseRate = tweak.blendDecrease[0];
            increaseRate = tweak.blendIncrease[0];
        }
    }

    // The springs: the change of direction (restarted when the aim changes), the yaw's and the pitch's targets
    if (aiming != aimingPrevious_) springTurn_ = 0;
    aimingPrevious_ = aiming;
    springStep(springTurn_, springTurnVelocity_, dt);
    increaseRate = springTurn_ * increaseRate;
    springStep(springYaw_, springYawVelocity_, dt);
    springStep(springPitch_, springPitchVelocity_, dt);

    // The turn rates: toward the wanted ones at the increase rate (the stick pushed) or the decrease rate
    f32 yawLerp;
    f32 pitchLerp;
    if (kStickPushed <= double(std::fabs(stick_.x))) {
        if ((flags_ & kLookFlagSpringToTargets) != 0) yawWanted = (yawWanted - yawTarget_) * springYaw_ + yawTarget_;
        yawLerp = ai.MTH_FloatMin(1.0f, increaseRate * dt) * springTurn_;
    } else {
        yawLerp = ai.MTH_FloatMin(1.0f, decreaseRate * dt);
    }

    const f32 yawRateBefore = yawRate_;
    yawRate_ = yawLerp * (yawWanted - yawRateBefore) + yawRateBefore;
    if (kStickPushed <= double(std::fabs(stick_.y))) {
        if ((flags_ & kLookFlagSpringToTargets) != 0)
            pitchWanted = (pitchWanted * ramp - pitchTarget_) * springPitch_ + pitchTarget_;
        pitchLerp = ai.MTH_FloatMin(1.0f, increaseRate * dt) * springTurn_;
    } else {
        pitchLerp = ai.MTH_FloatMin(1.0f, decreaseRate * dt);
    }

    const f32 pitchRateBefore = pitchRate_;
    pitchRate_ = pitchLerp * (pitchWanted - pitchRateBefore) + pitchRateBefore;

    // A stick flipped at full deflection: the rates are held to 1 rad/s
    if ((flags_ & kLookFlagNoFlipLimit) == 0 && kStickFull < double(length) &&
        (0.5f < std::fabs(stickPrevious_.x - stick_.x) || 0.5f < std::fabs(stickPrevious_.y - stick_.y))) {
        const f32 yawSign = yawRate_ < 0.0f ? -1.0f : 1.0f;
        yawRate_ = ai.MTH_FloatMin(std::fabs(yawRate_), 1.0f) * yawSign;
        const f32 pitchSign = pitchRate_ < 0.0f ? -1.0f : 1.0f;
        pitchRate_ = ai.MTH_FloatMin(std::fabs(pitchRate_), 1.0f) * pitchSign;
        targetsSet(yawRate_, pitchRate_);
    }

    f32 yaw = yawRate_ * dt;      // param_5
    f32 pitch = pitchRate_ * dt;  // param_3
    turnFactor_ = 1.0f;

    // Not running: the assist slows the stick's turn by exp(-100 h dt) (not aiming, scaled by
    // m_AimingHelper_NoAimRotationFactor) and the strafe tracking turns the yaw the other way; the snap pulls the
    // aim onto the best snap target while the pad's aim button is held, aiming, with the option on
    bool snapping = false;
    if (!run) {
        f32 slow = std::exp(strength * kAssistSlowRate * dt);
        f32 strafeTurn = -strafe_;
        if (!aiming) {
            slow = (slow - 1.0f) * actor_.aimingHelperNoAimRotationFactor() + 1.0f;
            strafeTurn = strafeTurn * clamp01(actor_.aimingHelperNoAimStrafeFactor());
        }

        const f32 slowedYaw = yaw * slow;
        yaw = strafeTurn + slowedYaw;
        yawRate_ = ((1.0f / dt) * slowedYaw + yawRate_) * 0.5f;
        pitch = pitch * slow;
        f32 fraction = yaw / (yawRate_ * dt);
        pitchRate_ = ((1.0f / dt) * pitch + pitchRate_) * 0.5f;
        turnFactor_ = clamp01(fraction);

        // The pad's aim button (the binding +0x48's vt+4)
        const bool aimHeld = input.aimPadHeld;
        Universe* universe = Universe::instance();
        const bool noAssist = universe && universe->saves().optionBool("noAimingAssist", false);  // +0x10D3

        if (aiming && !noAssist && aimHeld) {
            snapping = true;
            f32 elapsed = snapTimer_;
            if (elapsed < dt) {
                if (snapHelper == nullptr) {
                    snapOn_ = false;
                } else {
                    snapOn_ = true;
                    snapTarget_ = ai.OBJ_ObjRefGet(snapHelper->object);
                }
            }

            const f32 t = elapsed / actor_.aimingHelperSnapTime();
            OBJ* snapObject = ai.SCR_ObjRefResolve(snapTarget_);
            AimingHelper* snapOf = snapObject ? instanceOf<AimingHelper>(snapObject) : nullptr;  // 0x100EB920

            if (snapOn_ && snapOf != nullptr && t <= 1.0f) {
                const f32 snapDistance = snapOf->distance();
                const f32 snapLimit = actor_.aimingHelperSnapDistance();
                const f32 speed = curveOr(actor_.aimingHelperSnapSpeed(), t, 0.0f);  // 0x100F41A0

                if (0.0f < speed && snapDistance < snapLimit) {
                    Gear::Vec2 vector;
                    snapOf->snapVector(&vector, centre, view->index);  // 0x102B2750
                    yaw = (vector.x * speed * (1.0f - t) + t * yawRate_) * dt;
                    pitch = (vector.y * speed * (1.0f - t) + t * pitchRate_) * dt;
                    if ((std::fabs(vector.x) < kSnapOnTarget && std::fabs(vector.y) < kSnapOnTarget) ||
                        (kSnapStickMoved < std::fabs(stick_.x) || kSnapStickMoved < std::fabs(stick_.y))) {
                        snapTimer_ = dt * 2.0f + snapTimer_;
                    }

                    rampYaw_ = 0;
                    rampPitch_ = 0;
                    targetsSet(0, 0);
                    yawRate_ = 0;
                    pitchRate_ = 0;
                }
            }

            snapTimer_ = dt + snapTimer_;
        }
    }

    if (!snapping) {
        snapTarget_ = nullptr;
        snapTimer_ = 0;
    }

    // The look (+0x198 / +0x19C): the pad's turn this frame (fmod 2π, in double) with the mouse's, before the
    // sensitivity
    look_.x = f32(std::fmod(double(yaw), kTwoPi));
    look_.y = f32(std::fmod(double(pitch), kTwoPi));

    // The mouse (FUN_10196E70: PlayerManager::controlInput's, the stick-free half)
    const Gear::Vec2 mouse = input.mouse;
    look_.x = look_.x - mouse.x * kMouseToRadians;
    look_.y = mouse.y * kMouseToRadians + look_.y;
    const f32 mask = clamp01(uturnMask_);
    const f32 smoothedYaw = (yaw - uturnMaskYaw_) * mask + uturnMaskYaw_;
    if (smoothedYaw != 0.0f) actor_.lastPadYawSet(smoothedYaw);  // +0xC14
    const f32 sensitivity = input.padSensitivity;  // ((pad sensitivity) - 50) * 0.012 + 1

    // The actor's yaw (+0x880) and pitch (+0x894) input (the +0x87C / +0x890 masks the network's replication
    // would read aren't kept)
    const f32 yawInput = (smoothedYaw - mouse.x * kMouseToRadians) * sensitivity;
    f32 pitchInput = (mouse.y * kMouseToRadians + pitch) * sensitivity;
    stickPrevious_ = stick_;

    // The front kick out (+0xE20, never set): the pitch pulled back inside m_Footkick_MinPitch .. MaxPitch
    if (actor_.kickOut()) {
        HumanPuppet* puppet = actor_.puppet();
        const Gear::Vec3 sight = puppet ? puppet->look() : actor_.object->sightGet();
        const f32 current = std::asin(sight.z);
        f32 limited = actor_.footkickMinPitch() * kDegreesToRadians;

        if (0.0f <= current - limited) limited = current;
        if (actor_.footkickMaxPitch() * kDegreesToRadians - limited < 0.0f)
            limited = actor_.footkickMaxPitch() * kDegreesToRadians;
        if (limited != current) {
            f32 correction = limited - current;
            const f32 step = actor_.footkickBlendSpeed() * dt;
            if (step < std::fabs(correction)) correction = (correction < 0.0f ? -1.0f : 1.0f) * step;
            pitchInput = f32(std::fmod(double(correction), kTwoPi));
        }
    }

    actor_.lookSet(yawInput, pitchInput);
}

f32 PlayerController::angleRemap(Gear::Vec3& stick, f32 length, bool aiming) {
    // 0x100EE740: the stick's angle from +X (degrees), folded to 0..90, through rotationPadValueFromAngle (0 without
    // the curve), unfolded; the stick is the vector of `length` along +X turned by that angle (MTH_VecRotate).
    // Returns the curve's value (the folded angle's), which scales the speed curves
    const RotationTweakData& tweak = actor_.rotationTweak();
    const Gear::Vec3 reference{length, 0.0f, 0.0f};
    const f32 degrees = vecAngle(reference, stick, kZ) * kRadiansToDegrees;
    const f32 absolute = std::fabs(degrees);
    f32 folded = absolute;

    if (90.0f < absolute) folded = 180.0f - absolute;
    const f32 value = curveOr(tweak.padValueFromAngle[aiming ? 1 : 0], folded, 0.0f);  // 0x100F3BA0 / 0x100F3F20
    f32 mapped = value;
    if (90.0f < absolute) mapped = 180.0f - value;
    const f32 sign = degrees < 0.0f ? -1.0f : 1.0f;
    stick = rotateCW(reference, sign * mapped * -kDegreesToRadians, kZ);

    return value;
}

}  // namespace Rabbids
