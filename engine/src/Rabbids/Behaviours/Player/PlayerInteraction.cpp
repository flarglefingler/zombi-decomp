#include "Rabbids/Behaviours/Player/PlayerInteraction.h"

#include <cmath>

#ifdef ZD_VR
#include "Abi/Input.h"
#endif
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayerInteraction (source): the classes of PlayerInteraction.h in the order of the header: the interaction 0x34
// (with 0x35 and the corpse extraction 0x56), the backpack's search, the scanner and the scripted player action.
// The file's constants come first (the actions, generic actions, signal lists, camera modes and thresholds).
// Was: behaviour_interaction.cpp, behaviour_backpack.cpp, behaviour_scanner.cpp, behaviour_player_action.cpp.
namespace Rabbids {

namespace {

// The puppet's actions of the first-person kit (the interaction's)
constexpr i32 kMove = 38;         // 38 Weapon_Move
constexpr i32 kWait = 39;         // 39 Weapon_Wait_WithBreathless
constexpr i32 kCrouchWait = 210;  // 210 Crouch_Wait
constexpr i32 kCrouchMove = 211;  // 211 Crouch_Move

// The signal lists of the action kit the interaction reads (docs/player.md, Behaviour 0x34)
constexpr i64 kSignalViewMode = 1009;  // crossed: the view mode 2 (0x100F5080, 0x100F6450)
constexpr i64 kSignalWalk = 6005;      // crossed: the walk's command (0x100F5A50)

// The scripted player action (behaviour 0x23, Exec_StartPlayerAction): the first-person get-up from the Safe House bed
// (docs/gameplay/flow/death.md 3)
constexpr i32 kRebirthWakeAction = 500;

// The generic actions of a corpse's loot (docs/player.md, The corpse loot's frame; docs/gameplay/loot.md 4)
constexpr i32 kGenericBodyLoot = 0x1000008;      // a detached body's loot: the actor's matrix is kept (0x10096850)
constexpr i32 kGenericBodyLootExit = 0x1000009;  // its exit's third-person action

// The camera's modes (m_CamMode, docs/player.md, Camera, The modes) of a template's camera fields
constexpr i32 kCamModeAttached = 0;  // attached to the bone
constexpr i32 kCamModeFollow = 4;    // follows an object
constexpr i32 kCamModeCustom = 5;    // the custom camera (0x100F5290)

constexpr u32 kSoftColExcludedBits = 6;          // the soft collision's excluded bits the third-person view sets
constexpr i64 kRenderParamModifierClass = 0x28;  // WOR_MDFGetByID's class: a world render-parameter modifier
constexpr i32 kViewModeInteraction = 2;          // the puppet's view mode while signal list 1009 is crossed

constexpr f32 kWalkInTime = 1.5f;  // the walk-in's time when the template asks for a position (vt+0xA0)
constexpr f32 kViewModeBlendTime = 0.2f;  // the view mode's blend time
constexpr f32 kWaitTraceInterval = 0.5f;  // ZD_LOOT_TRACE: the seconds between two lines of the wait
constexpr f32 kLookTurnRate = 3.1415927f;  // the look's pitch turns at most pi rad/s
constexpr f32 kArrivalDistance = 0.0001f;  // the command's go-to is within this distance of the point
constexpr f32 kMinMaxSpeed = 0.0001f;  // the actor's maximum speed at or below this: no speed to arrive at
constexpr f32 kArrivalExactTolerance = 0.001f;  // arrived: within this of the point (nothing to arrive at)
constexpr f32 kArrivalShare = 0.1f;  // arrived: within this share of the arrival speed along the way in
constexpr f32 kFacingTolerance = 0.017453292f;  // 1 degree (0x3C8F4730)
constexpr f32 kOrientationMinDistance = 0.0001f;  // the orientation slerp's whole way is above this
constexpr f32 kOrientationWayShare = 0.9f;  // the slerp's factor is 1 - this share of the way left

// The teleport's sphere sweeps (docs/gameplay/loot.md 4)
constexpr u32 kPhysicsQueryMask = 0x1002;  // the query mask of both sweeps
constexpr f32 kPathSweepRadius = 0.3f;  // the path's sphere, from the actor's position plus 1 m in Z
constexpr f32 kGroundSweepRadius = 0.2f;  // the ground's sphere, swept down from the point plus 1 m
constexpr f32 kSweepLift = 1.0f;  // both start this high above their point
constexpr f32 kGroundSweepDepth = 2.0f;  // the ground's sphere is swept down this far

// The mashing application's modes of the corpse extraction (docs/gameplay/zombie_types.md)
constexpr i32 kMashingModeEye = 2;  // the eye
constexpr i32 kMashingModeSerum = 3;  // the serum

// The backpack's search (docs/gameplay/inventory.md 9.3)
constexpr i32 kSearchStart = 0x14A;  // 330 BackPack_Search_Start
constexpr i32 kSearch = 0x14B;  // 331 BackPack_Search
constexpr i32 kSearchEnd = 0x14C;  // 332 BackPack_Search_End
constexpr u32 kBagBone = 0x9BD6CFAB;  // the bag's bone (the ladder's SnapBox1's hash)
constexpr u32 kBackpackPart = 8;  // the outfit's backpack part of the Shape_Manager (0x100717C0 -> 0x1027B7F0)
constexpr f32 kSearchEndRatioLimit = 0.8f;  // the search end starts at 1 minus the start's ratio, at most this
constexpr f32 kBagReleaseRatio = 0.7f;  // the search end has played this far: the bag is let go

// The scanner's puppet actions (the first-person kit's: 350 Scanner_TakeOut, 351 Scanner_Loop, 354 / 355
// Scanner_TurnLeft / Right, 356 / 357 their _2)
constexpr i32 kScannerTakeOut = 0x15E;  // 350
constexpr i32 kScannerLoop = 0x15F;  // 351
constexpr i32 kScannerScary = 0x161;  // 353 (the loop's case that does nothing)
constexpr i32 kScannerTurnLeft = 0x162;  // 354
constexpr i32 kScannerTurnRight = 0x163;  // 355
constexpr i32 kScannerTurnLeft2 = 0x164;  // 356
constexpr i32 kScannerTurnRight2 = 0x165;  // 357

constexpr u32 kRightProp1Bone = 0x9820BF06;  // the third-person puppet's bone the scanner's model is linked to
constexpr u32 kWeaponFlagScanner = 2;  // the actor's +0xDE8 bit the scanner sets (the prompt, 0x100E6330)
constexpr i32 kGaitWalk = 0;  // the puppet's gait: walking
constexpr i32 kGaitAim = 2;  // the puppet's gait while aiming and with the scanner raised
constexpr i32 kCategoryNeutral = 0;  // the puppet's category 0
constexpr i32 kCategoryAiming = 5;  // the puppet's category 5 (the aim's steering)

constexpr f32 kLoopTurnAngle = 1.3f;  // rad: past it the loop turns (354 / 355), within it it leans
constexpr f32 kLoopLeanScale = 0.7692308f;  // DAT 1 / 1.3 (1 / kLoopTurnAngle)
constexpr f32 kTurnEndRatio = 0.95f;  // a turn this far played may chain a second turn
constexpr f32 kSecondTurnAngle = 1.0f;  // rad: the second turn (356 / 357) when this far off
constexpr f32 kReleaseWindow = 0.3f;  // s: the key again within this goes back to the take-out

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// The rows of a walk-in's frame (four floats each: the side, the sight, the up and the position)
Gear::Vec3 framePosition(const Gear::Mat4& frame) { return {frame.m[12], frame.m[13], frame.m[14]}; }
Gear::Vec3 frameSight(const Gear::Mat4& frame) { return {frame.m[4], frame.m[5], frame.m[6]}; }
Gear::Vec3 frameUp(const Gear::Mat4& frame) { return {frame.m[8], frame.m[9], frame.m[10]}; }

bool nonNull(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

// FUN_100113D0(0, to, maxStep): `to` limited to maxStep either way
f32 moveToward0(f32 to, f32 maxStep) {
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}

// 0x100F5080: a signal of `list` with id `id` crossed this frame (any flags)
bool signalCrossed(HumanPuppet& puppet, i64 list, i64 id) {
    MDF* kit = puppet.actions().kit();
    if (!kit) return false;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 count = ai.ACT_CurNumSignalsGet(kit, list);
    for (i64 i = 0; i < count; i++)
        if (ai.ACT_CurSignalIdIdGet(kit, list, i) == id) return true;

    return false;
}

}  // namespace

BehaviourInteraction::BehaviourInteraction(InteractiveTemplate* interactiveTemplate) {
    templateSet(interactiveTemplate);
}

void BehaviourInteraction::templateSet(InteractiveTemplate* interactiveTemplate) {
    template_ = interactiveTemplate;
    templateLife_ = interactiveTemplate ? interactiveTemplate->life() : std::weak_ptr<const char>{};
}

void BehaviourInteraction::enter(bool) {
    // 0x100F8520
    PlayableActor& actor = *actor_;
    template_ = interactionTemplate();

    if (template_ && template_->object)
        loot_trace::line("interaction 0x34 ENTER: template object %08X (serial %u) generic 0x%X third-person %d "
                         "walk-in %d teleport %d",
                         template_->object->saveKeyGet(), template_->object->debugSerialGet(),
                         template_->genericAction(), template_->needToUseThirdPersonView() ? 1 : 0,
                         template_->reachPosition() ? 1 : 0, template_->reachTeleport() ? 1 : 0);

    state_ = kStateWalkIn;
    viewMode_ = false;
    timer_ = template_ && template_->reachPosition() ? kWalkInTime : 0.0f;  // vt+0xA0: the walk-in's time

    if (HumanPuppet* puppet = actor.puppet()) puppet->object->matrixGetM44(&start_);

    if (!template_ || !template_->object) return;

    if (template_->needToUseThirdPersonView()) thirdPersonEnter();  // +0x34

    // The template's objects the puppet doesn't collide with (its own: 0x10272350)
    if (HumanPuppet* puppet = actor.puppet())
        for (i32 i = 0; i < template_->unColCount(); i++) puppet->unColAdd(template_->unColObject(i));

    // 38 Weapon_Move (211 already in a crouch area) unless the template asks for 0x35 (vt+0xE8)
    if (!template_->interaction35()) {
        if (HumanPuppet* puppet = actor.puppet())
            puppet->playAction(actor.inCrouchArea() ? kCrouchMove : kMove, true, false, 0);
    }

    actor.interactionsAllow(template_->canUseInteractiveTemp());  // +0xF60 = m_CanUseInteractiveTemp

    // A generic action 0x1000008 (a corpse's loot): the actor's object matrix kept (0x100F6900), to
    // be put back after the exit
    if (template_->genericAction() == kGenericBodyLoot) {
        Gear::Mat4 frame;
        actor.object->matrixGetM44(&frame);
        actor.interactionFrameKeep(frame);
    }
}

void BehaviourInteraction::thirdPersonEnter() {
    // 0x100F8520's third-person part (+0x34): the weapon lowered (vt+0x12C(-1) -> 0x100E5A40(-1));
    // the camera's third person by the template's camera fields; the soft collision's excluded bits
    // 6 (vt+0x94(0) -> vt+0xE0 -> 0x100130C0); the template's render-parameter modifier on
    PlayableActor& actor = *actor_;
    actor.lowerWeapon(-1.0f);

    const InteractiveTemplate::Camera& fields = template_->camera();
    CAM_PlayableActorCamera* camera = actor.camera();  // (+0xBC4)

    // A custom camera's block (0x100F5290) on the actor's object, or with the default pivot on the
    // template's, at its offset, turned by a half turn when the template's direction goes the
    // object's sight's way (0x10024BE0(π))
    auto custom = [&](i32 actionSet, f32 blendIn, f32 blendOut, bool collide) {
        OBJ* onObject = actor.object;
        Gear::Mat4 frame;  // DAT_1035C090: the identity

        if (fields.pivotDefault && template_->object) {  // +0x50
            onObject = template_->object;
            frame.at(0, 3) = fields.pivotDefaultOffset.x;
            frame.at(1, 3) = fields.pivotDefaultOffset.y;
            frame.at(2, 3) = fields.pivotDefaultOffset.z;

            const Gear::Vec3 direction = template_->direction();  // vt+0x6C
            const Gear::Vec3 sight = onObject->sightGet();  // vt+0x2C
            if (0.0f < sight.y * direction.y + direction.x * sight.x + sight.z * direction.z) {
                frame.at(0, 0) = -1.0f;
                frame.at(1, 1) = -1.0f;
            }
        }

        return camModeParamsCustom(onObject, actionSet, frame, blendIn, blendOut, fields.focale, true,
                                   fields.viewControlled, collide);
    };

    if (camera) {
        OBJ* pivot = fields.pivot ? g_ai_EngineInterface->levelObjectGet(fields.pivot) : nullptr;  // (+0x70 loaded)

        if (fields.mode == -1) {
            if (fields.modeDefault == kCamModeAttached) {
                CamModeParams params;  // 0x100F46A0
                params.camMode = kCamModeAttached;
                params.firstToThirdTime = fields.blendInDefault;
                params.thirdToFirstTime = fields.blendOutDefault;
                params.focal = fields.focale;
                params.flag2C = true;
                params.flag2D = fields.viewControlled;
                params.collide = fields.collisionDefault;
                camera->thirdPersonRequest(params);  // 0x10193610
            } else if (fields.modeDefault == kCamModeCustom) {
                camera->thirdPersonRequest(custom(fields.actionDefault, fields.blendInDefault, fields.blendOutDefault,
                                                  fields.collisionDefault));
            } else {
                camera->thirdPersonRequest(fields.modeDefault);  // 0x10193630
            }

            // With m_CameraViewControlled, the camera's limits (+0x154..+0x160) are the template's
            // m_CameraViewControlledLimits (+0x90..+0x9C), for these modes only, not for mode 4 or 5
            // of m_CameraMode itself (0x100F8520; the shipped data keeps the .rflxi's -1, 1, -1, 1)
            if (fields.viewControlled)
                camera->limitsSet(fields.viewLimits[0], fields.viewLimits[1], fields.viewLimits[2],
                                  fields.viewLimits[3]);
        } else if (fields.mode == kCamModeFollow && pivot) {
            CamModeParams params;  // 0x100F5240
            params.camMode = kCamModeFollow;
            params.object = pivot;
            params.firstToThirdTime = fields.blendIn;
            params.thirdToFirstTime = fields.blendOut;
            params.focal = fields.focale;
            params.flag2C = true;
            params.flag2D = fields.viewControlled;
            params.collide = fields.collision;
            camera->thirdPersonRequest(params);
        } else if (fields.mode == kCamModeCustom) {
            camera->thirdPersonRequest(custom(fields.action, fields.blendIn, fields.blendOut, fields.collision));
        } else {
            camera->thirdPersonRequest(fields.mode);
        }
    }

    if (HumanPuppet* puppet = actor.puppet()) puppet->softColGet()->excludedSet(kSoftColExcludedBits, 0);

    if (const i32 id = template_->renderParamId(); id != -1)  // vt+0xE4
        if (MDF* modifier = g_AIFunctionTable->WOR_MDFGetByID(kRenderParamModifierClass, id))
            g_AIFunctionTable->MDF_ControlApplySet(modifier, 1);
}

bool BehaviourInteraction::walkIn(f32 dt) {
    // 0x101049C0's walk-in, run every update while the time left (+0x1C) is above 0: true once the
    // actor stands where the interaction wants it (the use begins), false while it walks (the
    // update ends running). Where the actor goes:
    //  - no waypoint, or the template doesn't ask for the position (vt+0xA0): the template's point
    //    less its height, facing against its direction (its up the cross of the horizontal side and
    //    that), the puppet's frame adjustment for the generic action (vt+0x138). With m_Reach_Teleport
    //    (vt+0xDC) the actor is placed there at once (two sphere sweeps, 0x1025C8C0, not cut);
    //  - a waypoint with the position: the waypoint's frame (vt+0x3C). With the teleport the actor is
    //    placed on it at once (0x1025C8C0, still and cut). Without it the actor walks to it, and with
    //    m_Reach_Orientation (vt+0xA4) its rotation is slerped from the one the behaviour started
    //    with toward the waypoint's by 1 - 0.9 of the share of the way left, the sight then exact.
    // Every case then goes on to the command (below), as the DLL does.
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    WalkInTarget target;
    OBJ* waypoint = template_->reachWaypoint();  // vt+0xD8

    // Step 1: where the actor goes
    if (!waypoint || !template_->reachPosition())
        walkInTargetAtPoint(target, puppet);
    else
        walkInTargetAtWaypoint(target, waypoint, puppet);

    const Gear::Vec3 pos = framePosition(target.frame);
    const Gear::Vec3 sight = frameSight(target.frame);
    const Gear::Vec3 up = frameUp(target.frame);

    // Step 2: the look
    const Gear::Vec3 look = walkInLook(dt, puppet);

    // Step 3: the command
    const f32 arrivalRatio = walkInCommand(pos, sight, up, target.exact, look);

    // Step 4: arrived
    if (!walkInArrived(pos, sight, up, arrivalRatio)) return false;

    // Step 5: the puppet placed at the actor
    walkInPlace(puppet, sight, up, target.cut);

    return true;
}

void BehaviourInteraction::walkInTargetAtPoint(WalkInTarget& target, HumanPuppet* puppet) {
    // 0x101049C0's walk-in, no waypoint or no position asked for: the template's point less its
    // height, facing against its direction (see walkIn)
    Gear::Mat4& frame = target.frame;

    Gear::Vec3 pos = template_->point();  // vt+0x70
    pos.z = pos.z - template_->pointHeight();  // vt+0x60
    Gear::Vec3 direction = template_->direction();  // vt+0x6C
    if (nonNull(direction)) {
        const f32 inverseLength =
            1.0f / std::sqrt(direction.y * direction.y + direction.x * direction.x + direction.z * direction.z);
        direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
    }

    direction = direction * -1.0f;
    Gear::Vec3 side{1.0f, 0.0f, 0.0f};  // DAT_1035C0D0 for a vertical direction
    if (1e-07f < std::fabs(std::fabs(direction.z) - 1.0f)) {
        const f32 inverseHorizontal = 1.0f / std::sqrt(direction.x * direction.x + direction.y * direction.y);
        side = {inverseHorizontal * direction.y, inverseHorizontal * -direction.x, 0.0f};
    }

    const Gear::Vec3 up{side.y * direction.z - side.z * direction.y, side.z * direction.x - side.x * direction.z,
                        side.x * direction.y - side.y * direction.x};
    const Gear::Vec3 axes[] = {side, direction, up, pos};

    for (int i = 0; i < 4; ++i) {
        frame.m[i * 4] = axes[i].x;
        frame.m[i * 4 + 1] = axes[i].y;
        frame.m[i * 4 + 2] = axes[i].z;
    }

    // 0x101049C0 resolves the generic action, then calls the active puppet's vt+0x138.
    if (puppet) puppet->interactionFrameAdjust(frame, puppet->genericLookup(template_->genericAction()));

    if (template_->reachTeleport()) reachTeleportAtPoint(frame, target.cut);
}

void BehaviourInteraction::reachTeleportAtPoint(Gear::Mat4& frame, bool& cut) {
    teleport(frame);
    cut = false;
}

void BehaviourInteraction::reachTeleportAtWaypoint(const Gear::Mat4& frame) {
    // 0x101049C0: the actor placed on the waypoint at once, still and cut
    actor_->placeAt(framePosition(frame), frameSight(frame), frameUp(frame), false, true,
                    template_->needToResetAimOrientation(), true);
}

void BehaviourInteraction::walkInTargetAtWaypoint(WalkInTarget& target, OBJ* waypoint, HumanPuppet* puppet) {
    // 0x101049C0's walk-in, a waypoint with the position: its frame (see walkIn)
    PlayableActor& actor = *actor_;
    Gear::Mat4& frame = target.frame;

    waypoint->matrixGetM44(&frame);  // vt+0x3C
    const Gear::Vec3 pos = framePosition(frame);

    if (template_->reachTeleport()) {
        reachTeleportAtWaypoint(frame);
    } else if (template_->reachOrientation() && puppet) {
        // How far along the walk is: 1 - 0.9 of the share of the way from the behaviour's start
        // that the puppet's object still has to go (1 when the start is on the waypoint)
        const Gear::Vec3 startPos = framePosition(start_);
        const Gear::Vec3 here = puppet->object->posGet();
        const f32 dy = startPos.y - pos.y, dx = startPos.x - pos.x, dz = startPos.z - pos.z;
        const f32 whole = std::sqrt((dy * dy + dx * dx) + dz * dz);
        f32 t = 1.0f;

        if (kOrientationMinDistance < whole) {
            const f32 ey = here.y - pos.y, ex = here.x - pos.x, ez = here.z - pos.z;
            f32 share = std::sqrt((ey * ey + ex * ex) + ez * ez) / whole;
            if (1.0f - share < 0.0f) share = 1.0f;
            t = 1.0f - share * kOrientationWayShare;
        }

        const Gear::Mat4 turned = matrixSlerp(start_, frame, t);  // 0x102FEFB0
        for (int i = 0; i < 12; ++i) frame.m[i] = turned.m[i];  // the side, the sight and the up
        target.exact = true;
    }
}

Gear::Vec3 BehaviourInteraction::walkInLook(f32 dt, HumanPuppet* puppet) {
    // The look: toward the template's point from the eye, at most pi rad/s, about the object's X
    // (the commode's pitch, 0x10101D76, without the 0.2 m)
    PlayableActor& actor = *actor_;
    Gear::Vec3 look = puppet ? puppet->look() : Gear::Vec3{0.0f, 1.0f, 0.0f};  // 0x10024220
    const Gear::Vec3 eye = actor.eye();  // vt+0x5C
    const Gear::Vec3 templatePoint = template_->point();
    const Gear::Vec3 toward{templatePoint.x - eye.x, templatePoint.y - eye.y, templatePoint.z - eye.z};

    if (nonNull(toward)) {
        const f32 inverseLength = 1.0f / std::sqrt(toward.y * toward.y + toward.x * toward.x + toward.z * toward.z);
        const f32 towardZ = inverseLength * toward.z;
        const f32 pitchDifference = std::asin(look.z) - std::asin(towardZ);

        if (1e-07f < std::fabs(pitchDifference)) {
            const Gear::Vec3 xAxis = actor.object->xAxisGet();  // vt+0x24
            look = rotateCW(look, moveToward0(pitchDifference, dt * kLookTurnRate), xAxis);  // 0x103016D0
        }
    }

    return look;
}

f32 BehaviourInteraction::walkInCommand(const Gear::Vec3& pos, const Gear::Vec3& sight, const Gear::Vec3& up,
                                        bool exact, const Gear::Vec3& look) {
    // The command: to the point within 1e-4, arriving at m_SpeedAtInteractionPosition's share of the
    // maximum (below 0 the current speed's), cruising at the maximum; the sight and its up (exact
    // after the orientation's slerp), the look
    PlayableActor& actor = *actor_;
    f32 arrivalRatio = template_->approachSpeedRatio();  // vt+0x64
    if (arrivalRatio < 0.0f) arrivalRatio = actor.maxSpeed() <= kMinMaxSpeed ? 0.0f : actor.speed() / actor.maxSpeed();

    EntityCommand command;
    CommandSpeed arrivalSpeed;
    arrivalSpeed.factor2(arrivalRatio);
    command.goTo(pos, kArrivalDistance, arrivalSpeed);  // 0x1025A420
    command.speed.factor2(1.0f);
    command.sight.direction(sight);
    command.sight.up = up;  // 0x1025A4A0
    command.sight.exact = command.sight.exact || exact;
    command.look.direction(look);
    actor.commandSubmit(command);  // 0x1025B880
    // (The DLL then writes the direction toward the point into its copy of the command's look, after
    // the submit: no effect.)

    return arrivalRatio;
}

bool BehaviourInteraction::walkInArrived(const Gear::Vec3& pos, const Gear::Vec3& sight, const Gear::Vec3& up,
                                         f32 arrivalRatio) {
    // Arrived: at the point (the actor's and the puppet's positions within 0.001 of it with no
    // speed to arrive at; with one, within a tenth of it, or past it along the way in: the path from
    // the point less its direction in the horizontal plane to the point plus the sight)
    PlayableActor& actor = *actor_;
    bool arrived;

    if (arrivalRatio == 0.0f) {
        arrived = actor.reached(pos, up, kArrivalExactTolerance);  // vt+0xE8
    } else {
        const Gear::Vec3 actorPos = actor.object->posGet();
        Gear::Vec3 direction{pos.x - actorPos.x, pos.y - actorPos.y, 0.0f};
        if (nonNull(direction)) {
            const f32 inverseLength = 1.0f / std::sqrt(direction.y * direction.y + direction.x * direction.x);
            direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * 0.0f};
        } else {
            direction = sight;
        }

        const Gear::Vec3 pathStart{pos.x - direction.x, pos.y - direction.y, pos.z - direction.z};
        const Gear::Vec3 pathEnd{sight.x + pos.x, sight.y + pos.y, sight.z + pos.z};
        arrived = actor.reachedOnPath(pathStart, pos, pathEnd, up, arrivalRatio * kArrivalShare);  // 0x102564B0
    }

