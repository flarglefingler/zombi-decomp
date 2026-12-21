#include <algorithm>
#include <cmath>

#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Behaviours/Player/PlayerFinishHim.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayableActorSenses (source): the player's actor, what it takes in and what it does with the controls.
// Two parts. The interactions (docs/player.md, Interactions): startInteraction picks the behaviour that
// runs a template's use (0x100E0190), currentInteraction and canSelectInteraction tell whether the
// interaction manager may select for the actor. The controller's input (docs/player.md, Movement and
// Behaviours): the move (moveInput, 0x100EEBC0), the walk's and the run's entity commands (0x100F5A50,
// 0x100F6020), the shot-release latch, the stick calibration, and the eye / speed answers the
// behaviours read.
//
// Was: playable_actor_interaction.cpp, playable_actor_explore.cpp
//
// Built with -ffp-contract=off (engine/CMakeLists.txt): the DLL's SSE arithmetic, no fused multiply-adds.

namespace Rabbids {

// rabbids::PlayableActor's interactions (docs/player.md, Interactions): the start of a template's
// use, the current interaction, whether the manager may select for the actor.
namespace {
// OBJ_MDFGet's type for an object's AI instances (component class 0x45: 69, AI)
constexpr i64 kAiComponentClass = 0x45;

// The interactive template types (m_InteractiveTemplateType, +0x30) that startInteraction (0x100E0190)
// tells apart; the others (a door's callback, 0, and a crouch area, 2) use the default
constexpr u32 kTemplateLadderCallback = 1;
constexpr u32 kTemplateSlideArea = 3;
constexpr u32 kTemplateObstacleLow = 4;
constexpr u32 kTemplateDoorLock = 5;
constexpr u32 kTemplateFinishHim = 6;
constexpr u32 kTemplateExtraction = 7;
constexpr u32 kTemplateMountedGun = 8;

// 0x100D8E20: the object's first AI instance (OBJ_MDFGet, class 0x45) of class rabbids::Ladder
Ladder* ladderOf(OBJ* object) {
    if (!object) return nullptr;

    for (i64 i = 0;; i++) {
        MDF* instance = g_AIFunctionTable->OBJ_MDFGet(object, kAiComponentClass, i);
        if (!instance) return nullptr;

        if (auto* ladder = dynamic_cast<Ladder*>(g_ai_EngineInterface->modelGet(instance))) return ladder;
    }
}
}  // namespace

void PlayableActor::startInteraction(InteractiveTemplate* interactiveTemplate) {
    // 0x100E0190: by the template's type (+0x30). The behaviour started directly, its handle kept
    // (+0xE44), the template the current one (+0xE40)
    if (!interactiveTemplate) return;

    BehaviourHandle handle;
    switch (interactiveTemplate->type()) {
        case kTemplateObstacleLow: {
            // An ObstacleLow: behaviour 0x4B (0x100D8650) on the object's AI instance of that
            // class (0x100D8F60, the template itself here)
            auto* obstacle = static_cast<ObstacleLow*>(interactiveTemplate);
            startDirect(handle, std::make_unique<BehaviourObstacle>(obstacle));

            break;
        }
        case kTemplateSlideArea: {
            // A SlideArea: behaviour 0x49 (0x100D88D0) on the object's AI instance of that class
            // (0x100D90A0, the template itself here)
            auto* slideArea = static_cast<SlideArea*>(interactiveTemplate);
            startDirect(handle, std::make_unique<BehaviourSlide>(slideArea));

            break;
        }
        case kTemplateLadderCallback: {
            // A ladder's callback: behaviour 0x44 (0x100D8610) with the ladder and the callback when
            // the ladder is unfolded (its top callback's vt+0xA0, 0x100E0730), else the walk-in 0x34
            // (0x100D8980, 0x100E27C0: a type 3's top, whose use unfolds it)
            Ladder* ladder = ladderOf(interactiveTemplate->object);
            if (!ladder) break;

            if (ladder->up().reachPosition()) {
                startDirect(handle, std::make_unique<BehaviourLadder>(
                                        ladder, static_cast<InteractiveCallback*>(interactiveTemplate)));
            } else {
                startDirect(handle, std::make_unique<BehaviourInteraction>(interactiveTemplate));
            }

            break;
        }
        case kTemplateDoorLock: {
            // A door lock's callback (a commode's): behaviour 0x4C (0x100D8890) with the door's
            // first commode (0x100DF3C0 on the AI of class rabbids::Door of the template's object,
            // 0x100A6800) and the template
            Door* door = interactiveTemplate->object ? instanceOf<Door>(interactiveTemplate->object) : nullptr;
            DoorBlocker* commode = door ? door->commode() : nullptr;
            if (!commode) break;

            startDirect(handle, std::make_unique<BehaviourCommode>(
                                    commode, static_cast<InteractiveCallback*>(interactiveTemplate)));

            break;
        }
        case kTemplateFinishHim: {
            // A zombie's finishing blow (its m_finishHimCallback): behaviour 0x53 (0x100D87F0: the
            // actor's table's, or the class 0x1031AC84) with the template (0x100E2770)
            std::unique_ptr<Behaviour> created = playerBehaviourTable().create(kBehaviourFinishHim);
            std::unique_ptr<BehaviourFinishHim> finishHim;
            if (auto* fromTable = dynamic_cast<BehaviourFinishHim*>(created.get())) {
                created.release();
                finishHim.reset(fromTable);
            } else {
                finishHim = std::make_unique<BehaviourFinishHim>();
            }

            finishHim->templateSet(interactiveTemplate);
            startDirect(handle, std::move(finishHim));
            break;
        }
        case kTemplateMountedGun: {
            // 0x100E0190: a mounted gun enters 0x5B; an occupied/unavailable one uses 0x34.
            MountedWeapon* gun = instanceOf<MountedWeapon>(interactiveTemplate->object);
            if (gun && canDo(kBehaviourMountedWeapon, true) && !isRunning(kBehaviourMountedWeapon)) {
                startDirect(handle, std::make_unique<BehaviourMountedWeapon>(interactiveTemplate, gun));
            } else {
                startDirect(handle, std::make_unique<BehaviourInteraction>(interactiveTemplate));
            }

            break;
        }
        case kTemplateExtraction: {
            // 0x100E0190 → 0x100D8790 / 0x100E2710: extraction, with the zombie's doctor flag.
            const auto* zombie =
                interactiveTemplate->object ? instanceOf<BunnyActor>(interactiveTemplate->object) : nullptr;
            startDirect(handle,
                        std::make_unique<BehaviourExtractVirucide>(interactiveTemplate, zombie && zombie->d2e()));

            break;
        }
        default:
            // A crouch area's type 2, a door's callback (0) and the others: 0x34 (0x100D8980), or
            // 0x35 (0x100D89E0) with the template's vt+0xE8, the template set on it (0x100E27C0)
            if (!interactiveTemplate->interaction35()) {
                startDirect(handle, std::make_unique<BehaviourInteraction>(interactiveTemplate));
            } else {
                startDirect(handle, std::make_unique<BehaviourInteraction35>(interactiveTemplate));
            }

            break;
    }

    interaction_.assign(handle.record());  // 0x100942F0
    currentTemplate_ = interactiveTemplate;
    currentTemplateLife_ = interactiveTemplate ? interactiveTemplate->life() : std::weak_ptr<const char>();
}

InteractiveTemplate* PlayableActor::currentInteraction() {
    // 0x100E00D0: the template while its behaviour hasn't ended for good (0x100DC160 ->
    // 0x1025D6A0); else the handle let go, none (+0xE40 stays)
    if (!interaction_.null() && !interaction_.endedForGood()) return currentTemplate_;

    interaction_.release();

    return nullptr;
}

bool PlayableActor::canSelectInteraction() {
    // 0x100DD070 (no DRC app 7: no DRC); the paired action 0x3D (BehaviourPairedPlayer) or the backpack's 0x43
    // (BehaviourBackpack) running holds the choice back
    if (isRunning(kBehaviourPairedPlayer) || isRunning(kBehaviourBackpack)) return false;
    if (!interactionsAllowed_) return false;

    return currentInteraction() == nullptr;
}

// rabbids::PlayableActor's controller input (the move 0x100EEBC0 and the look 0x100EFA70), the
// walk's and the run's commands (0x100F5A50, 0x100F6020) and the arrival tests the behaviours use.
// docs/player.md, Movement and Behaviours.
namespace {
// The Y and Z axes: DAT_1035C0DC / C0E8
constexpr Gear::Vec3 kY{0, 1, 0};
constexpr Gear::Vec3 kZ{0, 0, 1};

constexpr f32 kDegreesPerRadian = 57.295776f;
constexpr f32 kRadiansPerDegree = 0.017453292f;
constexpr f32 kPi = 3.1415927f;
constexpr f32 kTinyValue = 1e-7f;  // the guard below which a length or a difference counts as zero

// The move's tuning (0x100EEBC0)
constexpr f32 kStickDeadZone = 0.2f;            // a stick axis below this reads as 0
constexpr f32 kRunMinStickLength = 0.8f;        // the run needs a stick at least this long
constexpr f32 kRunMinPadDefault = 0.1f;         // runMinPadInputToConsiderStrafing of 0 reads as this
constexpr f32 kRunUTurnStrafeAngle = -0.3f;     // a run strafe angle below this is a U-turn
constexpr f32 kStoppedSpeedFactor = 0.01f;      // a speed factor below this is the body stopping
constexpr f32 kAccelScaleSlewPerSecond = 4.0f;  // the steering's acceleration scale slews at 4/s
constexpr f32 kTimerSinceMovedMax = 1.0f;       // the time since the body started moving this way, up to 1 s
constexpr f32 kQuarterTurnDegrees = 90.0f;      // the stick's angle is folded into 0..90 degrees
constexpr f32 kHalfTurnDegrees = 180.0f;        // (and unfolded back around 180)
constexpr f32 kFullTurnDegrees = 360.0f;        // the calibration curve's angle, 0 to 360

// The shot-release latch's signal list: 6012 (0x177C), read by 0x100DD0E0
constexpr i64 kShotReleaseSignalList = 0x177C;

// The walk's and the run's sight and look (0x100F5A50 / 0x100F6020): the body turned by the yaw
// input (cos / sin on its X and Y axes), the look taken into the body's frame (the matrix's
// transpose, 0x100246B0), pitched by the pitch input about X (FUN_10301500), and back through the
// turned axes, normalised. Both are exact.
void turnCommand(EntityCommand& command, const Gear::Mat4& body, Gear::Vec3 look, f32 yaw, f32 pitch) {
    const f32* frame = body.m;
    Gear::Vec3 lookInBody{frame[1] * look.y + frame[0] * look.x + frame[2] * look.z,
                          frame[5] * look.y + frame[4] * look.x + frame[6] * look.z,
                          frame[9] * look.y + frame[8] * look.x + frame[10] * look.z};
    const f32 cosYaw = std::cos(yaw);
    const f32 sinYaw = std::sin(yaw);
    const Gear::Vec3 turnedX{frame[4] * sinYaw + frame[0] * cosYaw, frame[5] * sinYaw + frame[1] * cosYaw,
                             frame[6] * sinYaw + frame[2] * cosYaw};
    const Gear::Vec3 turnedY{frame[4] * cosYaw - frame[0] * sinYaw, frame[5] * cosYaw - frame[1] * sinYaw,
                             frame[6] * cosYaw - frame[2] * sinYaw};
    const Gear::Vec3 turnedZ{frame[8], frame[9], frame[10]};

    command.sight.direction(turnedY);
    command.sight.exact = true;  // +0x80

    lookInBody = rotateCW(lookInBody, pitch * -1.0f, {1, 0, 0});
    const Gear::Vec3 lookWorld{turnedY.x * lookInBody.y + turnedX.x * lookInBody.x + turnedZ.x * lookInBody.z,
                               turnedY.y * lookInBody.y + turnedX.y * lookInBody.x + turnedZ.y * lookInBody.z,
                               turnedY.z * lookInBody.y + turnedX.z * lookInBody.x + turnedZ.z * lookInBody.z};
    const f32 inverseLength =
        1.0f / std::sqrt((lookWorld.y * lookWorld.y + lookWorld.x * lookWorld.x) + lookWorld.z * lookWorld.z);

    command.look.direction({lookWorld.x * inverseLength, lookWorld.y * inverseLength, lookWorld.z * inverseLength});
    command.look.exact = true;  // +0xB4
}

// The move part: stay for a zero move (0x1025A5D0), else a relative move at its length
void moveCommand(EntityCommand& command, Gear::Vec3 velocity) {
    if (velocity.x == 0.0f && velocity.y == 0.0f && velocity.z == 0.0f) {
        command.stay();
    } else {
        command.relativeMove(velocity);
        command.speed.value1(std::sqrt((velocity.y * velocity.y + velocity.x * velocity.x) + velocity.z * velocity.z));
    }
}
}  // namespace

void PlayableActor::walkCommand() {
    // 0x100F5A50. (The controller's modes 3 and 4, +0x1A0, take the yaw and pitch from a pad's
    // stick or from +0x198 / +0x19C: not the keyboard and mouse.)
    EntityCommand command;
    Gear::Vec3 velocity = moveVelocity_;  // +0x864
    if (isRunning(kBehaviourCrouched)) {
        velocity = velocity * m_Crouch_SpeedFactor;  // Crouched: × m_Crouch_SpeedFactor (+0x8E4)
    }

    moveCommand(command, velocity);

    Gear::Mat4 body;
    object->matrixGetM44(&body);  // vt+0x3C
    const Gear::Vec3 look = puppet_ ? puppet()->look() : Gear::Vec3{body.m[4], body.m[5], body.m[6]};
    turnCommand(command, body, look, yaw_, pitch_);
    command.f50 = 2;
    commandSubmit(command);
}

void PlayableActor::runCommand() {
    // 0x100F6020: the walk's, without the crouch's factor (the sight before the move)
    EntityCommand command;
    Gear::Mat4 body;
    object->matrixGetM44(&body);

    const Gear::Vec3 look = puppet_ ? puppet()->look() : Gear::Vec3{body.m[4], body.m[5], body.m[6]};
    turnCommand(command, body, look, yaw_, pitch_);
    moveCommand(command, moveVelocity_);
    command.f50 = 2;
    commandSubmit(command);
}

Gear::Vec3 PlayableActor::eye() const {
    // vt+0x5C (0x100534E0): the puppet's vt+0xF0, its cached CamProp1 position (+0x708); the
    // object's position without one
    if (!puppet_) return object->posGet();

    const Gear::Mat4& head = puppet()->headFrameCached();

    return {head.m[12], head.m[13], head.m[14]};
}

f32 PlayableActor::maxSpeed() const { return puppet_ ? puppet()->maxSpeed() : 0.0f; }

// Left whole on purpose (about 150 lines): cutting it at its seams (the stick's calibration and dead zone, the axis
// conversion, the blend, the run and strafe decision, the direction, the speed factor, the acceleration slew) was
// tried and the compiler then lays out the stick's arithmetic differently (other float operations in this
// -ffp-contract=off unit), so the function stays one piece, in paragraphs.
void PlayableActor::moveInput(f32 dt, const ControlInput& controlInput) {
    // 0x100EEBC0 (its first argument, 1 from the explore state and state 8: may run). The stick is in
    // the body's frame: x right, y forward.
    HumanPuppet& puppet = *this->puppet();
    const bool canRun = true;
    const MoveTweakData& tweak = tweak_;
    const bool canMove = true;  // FUN_100F38C0

    // FUN_100EC380: the Fly cheat's combination (0x100DD180: action 1, LB and RB, with m_CheatMode_Fly) blocks
    // the run and the U-turn while it is held and, every frame, tells the first-person puppet (vt+0xDC, 0x10072530)
    // whether the steering runs unbound: 3D, without the DYN. Its selector over the Cheat menu's list of objects
    // (+0x64: three lines of text and a teleport to the chosen one) has no list to show, nothing fills it
    // (docs/debug_features.md, Fly); with the flag off the whole function is the one false and a vt+0xDC(0) that
    // finds nothing to undo
    const bool blocked = cheatFlyHeld(manager());
    if (HumanPuppet* firstPerson = static_cast<HumanPuppet*>(puppet.puppetOfKind(0))) {
        if (blocked || firstPerson->unbound()) firstPerson->unboundSet(blocked);
    }

    const bool runAllowed = canRun && !blocked;
    rawStick_ = {};
    Gear::Vec3 stick = controlInput.stick;

    // 0x100E3290 (m_MoveTweaks' CalibrationCurve, profile 0: none in PC_Actor.reflx, so 1)
    const f32 calibration = calibrationFactor(tweak_.calibration, stick);
    stick = {stick.x * calibration, stick.y * calibration, stick.z * calibration};
    if (!canMove) {
        stick = {};
    } else {
        rawStick_ = stick;
        if (std::fabs(stick.x) < kStickDeadZone) stick.x = 0;
        if (std::fabs(stick.y) < kStickDeadZone) stick.y = 0;
    }

    // The stick's angle from the X axis, folded into 0..90°, through the axis conversion curve
    // (it pulls the stick toward the nearest axis), unfolded
    const f32 stickLength = std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);
    const Gear::Vec3 reference{stickLength, 0, 0};
    const f32 angle = vecAngle(reference, stick, kZ) * kDegreesPerRadian;
    const f32 absAngle = std::fabs(angle);
    f32 foldedAngle = absAngle;

