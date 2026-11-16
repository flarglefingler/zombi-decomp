#include "Rabbids/Behaviours/Player/PlayerPosture.h"

#include <cmath>
#include <cstdio>

#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Gameplay/Traversal/slide_area.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

// PlayerPosture (source): the four posture behaviours of the player (see PlayerPosture.h for what each one does).
//   BehaviourCrouchIn  (0x45)  walks into the crouch area and starts the crouch
//   BehaviourCrouched  (0x46)  keeps the crouch until the headroom test passes
//   BehaviourSlide     (0x49)  walks to the slide area, then plays the slide-under action
//   BehaviourSleep     (0x4A)  the bed's sleep: fade, refill, snapshot and save
// Was: behaviour_crouch_in.cpp, behaviour_crouched.cpp, behaviour_slide.cpp, behaviour_sleep.cpp (folded together in
// wave 4; each part keeps its own comments, addresses and markers).

namespace Rabbids {

namespace {

// Sound items of the player's actor: the effects kit (rank 0) and the voice kit (rank 1)
constexpr i32 kEffectsKit = 0;
constexpr i32 kVoiceKit = 1;
constexpr i32 kSoundCrouchFoley = 74;  // PC_Fol_Crouch (effects kit)
constexpr i32 kSoundCrouchVoice = 14;  // ONO_EFF_CROUCH (voice kit)

// The puppet's soft collision excludes the custom bits 2 | 4 while the player is walking into a crouch or slide area
// (vt+0xE0 -> 0x100130C0)
constexpr u32 kPostureSoftColBits = 6;

// The weapon's lowering speed the interactions ask for (0x100E5A40: 52 Weapon_StandToCrouch, 49 for the slide)
constexpr f32 kLowerWeaponSpeed = 1.5f;

// Crouch-in
constexpr f32 kCrouchPointNudge = 0.1f;    // the point is 0.1 m into the crawl direction
constexpr f32 kCrouchLookAhead = 3.0f;     // the view pitches toward a point 3 m ahead of the anchor
constexpr f32 kCrouchInGiveUpTime = 1.0f;  // after 1 s without arriving it gives up and stands
constexpr f32 kPi = 3.1415927f;            // the view's pitch rate (rad/s)

// Crouched
constexpr i32 kCrouchAreaTemplateType = 2;      // the AI manager's templates of type 2 are the crouch areas
constexpr f32 kNearestStart = 3.402822e+38f;    // the nearest-area search's starting squared distance
constexpr u32 kWeaponDisabledCrouched = 4;      // +0xDE8 bit 4: the weapon is disabled for being crouched
constexpr i32 kCrouchedStateWatchHeadroom = 0;  // finding the area, testing the headroom
constexpr i32 kCrouchedStateStandUp = 1;        // the headroom test passed: stand up and end

// Slide
constexpr i32 kSlideStateWalkIn = 0;      // walking to the point before the area
constexpr i32 kSlideStateSlide = 1;       // the slide-under action is playing
constexpr f32 kSlideLookBeyond = 6.0f;    // the view pitches toward a point 6 m beyond the area's object
constexpr f32 kSlideLoweredRatio = 0.7f;  // the weapon's lowering counts as done past 0.7 of its action
constexpr f32 kHalfPi = 1.5707964f;       // the view's levelling rate after the slide (rad/s)

// The generic action the slide asks for: 349 Interaction_SlideUnder (0x1025BF90)
constexpr i32 kSlideUnderGenericAction = 0x100000A;

// Shared by the crouch-in and the slide (both build the same walk-to-the-point command)
constexpr f32 kGoToTolerance = 0.0001f;          // the command's arrival distance (1e-4 m)
constexpr f32 kMaxSpeedMinimum = 0.0001f;        // below it the maximum speed counts as zero
constexpr f32 kStandingReachTolerance = 0.001f;  // reached the point when standing (1e-3 m)
constexpr f32 kPathReachFactor = 0.2f;           // the arrival's path tolerance: 0.2 of the speed's ratio
constexpr f32 kOneDegree = 0.0174533f;           // the sight is snapped when more than 1 degree off
constexpr f32 kSlideFacingTolerance = 0.2f;      // the slide's walk-in also needs the facing within 0.2 rad

// Sleep
constexpr i32 kSleepActionSet = 3;    // the player's controller's action set while sleeping (0x10196A90)
constexpr i32 kBedShelterLevel = 20;  // the macro map's shelter when the bed saves (0x10215A10(0x14))

f32 moveToward0(f32 to, f32 maxStep) {
    // FUN_100113D0(0, to, maxStep)
    if (maxStep < std::fabs(to - 0.0f)) {
        return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    }

    return to;
}

}  // namespace

void BehaviourCrouchIn::enter(bool) {
    // 0x100F70D0
    PlayableActor& actor = *actor_;
    area_ = actor.crouchArea();  // +0xC90
    HumanPuppet* puppet = actor.puppet();
    if (puppet) puppet->requestCrouch();  // vt+0x168
    actor.lowerWeapon(kLowerWeaponSpeed);  // 0x100E5A40: 52 Weapon_StandToCrouch

    // PC_Fol_Crouch (74, the effects) and ONO_EFF_CROUCH (14, the voice), into local lists
    SoundInstanceList foley{{0}, 0};
    SoundInstanceList voice{{0}, 0};
    actor.playSound(kSoundCrouchFoley, foley, -1, -1, kEffectsKit);
    actor.playSound(kSoundCrouchVoice, voice, -1, -1, kVoiceKit);
    timer_ = 0.0f;

    // The puppet's soft collision excludes the custom bits 2 | 4 (vt+0xE0 -> 0x100130C0)
    if (puppet) puppet->softColGet()->excludedSet(kPostureSoftColBits, 0);
}

i32 BehaviourCrouchIn::update(f32 dt, bool abort) {
    // 0x100FDB70
    if (!area_) return kFailed;
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();

    // The point: the area's anchor on the ground (−0.9, vt+0x60), 0.1 m into the crawl direction
    Gear::Vec3 point = area_->point();  // vt+0x70
    point.z = point.z - area_->pointHeight();
    Gear::Vec3 direction = area_->direction();  // vt+0x6C: Y'
    if (1e-07f < std::fabs(direction.x) || 1e-07f < std::fabs(direction.y) || 1e-07f < std::fabs(direction.z)) {
        const f32 invLength =
            1.0f / std::sqrt((direction.y * direction.y + direction.x * direction.x) + direction.z * direction.z);
        direction = {direction.x * invLength, direction.y * invLength, direction.z * invLength};
    }

    const Gear::Vec3 crawl{direction.x * -1.0f, direction.y * -1.0f, direction.z * -1.0f};  // the crawl direction
    Gear::Vec3 side{1, 0, 0};                                                               // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(crawl.z) - 1.0f)) {
        const f32 negX = crawl.x * -1.0f;
        const f32 invLength = 1.0f / std::sqrt(crawl.y * crawl.y + negX * negX);
        side = {crawl.y * invLength, negX * invLength, invLength * 0.0f};
    }