    return arrived;
}

void BehaviourInteraction::walkInPlace(HumanPuppet* puppet, const Gear::Vec3& sight, const Gear::Vec3& up, bool cut) {
    PlayableActor& actor = *actor_;
    actor.puppetPlace(false, true, cut);  // vt+0xB0: the puppet placed at the actor

    if (!actor.facing(sight, kFacingTolerance)) {  // vt+0xEC, 0x3C8F4730
        actor.object->sightBankingSet(&sight, &up);  // vt+0x30
        if (puppet) puppet->keptSightSet(sight);  // +0xD4
    }
}

void BehaviourInteraction::teleport(Gear::Mat4& frame) {
    // 0x101049C0's teleport branch: the point's two sphere sweeps (0x10062230 / 0x10064DA0) stop the
    // actor at an obstacle on the way in, then place its feet on the ground. World/context 0, one
    // hit, query mask 0x1002; the DLL does not exclude the corpse or the player. The actor is placed
    // (0x1025C8C0: not still, not cut) and the frame's position is the swept one.
    PlayableActor& actor = *actor_;
    physics::Interface& physics = *g_physics_Interface;
    Gear::Vec3 pos = framePosition(frame);
    auto* params = physics.queryParamsNew();
    auto* sweep = physics.sphereSweepNew();

    params->queryMaskSet(kPhysicsQueryMask, 0);
    auto castSweep = [&](f32 radius, Gear::Vec3 origin, Gear::Vec3 sweepDelta, f32& distance) {
        sweep->set(radius, &origin, &sweepDelta);
        sweep->commit();
        params->commit();
        auto* result = physics.castSphereSweepWorld(0, physics.worldGet(0), sweep, 1, params);
        physics.queriesRun(0);
        bool hit = false;
        if (result && result->countGet()) {
            if (const auto* firstHit = result->hitGet(0)) {
                distance = firstHit->distance;
                hit = true;
            }
        }

        if (result) physics.resultRelease(result);
        return hit;
    };

    const Gear::Vec3 from = actor.object->posGet();
    const Gear::Vec3 delta = pos - from;
    f32 distance;

    if (std::fabs(delta.x) > 1e-07f || std::fabs(delta.y) > 1e-07f || std::fabs(delta.z) > 1e-07f) {
        const f32 length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        const Gear::Vec3 direction = delta * (1.0f / length);
        if (castSweep(kPathSweepRadius, {from.x, from.y, from.z + kSweepLift}, delta, distance))
            pos = from + direction * distance;
    }

    if (castSweep(kGroundSweepRadius, {pos.x, pos.y, pos.z + kSweepLift}, {0.0f, 0.0f, -kGroundSweepDepth}, distance))
        pos.z = (pos.z + kSweepLift) - (distance + kGroundSweepRadius);

    physics.queryParamsRelease(params);
    physics.sphereSweepRelease(sweep);

    loot_trace::line("interaction walk-in: from %.3f,%.3f,%.3f to %.3f,%.3f,%.3f (the template's point %.3f,%.3f,%.3f)",
                     f64(from.x), f64(from.y), f64(from.z), f64(pos.x), f64(pos.y), f64(pos.z),
                     f64(template_->point().x), f64(template_->point().y), f64(template_->point().z));

    frame.m[12] = pos.x;
    frame.m[13] = pos.y;
    frame.m[14] = pos.z;
    actor.placeAt(pos, frameSight(frame), frameUp(frame), false, false, template_->needToResetAimOrientation(), false);
}

i32 BehaviourInteraction::update(f32 dt, bool abort) {
    // 0x101049C0
    PlayableActor& actor = *actor_;
    const AIManager* aiManager = AIManager::instance();
    const InteractiveObjectsManager* interactiveObjects = aiManager ? aiManager->interactiveObjects() : nullptr;

    template_ = interactionTemplate();
    if (!template_ || !template_->object || !interactiveObjects || !interactiveObjects->registered(template_) ||
        template_->cancelled()) {
        loot_trace::line("interaction 0x34 ABORTS: template %d object %d manager %d registered %d cancelled %d",
                         template_ ? 1 : 0, template_ && template_->object ? 1 : 0, interactiveObjects ? 1 : 0,
                         interactiveObjects && template_ && interactiveObjects->registered(template_) ? 1 : 0,
                         template_ && template_->cancelled() ? 1 : 0);
        if (template_) template_->cancelledClear();

        return kAborted;
    }

    HumanPuppet* puppet = actor.puppet();
    if (puppet) puppet->accelScaleSet(1.0f);  // the actor's vt+0x78
    template_->refresh(actor.player());  // vt+0xBC
    const i32 generic = template_->genericAction();  // vt+0xB0

    if (state_ == kStateWalkIn) {
        timer_ = timer_ - dt;
        if (0.0f < timer_ && !walkIn(dt)) return abort ? kAborted : kRunning;  // not there yet

        loot_trace::line("interaction 0x34 state 0: the template's use (feet z %.3f fall reference %.3f)",
                         f64(actor.object->posGet().z), f64(actor.fallReference()));
        template_->use(actor.player());  // vt+0xC8 (a crouch area marks the actor in it)

        if (!template_->interaction35()) {
            if (puppet) {
                puppet->playAction(actor.inCrouchArea() ? kCrouchWait : kWait, true, false, 0);
                puppet->playGenericAction(generic, false, false, 0);  // 0x1025BF90
            }

            state_ = kStateAction;
        } else {
            state_ = kStateDone;
        }
    } else if (state_ == kStateAction) {
        if (generic_ != generic && puppet) puppet->playGenericAction(generic, false, false, 0);
        generic_ = generic;

        if (puppet) viewMode(signalCrossed(*puppet, kSignalViewMode, 0));  // 0x100F5080, 0x100F6450

        // m_needToResetAimOrientation (+0x35) with a first-person puppet (vt+0x94(1)): its pitch
        // eased toward 0 (0x100F68A0)
        if (puppet && template_->needToResetAimOrientation())
            if (auto* firstPerson = dynamic_cast<HumanPuppetFPS*>(puppet->puppetOfKind(1))) firstPerson->pitchEase(dt);

        if (puppet && puppet->actions().genericDone(generic_)) state_ = kStateDone;  // 0x1025BEA0
        if (puppet && puppet->signalNow(kSignalWalk)) actor.walkCommand();  // 0x100F5A50

        if (loot_trace::on()) {
            // ZD_LOOT_TRACE: every half second of the wait, where it stands (a loot that never ends)
            waitTrace_ += dt;
            if (state_ == kStateDone || waitTrace_ >= kWaitTraceInterval) {
                waitTrace_ = 0.0f;
                loot_trace::line("interaction 0x34 %s: generic 0x%X feet z %.3f fall reference %.3f template in-use "
                                 "%d enabled %d",
                                 state_ == kStateDone ? "DONE" : "waiting", generic_, f64(actor.object->posGet().z),
                                 f64(actor.fallReference()), template_->inUse() ? 1 : 0, template_->enabled() ? 1 : 0);
                if (DRCManager* drc = DRCManager::instance()) drc->lootTrace("while the interaction waits");
            }
        }
    }

    if (state_ == kStateDone) return kDone;

    return abort ? kAborted : kRunning;
}

void BehaviourInteraction::viewMode(bool on) {
    // 0x100F6450: the puppet's view mode 2 while on (vt+0x1C8, 0.2 s), 0 after
    if (viewMode_ == on) return;

    viewMode_ = on;
    if (HumanPuppet* puppet = actor_->puppet()) puppet->viewModeSet(on ? kViewModeInteraction : 0, kViewModeBlendTime);
}

void BehaviourInteraction::exit(bool aborted) {
    // 0x100FA480: the template's use over (vt+0xCC), the collisions back, the camera back to the
    // first person (0x101935F0(0)), interactions allowed again, with the third-person view the
    // weapon raised (0x100E5870, waiting unless aborted), the render-parameter modifier off, the
    // soft collision's excluded bits 6 cleared; a generic action 0x1000008 or 0x1000009 (a corpse's
    // loot) arms the six frames after which the actor is put back at the frame the enter kept
    // (0x100E0770); the view mode back.
    loot_trace::line("interaction 0x34 EXIT: aborted %d state %d", aborted ? 1 : 0, state_);
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    template_ = interactionTemplate();

    if (template_) {
        template_->endUse(aborted);
        if (puppet)
            for (i32 i = 0; i < template_->unColCount(); i++) puppet->unColRemove(template_->unColObject(i));
    }

    if (CAM_PlayableActorCamera* camera = actor.camera()) camera->firstPersonRequest(false);

    actor.interactionsAllow(true);

    if (template_ && template_->needToUseThirdPersonView()) actor.raiseWeapon(!aborted);

    if (template_)
        if (const i32 id = template_->renderParamId(); id != -1)
            if (MDF* modifier = g_AIFunctionTable->WOR_MDFGetByID(kRenderParamModifierClass, id))
                g_AIFunctionTable->MDF_ControlApplySet(modifier, 0);

    puppet = actor.puppet();
    if (puppet) puppet->softColGet()->excludedSet(0, kSoftColExcludedBits);

    if (template_) {
        const i32 genericAction = template_->genericAction();  // vt+0xB0
        if (genericAction == kGenericBodyLoot || genericAction == kGenericBodyLootExit) actor.interactionFrameRestore();
    }

    if (viewMode_ && puppet) puppet->viewModeSet(0, kViewModeBlendTime);
}

void BehaviourExtractVirucide::enter(bool resumed) {
    BehaviourInteraction::enter(resumed);

    if (InteractiveTemplate* interactiveTemplate = interactionTemplate())
        if (DRCManager* drc = DRCManager::instance())
            drc->mashingOpen(doctor_ ? kMashingModeEye : kMashingModeSerum, interactiveTemplate->object);
}

void BehaviourExtractVirucide::reachTeleportAtPoint(Gear::Mat4& frame, bool& cut) {
    // 0x100FE650: no sweeps; the actor placed at the point, the aim orientation not reset, a cut, which the final
    // placement then is not
    actor_->placeAt(framePosition(frame), frameSight(frame), frameUp(frame), false, false, false, true);
    cut = false;
}

void BehaviourExtractVirucide::reachTeleportAtWaypoint(const Gear::Mat4& frame) {
    // 0x100FE650: 0x1025C8C0(point, sight, up, 0, 0, 1, 1)
    actor_->placeAt(framePosition(frame), frameSight(frame), frameUp(frame), false, false, true, true);
}

void BehaviourExtractVirucide::exit(bool aborted) {
    BehaviourInteraction::exit(aborted);

    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->mashingClose();
}

namespace {

// The actor's first-person puppet (+0xBC's vt+0x94(0))
Puppet* firstPuppet(PlayableActor& actor) { return actor.puppet() ? actor.puppet()->puppetOfKind(0) : nullptr; }

// Its object's Shape_Manager's part 8 (0x100717C0 → 0x1027B7F0)
void bodyPart8Show(PlayableActor& actor, bool show) {
    Puppet* puppet = firstPuppet(actor);
    if (!puppet || !puppet->object) return;

    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(puppet->object)) shapes->partsShow(kBackpackPart, show);
}

}  // namespace