    if (kQuarterTurnDegrees < absAngle) foldedAngle = kHalfTurnDegrees - absAngle;
    foldedAngle = evalCurve(tweak.axeConvertionFromPadAngle, foldedAngle, 0.0f);
    if (kQuarterTurnDegrees < absAngle) foldedAngle = kHalfTurnDegrees - foldedAngle;
    stick = rotateCW(reference, (0.0f <= angle ? 1.0f : -1.0f) * foldedAngle * -kRadiansPerDegree, kZ);

    // Each axis blends toward the input at BlendOnJoyForMove per second (a zero blend snaps)
    const f32 blend = std::fmin(1.0f, tweak.blendOnJoyForMove * dt);
    blendX_ = blendX_ == 0.0f ? stick.x : (stick.x - blendX_) * blend + blendX_;
    blendY_ = blendY_ == 0.0f ? stick.y : (stick.y - blendY_) * blend + blendY_;
    stick.x = blendX_;
    stick.y = blendY_;
    blendedStick_ = stick;  // the 5th argument 0x100EEBC0 gives back: the look input's move stick

    f32 magnitude = std::sqrt(stick.x * stick.x + stick.y * stick.y + stick.z * stick.z);
    const f32 maxSpeed = puppet.maxSpeed();
    uturn_ = false;
    const f32 fromForward = vecAngle(stick, kY, kZ);  // positive when the stick is right of forward