    const Gear::Vec3 up{side.y * crawl.z - side.z * crawl.y, side.z * crawl.x - side.x * crawl.z,
                        side.x * crawl.y - side.y * crawl.x};
    point = {point.x + crawl.x * kCrouchPointNudge, point.y + crawl.y * kCrouchPointNudge,
             crawl.z * kCrouchPointNudge + point.z};

    // The view pitches toward 3 m ahead of the anchor (from the eye) at most π rad/s, about the
    // actor's X
    const Gear::Vec3 anchor = area_->point();
    const Gear::Vec3 lookPoint{anchor.x - direction.x * kCrouchLookAhead, anchor.y - direction.y * kCrouchLookAhead,
                               anchor.z - direction.z * kCrouchLookAhead};
    const Gear::Vec3 eye = actor.eye();  // vt+0x5C
    Gear::Vec3 toLook{lookPoint.x - eye.x, lookPoint.y - eye.y, lookPoint.z - eye.z};
    Gear::Mat4 actorMatrix;

    actor.object->matrixGetM44(&actorMatrix);
    Gear::Vec3 currentLook = puppet ? puppet->look() : Gear::Vec3{actorMatrix.m[4], actorMatrix.m[5], actorMatrix.m[6]};
    if (1e-07f < std::fabs(toLook.x) || 1e-07f < std::fabs(toLook.y) || 1e-07f < std::fabs(toLook.z)) {
        const f32 invLength = 1.0f / std::sqrt((toLook.y * toLook.y + toLook.x * toLook.x) + toLook.z * toLook.z);
        toLook = {invLength * toLook.x, toLook.y * invLength, invLength * toLook.z};
        const f32 pitchDiff = std::asin(currentLook.z) - std::asin(toLook.z);
        if (1e-07f < std::fabs(pitchDiff)) {
            const Gear::Vec3 actorX{actorMatrix.m[0], actorMatrix.m[1],
                                    actorMatrix.m[2]};  // the actor object's vt+0x24
            currentLook = rotateCW(currentLook, moveToward0(pitchDiff, dt * kPi), actorX);  // FUN_103016D0
        }
    }