std::unique_ptr<Behaviour> behaviourBackpackMake() { return std::make_unique<BehaviourBackpack>(); }

void BehaviourBackpack::enter(bool) {
    // 0x100F6CC0
    f32 lowering = 1.0f;
#ifdef ZD_VR
    onPad_ = actor_->padInHand();
    if (onPad_) lowering = -1.0f;
#endif
    actor_->lowerWeapon(lowering);  // 0x100E5A40(1)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = kStateWaitLowered;
}

i32 BehaviourBackpack::update(f32, bool abort) {
    // 0x100FADD0
    DRCManager* drc = DRCManager::instance();
    if (!drc) return kFailed;

    i32 result = kRunning;
    if (abort) {
        drc->groupOneCurrentClear();  // 0x102AAB50
        result = kAborted;
    }

    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();  // +0xBC
    CAM_PlayableActorCamera* camera = actor.camera();  // +0xBC4

#ifdef ZD_VR
    if (onPad_) {
        if (result == kAborted) return result;
        if (!drc->inventoryShown()) return kDone;
        if (!actor.padInHand()) drc->closeAsk();
        return kRunning;
    }
#endif

    switch (state_) {
        case kStateWaitLowered:
            if (actor.loweredOrNone()) {  // 0x100E6D30
                // The camera's third person (0x10193610) with 0x100F5290's parameters: the custom
                // camera (mode 5) on the actor's object (+0x1C), its action set 0 (the actions 1 to
                // 4), the identity matrix (DAT_1035C090), no blend times, the focal −1 (the
                // camera's m_CustomCam_Focale), the flags 1, 1, 1 (the lag follows the pad)
                if (camera) {
                    camera->thirdPersonRequest(
                        camModeParamsCustom(actor.object, 0, Gear::Mat4{}, 0.0f, 0.0f, -1.0f, true, true, true));
                    camera->limitsSet(-1.0f, 1.0f, -1.0f, 1.0f);  // +0x154..+0x160
                }

                if (puppet) puppet->playAction(kSearchStart, false, false, 0);  // 0x1025BF60
                state_ = kStateSearchStart;

                // (0x100F4F50: the parameters' object reference let go)
                return result;
            }

            if (!drc->inventoryShown()) {  // (0x1002FC80, 0x102ABDD0)
                state_ = kStateClosing;
                return result;
            }

            break;
        case kStateSearchStart: {
            // The bag, once a third-person puppet exists (+0xBC's vt+0x94(2): the views' set-up,
            // 0x100E47B0, made the actor's puppet the third person's for the kneel): its main
            // puppet's (vt+0x94(0)) backpack object (vt+0x1B8, m_BackpackTemplate's copy,
            // GPE_BackPack.obj) rendered (OBJ_ControlRenderSet) and linked to its bone 0x9BD6CFAB
            // (0x10272150), kept (+0xC, 0x1000B810); the outfit's backpack part off
            if (!bag_ && puppet && puppet->puppetOfKind(2))
                if (auto* mainPuppet = dynamic_cast<HumanPuppet*>(puppet->puppetOfKind(0)))
                    if (OBJ* bagObject = mainPuppet->backpackObject()) {
                        g_AIFunctionTable->OBJ_ControlRenderSet(bagObject, 1);
                        bagLink_ = mainPuppet->boneLink(bagObject, kBagBone, nullptr);
                        bag_ = bagObject;
                    }

            bodyPart8Show(actor, false);
            const i32 currentAction = puppet ? puppet->actions().action() : -1;  // +0xE8

            if (!drc->inventoryShown()) {
                f32 ratio = 1.0f;
                if (currentAction == kSearchStart)
                    if (Puppet* first = firstPuppet(actor)) ratio = first->actions().nodeRatio(-1);  // 0x10273260

                if (puppet) puppet->playAction(kSearchEnd, false, false, 0);
                ratio = 1.0f - ratio;
                if (kSearchEndRatioLimit - ratio < 0.0f) ratio = kSearchEndRatioLimit;
                if (Puppet* first = firstPuppet(actor)) first->actions().ratioSet(ratio);  // 0x10273610
                state_ = kStateSearchEnd;

                return result;
            }

            if (currentAction == kSearchStart && puppet && puppet->actions().notPlaying(kSearchStart)) {  // 0x1025BE80
                puppet->playAction(kSearch, false, false, 0);
                state_ = kStateSearch;
                return result;
            }

            break;
        }
        case kStateSearch:
            if (!drc->inventoryShown()) {
                if (puppet) puppet->playAction(kSearchEnd, false, false, 0);
                state_ = kStateSearchEnd;
                if (camera) camera->flag1EDSet(false);  // +0x1ED
                return result;
            }

            break;
        case kStateSearchEnd: {
            if (!puppet || puppet->actions().action() != kSearchEnd) {
                if (camera) camera->firstPersonRequest(true);  // 0x101935F0(1)
                state_ = kStateClosing;
                return result;
            }

            Puppet* first = firstPuppet(actor);
            if (first && kBagReleaseRatio < first->actions().nodeRatio(-1)) {
                if (camera) camera->firstPersonRequest(false);  // 0x101935F0(0)
                bagRelease(actor);
                bodyPart8Show(actor, true);
                state_ = kStateClosing;
            }

            break;
        }
        case kStateClosing:
            if (result != kAborted && camera && camera->blend() == 0.0f) return kDone;  // (+0x38)
            break;
        default:
            break;
    }

    return result;
}