    // Running: a full stick, pushed forward, with the run action held
    run_ = false;
    if (kRunMinStickLength <= magnitude && tweak.runYmaxValue < blendY_) {
        shotReleaseLatch(true);  // 0x100EF10B: the result is not used
        run_ = controlInput.run;
    }

    // 0x100EEBC0: the U-turn action (V, action 32) just pressed (held and changed), not in deep
    // water (0x10273F60 on the puppet of kind 0, vt+0x94(0)) and unblocked (FUN_100EC380); the
    // run-strafe branch below asks for it too
    const Puppet* kindZero = puppet.puppetOfKind(0);
    const bool deepWater = kindZero && kindZero->inDeepWater();
    if (!deepWater && controlInput.uturn && !blocked) uturn_ = true;

    f32 strafe = 0;
    if (!runAllowed || !run_) {
        run_ = false;
        strafe = evalCurve(tweak.strafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
    } else {
        f32 minPad = tweak.runMinPadInputToConsiderStrafing;
        if (minPad == 0.0f) minPad = kRunMinPadDefault;

        if (minPad < magnitude) {
            strafe = evalCurve(tweak.runStrafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
            if (strafe < kRunUTurnStrafeAngle) {
                strafe = 0;
                uturn_ = true;
            }
        }

        magnitude = 1.0f;
    }

    f32 padSpeed = evalCurve(tweak.speedCoefFromPad, magnitude, magnitude) * maxSpeed;
    const Gear::Vec3 local = rotateCW(kY, (fromForward < 0.0f ? -1.0f : 1.0f) * strafe, kZ) * magnitude;
    f32 modifiers = 1.0f;

    for (f32 modifier : speedModifiers_) modifiers *= modifier;
    modifiers *= padSpeed;

    // The body's velocity (vt+0x70) and whether it's on the ground (vt+0xCC)
    Gear::Vec3 velocity = puppet.steeringVelocity();
    velocity.z = 0;
    const f32 horizontalSpeed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y);
    const bool inAir = !puppet.onGround();
    Gear::Vec3 direction;

    if (kTinyValue < std::fabs(local.x) || kTinyValue < std::fabs(local.y) || kTinyValue < std::fabs(local.z)) {
        const Gear::Vec3 right = puppet.right();
        const Gear::Vec3 sightAxis = puppet.sight();
        const Gear::Vec3 world = right * local.x + sightAxis * local.y;

        direction = world * (1.0f / std::sqrt(world.x * world.x + world.y * world.y + world.z * world.z));
    }

    // The time since the body started moving this way, up to 1 s
    if (inAir || std::fabs(horizontalSpeed) <= kTinyValue || Gear::dot(velocity, direction) < 0.0f) {
        timerSinceMoved_ = 0;
    } else {
        timerSinceMoved_ += dt;
        if (kTimerSinceMovedMax - timerSinceMoved_ < 0.0f) timerSinceMoved_ = kTimerSinceMovedMax;
    }

    // The angle between the sight (horizontal) and the direction
    Gear::Vec3 sight = puppet.sight();
    sight.z = 0;
    if (std::fabs(sight.x) <= kTinyValue && std::fabs(sight.y) <= kTinyValue) sight = direction;

    const f32 lengths = Gear::dot(sight, sight) * Gear::dot(direction, direction);
    f32 strafeAngle;
    if (-lengths < 0.0f) {
        const f32 cosine = Gear::dot(sight, direction) / std::sqrt(lengths);
        if (cosine < 1.0f) {
            strafeAngle = -1.0f < cosine ? std::acos(cosine) : kPi;
        } else {
            strafeAngle = 0.0f;
        }
    } else {
        strafeAngle = std::acos(0.0f);
    }

    f32 speed = evalCurve(tweak.speedFactorFromStrafeAngle, strafeAngle, 1.0f) * modifiers;
    const f32 depth = puppet.waterDepth();
    if (depth <= 0.0f) {
        if (inAir) {
            speed *= tweak.speedFactorInAir != 0.0f ? tweak.speedFactorInAir : 1.0f;
        } else {
            speed *= evalCurve(tweak.speedCoefFromTimerSinceMoved, timerSinceMoved_, 1.0f);
        }
    } else {
        speed *= evalCurve(tweak.speedFactorInWater, depth, 1.0f);
    }

    // The steering's acceleration scale slews at 4/s toward 0.3 in the air
    f32 target = 1.0f;
    if (inAir) {
        target = tweak.frictionCoefInAir != 0.0f ? tweak.frictionCoefInAir : 1.0f;
    } else if (speed < kStoppedSpeedFactor) {
        target = tweak.frictionCoefStoppingOnGround != 0.0f ? tweak.frictionCoefStoppingOnGround : 1.0f;
    }

    const f32 current = puppet.accelScale();
    const f32 difference = target - current;
    if (kTinyValue < std::fabs(difference)) {
        f32 step = std::fabs(difference);
        if (dt * kAccelScaleSlewPerSecond - step < 0.0f) step = dt * kAccelScaleSlewPerSecond;

        puppet.accelScaleSet(step * (difference < 0.0f ? -1.0f : 1.0f) + current);
    }

    // High-FPS movement (ours). Keep the distance of a 60 Hz ground input on shorter
    // frames. The override expires at frameEnd, so physics, vaults and AI keep real dt.
    constexpr f32 kMovementFrame = 1.0f / 60.0f;
    if (!inAir && !blocked && speed > 0.0f && dt > 0.0f && dt < kMovementFrame) {
        const f32 factor = kMovementFrame / dt;
        speed *= factor;
        puppet.steeringMutable().maxSpeedOverrideSet(maxSpeed * factor);
    }
    moveVelocity_ = direction * speed;
}

bool PlayableActor::shotReleaseLatch(bool start) {
    // 0x100DD0E0. The puppet's (vt+0xA8(0)) signal list 6012 (0x177C: authored on 15 animations of
    // 0.77 to 1.67 s, among them the Remington 870's shot, action 40; the weapon switches also wait
    // on it, inventory.md)
    HumanPuppet* humanPuppet = puppet();
    const bool live = humanPuppet && humanPuppet->signalNow(kShotReleaseSignalList);
    if (!shotLatchSeen_) {
        shotLatchSeen_ = live;
        if (!live) return false;
    }

    shotLatchNow_ = !live;
    if (!live && !shotLatchReleased_ && start) {
        // The release (0x100D8570 -> 0x10253DA0) into a handle let go at once (0x10024360)
        BehaviourHandle handle;
        startResumable(handle, kBehaviourShootRelease);
        shotLatchReleased_ = true;

        return true;
    }

    return false;
}

f32 PlayableActor::calibrationFactor(MathCurve* curve, const Gear::Vec3& stick) {
    // 0x100E3290 (the move's) and 0x100E33B0 (the look's): 1 unless the stick isn't null (either axis above 1e-7)
    // and the tweak has a curve; then the curve at the stick's direction's angle from X (the unit 2D direction
    // through FUN_10300540 about Z), in degrees, 0 to 360
    if (kTinyValue < std::fabs(stick.x) || kTinyValue < std::fabs(stick.y)) {
        const f32 length = std::sqrt(stick.y * stick.y + stick.x * stick.x);
        const f32 inverse = 1.0f / length;
        const Gear::Vec3 direction{inverse * stick.x, inverse * stick.y, inverse * 0.0f};
        const f32 angle = vecAngle(direction, {1, 0, 0}, kZ);
        f32 degrees = angle * kDegreesPerRadian;

        if (angle < 0.0f) degrees = degrees + kFullTurnDegrees;
        if (curve) return g_AIFunctionTable->MTH_FloatCurve(curve, degrees);
    }

    return 1.0f;
}

f32 PlayableActor::aimRotationCoef() const { return weaponInUse_ ? weaponInUse_->aimRotationCoef() : 1.0f; }

}  // namespace Rabbids