    // The command: to the point within 1e-4, arriving at the current speed's share of the
    // maximum (the area's vt+0x64 is −1), cruising at the maximum; facing the crawl direction (not
    // at once) with the area's up; the look
    f32 arriveRatio = area_->approachSpeedRatio();
    if (arriveRatio < 0.0f) {
        arriveRatio = actor.maxSpeed() <= kMaxSpeedMinimum ? 0.0f : actor.speed() / actor.maxSpeed();
    }

    EntityCommand command;
    CommandSpeed arriveSpeed;
    arriveSpeed.factor2(arriveRatio);
    command.goTo(point, kGoToTolerance, arriveSpeed);  // 0x1025A420
    command.speed.factor2(1.0f);
    command.sight.direction(crawl);
    command.sight.up = up;  // 0x1025A4A0
    command.look.direction(currentLook);
    actor.commandSubmit(command);

    bool arrived;
    if (arriveRatio == 0.0f) {
        arrived = actor.reached(point, up, kStandingReachTolerance);
    } else {
        const Gear::Vec3 pathPrev{point.x - crawl.x, point.y - crawl.y, point.z - crawl.z};
        const Gear::Vec3 pathNext{crawl.x + point.x, crawl.y + point.y, crawl.z + point.z};
        arrived = actor.reachedOnPath(pathPrev, point, pathNext, up, arriveRatio * kPathReachFactor);
    }

    i32 result;
    if (!arrived) {
        result = kCrouchInGiveUpTime < timer_ ? kFailed : kRunning;  // gives up after 1 s
    } else {
        if (!actor.facing(crawl, kOneDegree)) {
            // More than 1° off: the actor object's sight and banking set (vt+0x30); the puppet's
            // +0xD4 too ([I] its reader isn't traced)
            actor.object->sightBankingSet(&crawl, &up);
        }

        // (the command's look set to v after the submit: never used)
        if (puppet) puppet->standTestRequest();  // vt+0x170
        result = kDone;
    }

    if (abort) result = kAborted;
    timer_ = timer_ + dt;
    return result;
}

i32 BehaviourCrouchIn::stop(i32 reason) {
    // 0x100F93D0
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (reason == kDone) {
        BehaviourHandle crouchedHandle;
        actor.startResumable(crouchedHandle, BehaviourCrouched::kSlotId);  // 0x100F4550: Crouched
    } else {
        // Gave up (2) or aborted (3): stand up, out of the area; the weapon raised only for 2
        // (docs/known-bugs.md)
        if (puppet) {
            puppet->standTestRequest();  // vt+0x170
            puppet->requestStand();      // vt+0x16C
        }

        actor.crouchAreaClear();  // 0x100DD6E0
        if (reason == kFailed) actor.raiseWeapon(true);
    }

    // The soft collision's excluded bits 6 cleared, then exit (nothing)
    if (puppet) puppet->softColGet()->excludedSet(0, kPostureSoftColBits);
    exit(reason == kAborted);
    return reason;
}

// behaviour_crouched.cpp was not on CMake's -ffp-contract=off list (the rest of this file is): its code keeps the
// contraction it was built with, so `areaFind`'s sum of squares stays a fused multiply-add
#pragma clang fp contract(on)