void BehaviourBackpack::bagRelease(PlayableActor& actor) {
    // 0x100FADD0's state 3 and 0x100F8E00: the bag (+0xC, while it's there) hidden
    // (OBJ_ControlRenderSet 0), its link undone on the main puppet (0x102722D0) and let go
    if (!bag_) return;

    g_AIFunctionTable->OBJ_ControlRenderSet(bag_, 0);
    if (bagLink_ != -1)
        if (Puppet* mainPuppet = firstPuppet(actor)) mainPuppet->boneUnlink(bagLink_);

    bag_ = nullptr;
}

void BehaviourBackpack::exit(bool aborted) {
    // 0x100F8E00
    PlayableActor& actor = *actor_;
    bagRelease(actor);

    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->closeAsk();  // 0x102ACC00

    actor.raiseWeapon(true);  // 0x100E5870(1)
#ifdef ZD_VR
    if (onPad_) return;
#endif
    if (CAM_PlayableActorCamera* camera = actor.camera()) camera->firstPersonRequest(true);  // 0x101935F0(1)

    // Not aborted: the actor's puppet's kind 0 (vt+0x94(0): still the third person's, which the
    // first person takes the look from when it's swapped back, stateFrom) looks along its object's
    // sight and banking (vt+0x2C, vt+0x34), level (pitch 0: vt+0x108)
    if (!aborted)
        if (Puppet* puppet = firstPuppet(actor); puppet && puppet->object)
            if (auto* human = dynamic_cast<HumanPuppet*>(puppet))
                human->lookSet(puppet->object->sightGet(), puppet->object->bankingGet(), 0.0f);
}

namespace {

APPAim* scanner() {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;  // 0x1002FC80(0x12)
}

}  // namespace

std::unique_ptr<Behaviour> behaviourScannerMake() { return std::make_unique<BehaviourScanner>(); }

void BehaviourScanner::modelUnlink() {
#ifdef ZD_VR
    // In the player's own hand it is linked to nothing
    if (actor_ && actor_->scannerInHand())
        if (APPAim* application = scanner()) {
            application->heldSet(false);
            if (OBJ* model = application->scannerObject()) model->controlRenderSet(false);
        }
#endif

    // (+0xC, its puppet's object +0x10 resolved and that object's puppet, 0x10140E70)
    if (link_ == -1) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* linkedObject = linked_ ? ai.SCR_ObjRefResolve(linked_) : nullptr;
    Puppet* puppet = linkedObject ? instanceOf<Puppet>(linkedObject) : nullptr;

    if (!puppet) return;

    // 0x102722D0: the link undone when it exists (TBL_LinkExists, TBL_LinkDestroy), −1
    if (MDF* table = puppet->table(); table && ai.TBL_LinkExists(table, link_) != 0) ai.TBL_LinkDestroy(table, link_);

    link_ = -1;
    if (APPAim* application = scanner())
        if (OBJ* model = application->scannerObject()) model->controlRenderSet(false);
}