void BehaviourCrouched::enter(bool) {
    // 0x100F7070: the weapon disabled for being crouched (+0xDE8 bit 4; the RELOAD prompt
    // refreshed as 0x100594B0 does, inline)
    PlayableActor& actor = *actor_;
    area_ = actor.crouchArea();  // +0xC90
    state_ = kCrouchedStateWatchHeadroom;
    raise_ = true;
    actor.weaponFlagsSet(kWeaponDisabledCrouched);
}

void BehaviourCrouched::areaFind() {
    // 0x101060B0
    PlayableActor& actor = *actor_;
    const AIManager* aiManager = AIManager::instance();
    const InteractiveObjectsManager* interactiveObjects = aiManager ? aiManager->interactiveObjects() : nullptr;
    CrouchArea* best = nullptr;

    if (interactiveObjects) {
        const Gear::Vec3 position = actor.object->posGet();
        f32 bestDistSq = kNearestStart;
        for (InteractiveTemplate* candidate : interactiveObjects->templatesOfType(kCrouchAreaTemplateType)) {
            auto* area = static_cast<CrouchArea*>(candidate);
            if (!area->crouchZone()) continue;
            if (g_AIFunctionTable->ZDE_OverlapBvPos(area->crouchZone(), &position) == 0) continue;

            const Gear::Vec3 areaPos = area->object->posGet();
            const f32 distSq = (position.y - areaPos.y) * (position.y - areaPos.y) +
                               (position.x - areaPos.x) * (position.x - areaPos.x) +
                               (position.z - areaPos.z) * (position.z - areaPos.z);

            if (distSq < bestDistSq) {
                best = area;
                bestDistSq = distSq;
            }
        }
    }

    actor.crouchAreaInSet(best);
}

i32 BehaviourCrouched::update(f32, bool abort) {
    // 0x100FDAA0
    if (!area_) return kFailed;
    HumanPuppet* puppet = actor_->puppet();
    if (state_ == kCrouchedStateWatchHeadroom) {
        areaFind();
        if (puppet && puppet->canStand()) state_ = kCrouchedStateStandUp;  // vt+0x174: the headroom test passed
    } else if (state_ == kCrouchedStateStandUp) {
        if (puppet) puppet->requestStand();  // vt+0x16C
        return abort ? kAborted : kDone;
    }

    return abort ? kAborted : kRunning;
}

void BehaviourCrouched::exit(bool) {
    // 0x100F92D0: out of the area; alive (+0x1B4 > 0; dead: +0xC94 = 1): the weapon raised with
    // 0x48, PC_Fol_Crouch (74) again, the weapon in use's HUD state (0x10053DB0); the crouched
    // reason for the weapon off (the prompt refreshed as 0x100594F0 does, inline)
    PlayableActor& actor = *actor_;
    actor.crouchAreaClear();  // 0x100DD6E0
    const bool dead = !actor.alive();
    if (raise_ && !dead) {
        actor.raiseWeapon(true);
        SoundInstanceList list{{0}, 0};  // 0x1000D3F0
        actor.playSound(kSoundCrouchFoley, list, -1, -1, kEffectsKit);
        if (Weapon_Entity* weapon = actor.weaponInUse()) weapon->hudStateUpdate();
    }

    actor.weaponFlagsClear(kWeaponDisabledCrouched);
}

#pragma clang fp contract(off)  // back to the file's -ffp-contract=off (the slide's)

namespace {
bool nonNull(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }
// (moveToward0, FUN_100113D0: the crouch-in's, above: the slide's file had the same one)
}  // namespace

void BehaviourSlide::enter(bool) {
    // 0x100F8230: the weapon lowered (0x100E5A40 at 1.5: 49), the look kept (the puppet's vt+0xFC,
    // the object's sight without one), the soft collision's excluded bits 6 (puppet vt+0xE0(6, 0)),
    // the walk-in
    PlayableActor& actor = *actor_;
    actor.lowerWeapon(kLowerWeaponSpeed);
    if (HumanPuppet* puppet = actor.puppet()) {
        lookStart_ = puppet->look();
        puppet->softColGet()->excludedSet(kPostureSoftColBits, 0);
    } else {
        Gear::Mat4 actorMatrix;
        actor.object->matrixGetM44(&actorMatrix);
        lookStart_ = {actorMatrix.at(0, 1), actorMatrix.at(1, 1), actorMatrix.at(2, 1)};
    }

    state_ = kSlideStateWalkIn;
}