bool BehaviourScanner::keyHeld(const PlayableActor& actor) {
    // 0x100E2350
    const PlayerManager* playerManager = actor.manager();

    // The Fly cheat's combination (LB and RB, action 1) answers "not held" first (0x100DD180, 0x101242A0)
    if (cheatFlyHeld(playerManager)) return false;

    const HumanPuppet* puppet = actor.puppet();
    if (!puppet || !puppet->onGround()) return false;  // (vt+0xCC)

    return playerManager && playerManager->held(action::Scanner);
}

void BehaviourScanner::enter(bool resumed) {
    // 0x100F8050
    if (resumed) {
        state_ = kStateLowered;
        timer_ = 0.0f;
        return;
    }

    link_ = -1;
    linked_ = nullptr;
    PlayableActor& actor = *actor_;
    f32 lowering = 1.0f;
#ifdef ZD_VR
    // In the player's own hand it is up at once: no arms put the weapon away
    actor.scannerInHandSet(g_io_Interface->hands().tracked);
    if (actor.scannerInHand()) {
        lowering = -1.0f;
        if (Weapon_Entity* weapon = actor.weaponInHand()) weapon->swapOutSound();
    }
#endif
    actor.lowerWeapon(lowering);  // 0x100E5A40(1)
    actor.scannerRaisedSet(true);  // +0xCAE

    if (HumanPuppet* puppet = actor.puppet())
        if (Puppet* firstPerson = puppet->puppetOfKind(1))
            firstPerson->categorySet(kCategoryAiming);  // (+0xBC vt+0x94(1), vt+0x120(5))

    actor.setGait(kGaitAim);  // 0x100E0780(2)
    aim_ = owner_->object->sightGet();  // (the object's vt+0x2C)
    actor.interactionsAllow(false);  // +0xF60
    actor.weaponFlagsSet(kWeaponFlagScanner);  // +0xDE8 |= 2, the prompt (0x100E6330)
    state_ = kStateWaitingForWeapon;
    timer_ = 0.0f;
}