i32 BehaviourSlide::update(f32 dt, bool abort) {
    // 0x10103170: 2 without an area; 3 whenever aborted
    if (!area_) return kFailed;
    i32 result = kRunning;
    if (state_ == kSlideStateWalkIn) {
        result = walkIn();
    } else if (state_ == kSlideStateSlide) {
        result = slide(dt);
    }

    if (abort) return kAborted;

    return result;
}

i32 BehaviourSlide::walkIn() {
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();

    // The point brought down by 0.6 (vt+0x70 − vt+0x60); f, through the area (−Y), and its frame
    Gear::Vec3 areaPoint = area_->point();
    areaPoint.z = areaPoint.z - area_->pointHeight();
    Gear::Vec3 towardPlayer = area_->direction();  // vt+0x6C: toward the player
    if (nonNull(towardPlayer)) {
        const f32 invLength = 1.0f / std::sqrt((towardPlayer.y * towardPlayer.y + towardPlayer.x * towardPlayer.x) +
                                               towardPlayer.z * towardPlayer.z);
        towardPlayer = {invLength * towardPlayer.x, invLength * towardPlayer.y, invLength * towardPlayer.z};
    }

    const Gear::Vec3 through{towardPlayer.x * -1.0f, towardPlayer.y * -1.0f, towardPlayer.z * -1.0f};
    Gear::Vec3 side{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(through.z) - 1.0f)) {
        const f32 negX = through.x * -1.0f;
        const f32 invLength = 1.0f / std::sqrt(through.y * through.y + negX * negX);
        side = {invLength * through.y, invLength * negX, invLength * 0.0f};
    }

    const Gear::Vec3 up{side.y * through.z - side.z * through.y, side.z * through.x - side.x * through.z,
                        side.x * through.y - side.y * through.x};

    // The stand point: 1 m back from it
    const Gear::Vec3 standPoint{areaPoint.x - through.x, areaPoint.y - through.y, areaPoint.z - through.z};

    // The look: toward 6 m beyond the area's object (from the eye, PA vt+0x5C), slerped from the
    // kept one by the weapon's lowering (0 while it's asked for, its ratio while it plays, 1 after)
    const Gear::Vec3 areaPos = area_->object->posGet();
    const Gear::Vec3 eye = actor.eye();
    Gear::Vec3 toLook{(areaPos.x - towardPlayer.x * kSlideLookBeyond) - eye.x,
                      (areaPos.y - towardPlayer.y * kSlideLookBeyond) - eye.y,
                      (areaPos.z - towardPlayer.z * kSlideLookBeyond) - eye.z};
    Gear::Vec3 look;

    if (puppet) {
        look = puppet->look();
    } else {
        Gear::Mat4 actorMatrix;
        actor.object->matrixGetM44(&actorMatrix);
        look = {actorMatrix.at(0, 1), actorMatrix.at(1, 1), actorMatrix.at(2, 1)};
    }

    if (nonNull(toLook)) {
        const f32 invLength = 1.0f / std::sqrt((toLook.y * toLook.y + toLook.x * toLook.x) + toLook.z * toLook.z);
        toLook = {invLength * toLook.x, invLength * toLook.y, invLength * toLook.z};
        if (1e-07f < std::fabs(std::asin(look.z) - std::asin(toLook.z))) {
            f32 lowerBlend = 1.0f;
            if (actor.lowerPending()) {
                lowerBlend = 0.0f;
            } else if (actor.lowering() && puppet) {
                lowerBlend = puppet->actions().nodeRatio(-1);  // 0x10273260(−1)
            }

            look = vecSlerp(lookStart_, toLook, lowerBlend, true);  // FUN_10300CA0
        }
    }

    // The command: to the stand point within 1e-4, arriving at the current speed's share of the
    // maximum (vt+0x64 is −1), cruising at the maximum; facing f with the frame's up; the look
    f32 arriveRatio = area_->approachSpeedRatio();
    if (arriveRatio < 0.0f) {
        arriveRatio = actor.maxSpeed() <= kMaxSpeedMinimum ? 0.0f : actor.speed() / actor.maxSpeed();
    }

    EntityCommand command;
    CommandSpeed arriveSpeed;
    arriveSpeed.factor2(arriveRatio);
    command.goTo(standPoint, kGoToTolerance, arriveSpeed);  // 0x1025A420
    command.speed.factor2(1.0f);
    command.sight.direction(through);
    command.sight.up = up;  // 0x1025A4A0
    command.look.direction(look);
    actor.commandSubmit(command);

    // Arrived (within 0.2 × the ratio on the path through it, and facing f within 0.2 rad; at once
    // within 1e-3 when standing)
    bool arrived;
    if (arriveRatio == 0.0f) {
        arrived = actor.reached(standPoint, up, kStandingReachTolerance);
    } else {
        const Gear::Vec3 pathPrev{standPoint.x - through.x, standPoint.y - through.y, standPoint.z - through.z};
        const Gear::Vec3 pathNext{through.x + standPoint.x, through.y + standPoint.y, through.z + standPoint.z};
        arrived = actor.reachedOnPath(pathPrev, standPoint, pathNext, up, arriveRatio * kPathReachFactor) &&
                  actor.facing(through, kSlideFacingTolerance);
    }

    if (!arrived || !puppet) return kRunning;

    // The weapon: the lowering still asked for, or done, or past 0.7 of it (0x100E6DC0, 0x100E6D30,
    // 0x100E6D90 and 0x10273260)
    if (!actor.lowerPending() && !actor.loweredOrNone() &&
        !(actor.lowering() && kSlideLoweredRatio < puppet->actions().nodeRatio(-1))) {
        return kRunning;
    }

    if (!actor.facing(through, kOneDegree)) {
        // More than 1° off: the actor object's sight and banking set (vt+0x30); the puppet's +0xD4
        // too ([I] its reader isn't traced, as CrouchIn's)
        actor.object->sightBankingSet(&through, &up);
    }

    // The slide's action (0x1025BF90(0x100000A, 0, 1)), the area used (vt+0xC8: locked to the
    // player), the head sphere off (0x102723F0(1))
    puppet->playGenericAction(kSlideUnderGenericAction, false, true, 0);
    area_->use(actor.player());
    puppet->zdmOff(1);
    state_ = kSlideStateSlide;

    return kRunning;
}

i32 BehaviourSlide::slide(f32 dt) {
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (!puppet) return kRunning;

    // The look's pitch back to the body's sight's at most π/2 rad/s, about the actor's X
    Gear::Mat4 actorMatrix;
    actor.object->matrixGetM44(&actorMatrix);
    const f32 sightZ = actorMatrix.at(2, 1);  // vt+0x2C
    Gear::Vec3 look = puppet->look();
    const f32 pitchDiff = std::asin(look.z) - std::asin(sightZ);

    if (1e-07f < std::fabs(pitchDiff)) {
        const Gear::Vec3 actorX{actorMatrix.at(0, 0), actorMatrix.at(1, 0), actorMatrix.at(2, 0)};  // vt+0x24
        look = rotateCW(look, moveToward0(pitchDiff, dt * kHalfPi), actorX);                        // FUN_103016D0
    }

    EntityCommand command;
    command.look.direction(look);
    actor.commandSubmit(command);

    // Done once the action the generic one maps to (0x100D14C0, −1 without a map) has played
    const i32 mappedAction = puppet->genericLookup(kSlideUnderGenericAction);
    if (!puppet->actions().pending(mappedAction) && puppet->actions().notPlaying(mappedAction)) return kDone;
    return kRunning;
}

void BehaviourSlide::exit(bool aborted) {
    // 0x100FA2F0: the area's use over (vt+0xCC), the head sphere on (0x10272520(1)), the weapon
    // raised (0x100E5870(1): with 0x48), the soft collision's bits 6 back (vt+0xE0(0, 6))
    PlayableActor& actor = *actor_;
    area_->endUse(aborted);
    if (HumanPuppet* puppet = actor.puppet()) puppet->zdmOn(1);
    actor.raiseWeapon(true);
    if (HumanPuppet* puppet = actor.puppet()) puppet->softColGet()->excludedSet(0, kPostureSoftColBits);
}