// The float arithmetic of the scanner's update and its steps is not fused into multiply-adds; the pragma applies to
// all the code after it in the file (the original kept it inside update).
#pragma clang fp contract(off)

void BehaviourScanner::modelLink(HumanPuppet* puppet) {
    // Once, with the third-person puppet (+0xBC's vt+0x94(2)): the scanner's model
    // (m_scannerObject, GPE_DRC.obj) linked to its table on the bone 0x9820BF06 at no offset
    // (0x10272150: TBL_LinkCreate, TBL_LinkOffsetSet with the identity, DAT_1035C090), the
    // puppet's object kept (+0x10, OBJ_ObjRefGet) and the model rendered (vt+0x74(1))
    if (link_ == -1)
        if (Puppet* thirdPerson = puppet ? puppet->puppetOfKind(2) : nullptr)
            if (APPAim* application = scanner()) {
                OBJ* model = application->scannerObject();
                const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                if (MDF* table = thirdPerson->table()) {
                    link_ = i32(ai.TBL_LinkCreate(table, i64(kRightProp1Bone), model));
                    const Gear::Mat4 identity;
                    ai.TBL_LinkOffsetSet(table, link_, &identity);
                }

                linked_ = thirdPerson->object ? ai.OBJ_ObjRefGet(thirdPerson->object) : nullptr;
                if (model) model->controlRenderSet(true);
            }
}

void BehaviourScanner::loopLean(Puppet& firstPerson, f32 angle) {
    // 0x10102830: within 1.3 rad the loop's tree variables (vt+0x13C on the
    // first person, action 351) lean to the side the scanner's sight is on:
    // 0 and 1 for a turn to the left (angle / 1.3, 1 - that), 1 and 2 for the
    // right (1 - |angle| / 1.3, |angle| / 1.3), then 3..7 fixed. A kit action
    // without that tree takes none of them (Puppet::actionVariableSet)
    const f32 lean = std::fabs(angle) * kLoopLeanScale;  // DAT 1 / 1.3
    f32 right = 0.0f;

    if (0.0f <= angle) {
        firstPerson.actionVariableSet(kScannerLoop, 0, lean);
        firstPerson.actionVariableSet(kScannerLoop, 1, 1.0f - lean);
    } else {
        right = lean;
        firstPerson.actionVariableSet(kScannerLoop, 0, 0.0f);
        firstPerson.actionVariableSet(kScannerLoop, 1, 1.0f - right);
    }

    firstPerson.actionVariableSet(kScannerLoop, 2, right);
    firstPerson.actionVariableSet(kScannerLoop, 3, 0.0f);
    firstPerson.actionVariableSet(kScannerLoop, 4, 1.0f);
    firstPerson.actionVariableSet(kScannerLoop, 5, 0.0f);
    firstPerson.actionVariableSet(kScannerLoop, 6, 1.0f);
    firstPerson.actionVariableSet(kScannerLoop, 7, 0.0f);
}

void BehaviourScanner::raisedTurns(HumanPuppet* puppet, const Gear::Vec3& sight) {
    // The pad's turns toward the scanner's sight: the loop's blend within 1.3 rad (its
    // weights, vt+0x13C), else 354 / 355; after the take-out, the loop; a turn over (or past 0.95 of it and still
    // more than 1 rad off): the loop, or 356 / 357
    const i32 current = puppet ? puppet->actions().action() : -1;  // (+0xE8)
    const f32 angle = signedAngle({sight.x, sight.y, 0.0f}, {aim_.x, aim_.y, 0.0f}, kUp);  // 0x10300540

    switch (current) {
        case kScannerLoop:
            if (kLoopTurnAngle < angle) {
                puppet->playAction(kScannerTurnLeft, false, true, 0);
            } else if (angle < -kLoopTurnAngle) {
                puppet->playAction(kScannerTurnRight, false, true, 0);
            } else if (Puppet* firstPerson = puppet->puppetOfKind(0)) {
                loopLean(*firstPerson, angle);
            }

            break;
        case kScannerScary:
            break;
        case kScannerTurnLeft:
        case kScannerTurnRight:
        case kScannerTurnLeft2:
        case kScannerTurnRight2:
            if (puppet->actions().notPlaying(current)) {  // 0x1025BE80
                puppet->playAction(kScannerLoop, false, false, 0);
            } else if (Puppet* firstPerson = puppet->puppetOfKind(0);
                       firstPerson && kTurnEndRatio < firstPerson->actions().nodeRatio(current)) {
                const f32 again = signedAngle({sight.x, sight.y, 0.0f}, {aim_.x, aim_.y, 0.0f}, kUp);
                if (kSecondTurnAngle < again)
                    puppet->playAction(kScannerTurnLeft2, false, true, 0);
                else if (again < -kSecondTurnAngle)
                    puppet->playAction(kScannerTurnRight2, false, true, 0);
            }

            break;
        default:
            if (puppet && !puppet->actions().pending(kScannerTakeOut) && puppet->actions().notPlaying(kScannerTakeOut))
                puppet->playAction(kScannerLoop, false, false, 0);  // 0x1025BEC0, 0x1025BE80
            break;
    }
}

i32 BehaviourScanner::updateWaitingForWeapon(PlayableActor& actor, HumanPuppet* puppet, DRCManager* drc,
                                             bool cameraSettled) {
    // The weapon down (0x100E6D30): released with the camera settled, done; else the
    // scanner opened (0x102ACAF0) and the pad raised (350, 0x1025BF60(350, 0, 1)), state 1
    if (!actor.loweredOrNone()) return kRunning;

    if ((!actor.scannerRaised() || !keyHeld(actor)) && cameraSettled) return kDone;

    if (drc) drc->scannerOpen();
    if (puppet) puppet->playAction(kScannerTakeOut, false, true, 0);
    state_ = kStateRaised;

    return kRunning;
}