namespace {

// The actor's game player's controller (+0x328 -> +0x34), whose action set the sleep switches
// (0x10196A90)
PlayerManager* controllerOf(PlayableActor* actor) {
    Player* player = actor ? actor->player() : nullptr;
    return player ? player->controller : nullptr;
}

}  // namespace

InteractiveBed* BehaviourSleep::bed() const {
    // SCR_ObjRefResolve(+0xC) -> 0x100F45A0: the object's class-0x45 instances in rank order, the
    // first that is a rabbids::InteractiveBed (0x31DDF48F)
    OBJ* bedObject = bed_ ? g_AIFunctionTable->SCR_ObjRefResolve(bed_) : nullptr;
    return bedObject ? instanceOf<InteractiveBed>(bedObject) : nullptr;
}

void BehaviourSleep::enter(bool) {
    // 0x100F81A0 (the DLL calls the game manager's HUD without testing it; in play there's one)
    if (Hud* hud = gameHud()) hud->fadeDisplay(1);  // 0x1012EC70(1)
    if (PlayerManager* controller = controllerOf(actor_)) controller->actionSetSet(kSleepActionSet);  // 0x10196A90(3)
    time_ = 0;
    done_ = false;
    if (InteractiveBed* interactiveBed = bed()) {
        interactiveBed->onSet(false);  // +0x338
        interactiveBed->cineApplySet(true);  // 0x1017CA40
    }
}

void BehaviourSleep::oneShot() {
    // 0x100F5150
    if (done_) return;
    done_ = true;
    InteractiveBed* interactiveBed = bed();
    if (!interactiveBed || !actor_) return;
    actor_->refill();  // (owner vt+0x12C) 0x1001E290

    // With the AI manager's DRC manager (+0x5C) and its application 0x18 (0x102AABF0): the current
    // place the macro map's shelter (0x10215A10(0x14))
    if (DRCManager* drc = DRCManager::instance())
        if (APPMacroMap* macroMap = drc->macroMap()) macroMap->shelterSet(kBedShelterLevel);
    Universe* universe = Universe::instance();
    if (!universe) return;
    SaveManager& saves = universe->saves();  // (universe +0xA4)
    saves.snapshot();  // 0x101C0020

    // The bed's resume state (0x101B1F40 on +0x320, with the object's vt+0xC) and the game flow's
    // map (+0x10CC -> +0xA8) kept (0x101BFC20), then the profile's save asked (0x101BE7D0)
    saves.resumeSet(interactiveBed->resumeWog(), universe->gameFlow().mapId());
    saves.requestProfileSave();
    FlowEvent event{FlowEvent::kNote};  // (tools: the flow's log, Rabbids/Flow/flow_log.h)
    std::snprintf(event.text, sizeof(event.text), "%s", "save: slept at a bed");
    flowLogAdd(event);
}

i32 BehaviourSleep::update(f32 dt, bool abort) {
    // 0x101030C0
    time_ = dt + time_;
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().savingProfile()) return kRunning;  // 0x101BD1F0
    if (!actor_) return kRunning;  // (owner vt+0x12C: the bed starts it on the player's actor)
    if (time_ < actor_->sleepTime()) return abort ? kAborted : kRunning;  // +0x384 m_SleepTime
    if (!done_) {
        oneShot();
        return kRunning;
    }

    // Done once the bed's cinematic is (0x1017C880), or without the bed
    InteractiveBed* interactiveBed = bed();
    return interactiveBed && !interactiveBed->cineReady() ? kRunning : kDone;
}

i32 BehaviourSleep::stop(i32) {
    // 0x100FA230
    if (InteractiveBed* interactiveBed = bed()) {
        interactiveBed->cineApplySet(false);  // 0x1017CA60
        interactiveBed->onSet(true);  // +0x338
    }

    if (PlayerManager* controller = controllerOf(actor_)) controller->actionSetSet(0);  // 0x10196A90(0)
    if (Hud* hud = gameHud()) hud->fadeDisplay(0);  // 0x1012EC70(0)
    return done_ ? kDone : kFailed;
}

}  // namespace Rabbids