void BehaviourScanner::updateRaised(PlayableActor& actor, HumanPuppet* puppet, bool cameraSettled) {
#ifdef ZD_VR
    // In the player's own hand (APPAim::hold): the body and the look stay the player's
    if (actor.scannerInHand()) {
        APPAim* application = scanner();
        if (OBJ* model = application && application->shown() ? application->scannerObject() : nullptr) {
            model->controlRenderSet(true);
            application->heldSet(true);
        }

        if ((!actor.scannerRaised() || !keyHeld(actor)) && cameraSettled) {
            timer_ = 0.0f;
            state_ = kStateReleased;
        }

        return;
    }
#endif

    // The scanner's model linked once (0x10272150)
    modelLink(puppet);

    // The scanner's sight (0x101D7F00: its view's +0x1FC) kept (+0x14)
    if (APPAim* application = scanner(); application && application->object) aim_ = application->object->sightGet();

    Puppet* firstPerson = puppet ? puppet->puppetOfKind(0) : nullptr;  // (+0xBC vt+0x94(0))
    const Gear::Vec3 sight =
        firstPerson && firstPerson->object ? firstPerson->object->sightGet() : owner_->object->sightGet();

    if ((!actor.scannerRaised() || !keyHeld(actor)) && cameraSettled) {
        // Released: state 2
        timer_ = 0.0f;
        state_ = kStateReleased;
    } else {
        raisedTurns(puppet, sight);
    }

    // The command: the body's sight kept, the look along the scanner's (0x1000CBA0, 0x1025A4C0
    // twice, 0x1025B880)
    EntityCommand command;
    command.sight.direction(sight);
    command.look.direction(aim_);
    actor.commandSubmit(command);
}

void BehaviourScanner::updateReleased(PlayableActor& actor, HumanPuppet* puppet, f32 dt) {
    // Released: within 0.3 s the key again (with the scanner raised): back to the take-out at
    // what the take-in left (0x10273260, 0x10273610), state 1; past it the camera's first
    // person (0x101935F0(0)), state 3
    timer_ = dt + timer_;

    if (timer_ <= kReleaseWindow) {
        if (actor.scannerRaised() && keyHeld(actor)) {
            Puppet* firstPerson = puppet ? puppet->puppetOfKind(0) : nullptr;
            const f32 ratio = firstPerson ? firstPerson->actions().nodeRatio(-1) : 0.0f;
            if (puppet) puppet->playAction(kScannerTakeOut, false, true, 0);
            if (firstPerson) firstPerson->actions().ratioSet(1.0f - ratio);
            state_ = kStateRaised;
            timer_ = 0.0f;
        }
    } else {
        if (CAM_PlayableActorCamera* camera = actor.camera()) camera->firstPersonRequest(false);
        state_ = kStateLowered;
    }
}

i32 BehaviourScanner::updateLowered(PlayableActor& actor) {
    // Lowered: the scanner's model unlinked from the puppet it was linked to (+0x10 resolved,
    // its AI 0x10140E70; 0x102722D0) and hidden (vt+0x74(0)); the body turned to the scanner's
    // horizontal sight (0x1025C8C0 with it, look and cut) and the command along it (exact); done
    modelUnlink();
#ifdef ZD_VR
    if (actor.scannerInHand()) return kDone;
#endif

    Gear::Vec3 horizontal{aim_.x, aim_.y, 0.0f};
    if (1e-07f < std::fabs(horizontal.x) || 1e-07f < std::fabs(horizontal.y)) {
        const f32 inverseLength = 1.0f / std::sqrt(horizontal.x * horizontal.x + horizontal.y * horizontal.y);
        horizontal = {horizontal.x * inverseLength, horizontal.y * inverseLength, inverseLength * 0.0f};
        actor.placeAt(owner_->object->posGet(), horizontal, Gear::Vec3{0.0f, 0.0f, 1.0f}, false, false, true, true);

        EntityCommand command;
        command.sight.direction(horizontal);
        command.sight.exact = true;
        command.look.direction(aim_);
        actor.commandSubmit(command);
    }

    return kDone;
}

i32 BehaviourScanner::update(f32 dt, bool abort) {
    // 0x10102830
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();  // +0xBC
    const CAM_PlayableActorCamera* camera = actor.camera();
    DRCManager* drc = DRCManager::instance();
    i32 result = kRunning;

    // The camera's blend (+0xBC4's +0x38) over: the scanner may be let down
    const bool cameraSettled = !camera || camera->blend() == 0.0f;

    switch (state_) {
        case kStateWaitingForWeapon:
            result = updateWaitingForWeapon(actor, puppet, drc, cameraSettled);
            break;
        case kStateRaised:
            updateRaised(actor, puppet, cameraSettled);
            break;
        case kStateReleased:
            updateReleased(actor, puppet, dt);
            break;
        case kStateLowered:
            result = updateLowered(actor);
            break;
        default:
            break;
    }

    // Aborted, or the pad jammed (the DRC manager's +0x660): 3
    if (abort || (drc && drc->jammed())) result = kAborted;

    return result;
}

void BehaviourScanner::exit(bool) {
    // 0x100F9FB0
    PlayableActor& actor = *actor_;
    if (DRCManager* drc = DRCManager::instance()) drc->scannerClose();  // 0x102ACDC0

    actor.scannerRaisedSet(false);  // +0xCAE
    actor.weaponFlagsClear(kWeaponFlagScanner);  // +0xDE8's 2 (0x100E6330)
    actor.interactionsAllow(true);  // +0xF60

    if (HumanPuppet* puppet = actor.puppet()) {
        // The puppets of kinds 1 and 2 back to category 0 from 5 (0x102720B0, vt+0x120)
        for (int kind : {1, 2})
            if (Puppet* kindPuppet = puppet->puppetOfKind(kind); kindPuppet && kindPuppet->category(kCategoryAiming))
                kindPuppet->categorySet(kCategoryNeutral);

        if (puppet->gait() == kGaitAim) actor.setGait(kGaitWalk);  // (vt+0x90 -> vt+0x1A4; 0x100E0780(0))
    }

    // The scanner's model unlinked (0x102722D0) and its render off (m_scannerObject vt+0x74(0))
    modelUnlink();
    actor.raiseWeapon(true);  // 0x100E5870(1)
    if (CAM_PlayableActorCamera* camera = actor.camera()) camera->firstPersonRequest(false);  // 0x101935F0(0)
}

void BehaviourPlayerAction::enter(bool) {
    // 0x100F8170: the weapon put away at once (the actor's vt+0x12C, then 0x100E5A40(-1): a
    // non-positive speed calls the lowering's end 0x100E62B0 directly), then the actor's
    // 0x1025BF60(+8, 0, 0): the action on its puppet (vt+0x128)
    if (actor_) actor_->lowerWeapon(-1.0f);
    if (Puppet* puppet = owner_ ? owner_->puppet() : nullptr) puppet->playAction(action_, false, false, 0);
}

i32 BehaviourPlayerAction::update(f32, bool abort) {
    // 0x10103090: done once the actor's 0x1025BE80(+8) finds the action over (its puppet's
    // 0x10273350; done without a puppet); else running, or aborted when asked
    const Puppet* puppet = owner_ ? owner_->puppet() : nullptr;
    if (!puppet || puppet->actions().notPlaying(action_)) return kDone;

    return abort ? kAborted : kRunning;
}

void BehaviourPlayerAction::exit(bool aborted) {
    // 0x100FA1C0: aborted, the action stopped (0x1025BFC0); the weapon raised with behaviour 0x48
    // (vt+0x12C, then 0x100E5870(1)). For action 500 with the player manager: the award manager's
    // award 6 (0x102B12E0(6, 1) on the game manager's +0x6C) and 0x1019F8A0, an empty function.
    // The award also runs when this action is aborted.
    if (aborted)
        if (Puppet* puppet = owner_ ? owner_->puppet() : nullptr) puppet->stopAction(action_);

    if (actor_) actor_->raiseWeapon(true);

    if (action_ == kRebirthWakeAction && PlayerManager::instance())
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(6);
}

}  // namespace Rabbids
