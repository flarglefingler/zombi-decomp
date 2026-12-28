// CAM_PlayableActorCamera (source): the player's camera (CineCAM_mesh.obj's AI). It keeps the first person's view and
// the third person's views (m_CamMode 0 to 5) relative to the target puppet's head frame, switches between the two
// modes from the requests (the grab's kills, the player's death, the backpack), keeps the third person's view out of
// the walls with a sphere cast, runs the custom camera (mode 5: GPE_Camera.obj, an action picked by rays) and starts
// the water on the lens. FLAGGED: built with -ffp-contract=off (see the pragmas below).
// Was: cam_playable_actor_camera.cpp, cam_playable_actor_camera_collision.cpp, cam_playable_actor_camera_custom.cpp,
// cam_playable_actor_camera_modes.cpp, cam_playable_actor_camera_third.cpp.
// Specified by docs/player.md, Camera (the modes, the third person's views, the collision) and docs/gameplay/water.md 4
// (the water on the lens).

#include "Rabbids/Camera/CAM_PlayableActorCamera.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Abi/AiEngineInterface.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Audio/Music.h"

namespace Rabbids {

namespace {

// The camera's modes (mode_, prevMode_; docs/player.md, Camera): 1 the first person (from the init), 2 the others,
// which m_CamMode picks
constexpr i32 kModeFirstPerson = 1;
constexpr i32 kModeOther = 2;

// (The base camera's contexts, m_cameraContext set by 0x10190A00: kContextFirstPerson and kContextThirdPerson,
// CAM_BaseCamera's.)

// m_CamMode's values (+0xD4, the data's; docs/player.md, Camera)
constexpr i32 kCamModeAttachedToBone = 0;
constexpr i32 kCamModeLookToAim = 1;
constexpr i32 kCamModeLocalOffset = 2;
constexpr i32 kCamModeGlobalOffset = 3;
constexpr i32 kCamModeAttachedToObject = 4;
constexpr i32 kCamModeCustom = 5;

// The request slot (+0x278, the last asked wins): none, the first person (0x101935F0), mode 2 with an m_CamMode
// (0x10193630), mode 2 with a parameter block (0x10193610)
constexpr i32 kRequestNone = 0;
constexpr i32 kRequestFirstPerson = 1;
constexpr i32 kRequestThirdPersonMode = 2;
constexpr i32 kRequestThirdPersonParams = 3;

// The puppet's kind (+0x288): the view in the puppet's frame is kept apart for each (0x10194DE0)
constexpr int kPuppetKindFirstPerson = 1;
constexpr int kPuppetKindThirdPerson = 2;

// The action signal lists the view reads on the puppet's action (vt+0x64): 9000 asks for mode 2 (request 3), 9001 for
// the first person
constexpr i64 kSignalThirdPerson = 9000;
constexpr i64 kSignalFirstPerson = 9001;

// The game flags' bits 3, 4 and 8 (0x8, 0x10, 0x100: the torch's own test), any of which hides the scannables' markers
// (0x10193660)
constexpr u32 kGameFlagsNoMarkers = 0x10u | 0x100u | 0x8u;

// The modifier classes read on an object (OBJ_MDFGet, the component class): the action kit (the camera's shakes,
// Cam_Shk.ack; the custom camera's CAM_GPE.ack) and the skeleton
constexpr i64 kMdfActionKit = 0xF;
constexpr i64 kMdfSkeleton = 6;

// The bones of the custom camera's skeleton (GPE_Camera.obj), which its actions (GPE_Camera.aci) move: the camera's
// and the target's. The target bone is also the start of the collision cast in mode 5.
constexpr u32 kCameraBone = 0x9CC8DB4C;
constexpr u32 kTargetBone = 0x4D0FA0DC;

// The third person's head bone: the start of the collision cast in modes 0 to 3
constexpr u32 kHeadBone = 0x07C159A2;

// The puppet's DYN shapes the custom camera's target and the cast's start are kept within: shape 0, the body (its
// size, its position), and shape 2 (the segment's upper end when the puppet has an actor and the shape exists)
constexpr i64 kDynBodyShape = 0;
constexpr i64 kDynUpperShape = 2;  // [I] named by its use as the body segment's upper end (0x101945F0, 0x101936C0)

// The physics queries: the main world (worldGet(0)), the view cast's query context (0) and the custom pick's rays (2);
// the query flags any (0x1047) and all (0x30000) the cast asks for (0x10062230)
constexpr i32 kMainWorld = 0;
constexpr i32 kQueryContextView = 0;
constexpr i32 kQueryContextPick = 2;
constexpr u32 kQueryMaskAny = 0x1047;
constexpr u32 kQueryMaskAll = 0x30000;

// The collision (0x101945F0): the cast's sphere radius (a tenth of a metre), and in mode 5 the fraction of
// the way and the time on an action (in s) that make a blocked view ask the pick for another action
constexpr f32 kCastSphereRadius = 0.1f;
constexpr f32 kBlockedFractionOfWay = 0.3f;
constexpr f32 kBlockedActionTime = 2.0f;

// The custom camera's target kept within the puppet's body: the start pulled to this fraction of the body's size from
// the segment (0x101945F0, 0x101936C0)
constexpr f32 kBodyKeepFraction = 0.95f;

// Look to aim (m_CamMode 1): the object's sight turned this far of the way to the look (0x103006B0)
constexpr f32 kLookToAimTurn = 0.9f;

// The lag's smoothing rate (0x10194DE0): per second
constexpr f32 kLagRate = 3.3f;

// The player's death (0x10191E10): the death's sound item on the sound helper, the music asked for (its set's number:
// 0x29 Mus_Endure_SafeHouse_Outro.set, 0x41 Mus_Escape_Nightmare_Part2_Outro.set), the music's priority (and the
// priority playing; 0x102BBA80) and the map (the game flow's +0xA8) where the Nightmare's music plays
constexpr i32 kDeathSoundItem = 10;
constexpr i32 kMusicDeath = 0x29;
constexpr i32 kMusicDeathNightmare = 0x41;
constexpr i32 kMusicDeathPriority = 4000;
constexpr i32 kMapNightmare = 0x68;
constexpr u32 kSoundItemNoSlot = 0xFFFFFFFFu;  // [I] the −1 the DLL passes as 0x1003A180's sixth argument, widened

}  // namespace

void CAM_PlayableActorCamera::frameEnd() {
    // 0x10193660: the base's (0x10190910), then, with the game flags' bits 3, 4 and 8 clear (0x8,
    // 0x10, 0x100: the torch's own test) and the game manager's HUD gauges shown (0x10288C10), the
    // game manager's walk of the scannables (0x10289BA0)
    CAM_BaseCamera::frameEnd();
    const GameFlow* flow = GameFlow::instance();
    if (flow && (flow->flags() & kGameFlagsNoMarkers)) return;

    GameManager* gameManager = GameManager::instance();
    if (gameManager && gameManager->hudGaugesShown()) gameManager->scannableMarkers();
}

CAM_PlayableActorCamera::CAM_PlayableActorCamera(const reflx::View& camera) : CAM_BaseCamera(camera) {
    // The registration 0x10195CD0's fields (the base's, m_DisplayTarget, m_Focale_Current and
    // m_cameraContext, read by CAM_BaseCamera)
    Tuning tuning(camera, kClassName);
    m_FirstToThirdBlendTime = tuning.readFloat("m_FirstToThirdBlendTime");
    m_FirstToThirdBlendFactor = curveGet(tuning.readKey("m_FirstToThirdBlendFactor"));
    m_ThirdToFirstBlendTime = tuning.readFloat("m_ThirdToFirstBlendTime");
    m_ThirdToFirstBlendFactor = curveGet(tuning.readKey("m_ThirdToFirstBlendFactor"));
    camMode_ = tuning.readInt("m_CamMode");
    m_Attached_To_Bone_Offset = tuning.readVec3("m_Attached_To_Bone_Offset");
    m_Attached_To_Bone_Focale = tuning.readFloat("m_Attached_To_Bone_Focale");
    m_Look_To_Aim_Offset = tuning.readVec3("m_Look_To_Aim_Offset");
    m_Look_To_Aim_Focale = tuning.readFloat("m_Look_To_Aim_Focale");
    m_Local_Offset = tuning.readVec3("m_Local_Offset");
    localAngle_ = tuning.readVec3("m_Local_Angle");
    m_Local_Offset_Focale = tuning.readFloat("m_Local_Offset_Focale");
    m_Global_Offset = tuning.readVec3("m_Global_Offset");
    globalAngle_ = tuning.readVec3("m_Global_Angle");
    m_Global_Offset_Focale = tuning.readFloat("m_Global_Offset_Focale");
    m_Attached_To_Object_Focale = tuning.readFloat("m_Attached_To_Object_Focale");
    m_CustomCam_Focale = tuning.readFloat("m_CustomCam_Focale");
    customObjectKey_ = tuning.readKey("m_CustomCam_Object");
    // (The constructor 0x10192890: +0x164 and +0x1A4 the identity, +0x1F8 too, +0x238 set.)
    // m_EmptyObject is null in the instance, so the view object is the camera itself (0x10195860)
}

void CAM_PlayableActorCamera::reset() {
    // 0x10192170: the base's (0x10190E80); the object's action kit (MDF 0xF, the shakes'
    // Cam_Shk.ack); +0xB8 cleared; not dead (without the death's sound)
    CAM_BaseCamera::reset();
    kit_ = g_AIFunctionTable->OBJ_MDFGet(object, kMdfActionKit, 0);
    if (dead_) dead_ = false;
}

void CAM_PlayableActorCamera::init() {
    // 0x10195860: first person; (0x10192030: the m_EmptyObject's bone link, none); the data's
    // blend times kept for the requests that don't give theirs; no request; the view limits
    // (+0x154: −1, 1, −1, 1) and the last view the identity; the custom camera's object (mode 5)
    // applied just before the camera, its action kit and skeleton; no custom action yet; the water
    // screen off (+0x300)
    mode_ = kModeFirstPerson;
    waterScreen_ = false;
    firstToThirdTime0_ = m_FirstToThirdBlendTime;
    thirdToFirstTime0_ = m_ThirdToFirstBlendTime;
    request_ = kRequestNone;
    lagFollowsPad_ = false;
    lag_[0] = lag_[1] = 0;
    limits_[0] = -1.0f;
    limits_[1] = 1.0f;
    limits_[2] = -1.0f;
    limits_[3] = 1.0f;
    lastView_ = Gear::Mat4{};
    collide_ = true;
    customKit_ = nullptr;
    customSkeleton_ = nullptr;
    customAction_ = -1;
    customTime_ = 0.0f;
    customInit();
}

void CAM_PlayableActorCamera::update(f32 dt) {
    // 0x10195AC0: the base's update (0x10190C40), then the water on the lens
    if (target_ && target_->puppet()) cameraUpdate(dt);
#ifdef ZD_VR
    if (target_ && target_->camera() == this) target_->handUpdate(dt);
#endif
    waterScreenCheck();
}

void CAM_PlayableActorCamera::waterScreenCheck() {
    // 0x10195AC0's end: the target's puppet (+0x30 vt+0xC) deeper than 0 in water (+0x294; [I] the
    // test reads the depth alone, which the ray zeroes out of water) puts the view under it while
    // the camera's object is below the surface (the puppet's object's z + the depth, strictly);
    // that or the actor's water curtain (+0x310) on its change (+0x300): the actor's water screen
    // started (0x100E5130, immediate when under the water) or let fade (0x100E5270(0))
    if (!target_ || !target_->puppet() || !object) return;
    Puppet* puppet = target_->puppet();
    bool under = false;
    if (0.0f < puppet->waterDepth()) {
        const f32 surface = puppet->object->posGet().z + puppet->waterDepth();
        under = object->posGet().z < surface;
    }

    const bool on = target_->underWaterCurtain() || under;
    if (waterScreen_ == on) return;

    if (on) {
        target_->waterScreenStart(under);
    } else {
        target_->waterScreenStop(false);
    }

    waterScreen_ = on;
}

f32 CAM_PlayableActorCamera::shakeDuration(i32 action) const {
    // 0x10191ED0
    const auto& ai = *g_AIFunctionTable;
    return kit_ && ai.ACT_ActionExists(kit_, action) ? ai.ACT_ActionDurationGet(kit_, action, 0) : 0.0f;
}

void CAM_PlayableActorCamera::shakeAction(i32 action) {
    const auto& ai = *g_AIFunctionTable;

    // 0x100E34D0's 0x10191F30 / 0x10191DA0: only restart a different or finished action.
    if (!kit_ || (ai.ACT_CurGet(kit_) == action && !ai.ACT_CurFinished(kit_))) return;

    if (action == -1) action = 0;  // 0x10191FE0
    if (ai.ACT_ActionExists(kit_, action)) ai.ACT_CurSet(kit_, action, 0);  // 0x10191F80
}

void CAM_PlayableActorCamera::contextSet(i32 context) {
    // 0x101944A0
    CAM_BaseCamera::contextSet(context);
    if (context == kContextFirstPerson) {
        mode_ = kModeFirstPerson;
        prevMode_ = kModeFirstPerson;
        return;
    }

    blend_ = 0;
    if (context == kContextThirdPerson) {
        mode_ = kModeOther;
        prevMode_ = kModeOther;
    }

    wayBackBlend_ = true;
}

// CAM_PlayableActorCamera's collision (vt+0x48, 0x101945F0): for a third-person puppet, a sphere
// cast from the puppet toward the view puts the view in front of what's in between, and in mode 5
// a view blocked close to the puppet asks the custom camera for another action. docs/player.md,
// Camera, The third person's views.
#pragma clang fp contract(off)
namespace {

// The row-vector product of a point in the puppet's object space: x X + y Y + z Z + T (the DLL's
// operand order)
Gear::Vec3 objectPoint(const Gear::Mat4& puppetMatrix, Gear::Vec3 local) {
    const f32* rows = puppetMatrix.m;
    return {rows[12] + ((rows[4] * local.y + rows[0] * local.x) + rows[8] * local.z),
            rows[13] + ((rows[5] * local.y + rows[1] * local.x) + rows[9] * local.z),
            rows[14] + ((rows[6] * local.y + rows[2] * local.x) + rows[10] * local.z)};
}

}  // namespace

// FLAGGED and left whole (123 lines): it calls header inline functions (mulRows, near3, linePlaneHit,
// closestOnSegment). Tried and reverted: a cut of the start (modes 0 to 3, mode 5) made the compiler inline the unit's
// own unfused copies (mulRows and closestOnSegment vanished from the asm compare), and a cut of the cast alone changed
// the float counts (fadd 18 -> 19, fsub 16 -> 14, fmul 27 -> 30, fcmp 12 -> 9). The paragraphs mark its steps (the
// start in modes 0 to 3, the start in mode 5, the cast, the mode 5 pick, the release).
void CAM_PlayableActorCamera::viewAfter(Gear::Mat4& view, f32) {
    // 0x101945F0
    if (!collide_ || !target_) return;  // +0x238

    HumanPuppet* puppet = target_->puppet();  // the target's vt+0xC
    if (!puppet || puppet->kind() != kPuppetKindThirdPerson) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 puppetMatrix;
    puppet->object->matrixGetM44(&puppetMatrix);  // vt+0x3C
    if (camMode_ < 0) return;

    Gear::Vec3 start;
    if (camMode_ <= kCamModeGlobalOffset) {
        // The start: where the puppet's vertical (its feet up its Z, a metre) meets the plane
        // through the view across the view's Z (the last view's when the view hasn't moved),
        // else its head bone
        const Gear::Vec3 viewPosition{view.m[12], view.m[13], view.m[14]};
        Gear::Vec3 normal{view.m[8], view.m[9], view.m[10]};
        const Gear::Vec3 lastPosition{lastView_.m[12], lastView_.m[13], lastView_.m[14]};

        // 0x100AA3B0
        if (near3(viewPosition, lastPosition, 1e-07f)) normal = {lastView_.m[8], lastView_.m[9], lastView_.m[10]};

        const Gear::Vec3 reversed{-normal.x, -normal.y, -normal.z};
        Gear::Vec3 planeHit;
        const Gear::Vec3 feet{puppetMatrix.m[12], puppetMatrix.m[13], puppetMatrix.m[14]};
        const Gear::Vec3 up{puppetMatrix.m[8], puppetMatrix.m[9], puppetMatrix.m[10]};

        if (linePlaneHit(&planeHit, feet, up, viewPosition, reversed)) {
            start = planeHit;
        } else {
            const Gear::Mat4 headFrame = mulRows(puppet->boneOrIdentity(kHeadBone), puppetMatrix);  // 0x10273E90
            start = {headFrame.m[12], headFrame.m[13], headFrame.m[14]};
        }
    } else if (camMode_ == kCamModeCustom) {
        // The custom camera's target bone, kept within the puppet's body: the segment from its
        // DYN's shape 0 up a metre (with an actor: to its shape 2 when it has one, then the point
        // nearest the actor's eye), the start pulled to 0.95 of shape 0's size from it
        if (!customSkeleton_ || !custom_) return;

        Gear::Mat4 customMatrix;
        Gear::Mat4 targetMatrix;
        custom_->matrixGetM44(&customMatrix);
        ai.SKL_OwnerGet(customSkeleton_, kTargetBone, &targetMatrix);
        targetMatrix = mulRows(targetMatrix, customMatrix);
        start = {targetMatrix.m[12], targetMatrix.m[13], targetMatrix.m[14]};

        if (MDF* dyn = puppet->dyn()) {  // +0x1F8
            Gear::Vec3 bodyLocal;
            ai.DYN_ZDMLocalPosGet(dyn, kDynBodyShape, &bodyLocal);
            const Gear::Vec3 segmentLower = objectPoint(puppetMatrix, bodyLocal);
            const f32 bodySize = ai.DYN_ZDMSizeGet(dyn, kDynBodyShape);
            Gear::Vec3 segmentUpper;

            if (Entity* actor = puppet->entity()) {  // +0xBC
                if (ai.DYN_ZDMTypeGet(dyn, kDynUpperShape) == -1) {
                    segmentUpper = {puppetMatrix.m[8] + segmentLower.x, puppetMatrix.m[9] + segmentLower.y,
                                    puppetMatrix.m[10] + segmentLower.z};
                } else {
                    Gear::Vec3 upperLocal;
                    ai.DYN_ZDMLocalPosGet(dyn, kDynUpperShape, &upperLocal);
                    segmentUpper = objectPoint(puppetMatrix, upperLocal);
                }

                segmentUpper = closestOnSegment(actor->eye(), segmentLower, segmentUpper);  // vt+0x5C
            } else {
                segmentUpper = {puppetMatrix.m[8] + segmentLower.x, puppetMatrix.m[9] + segmentLower.y,
                                puppetMatrix.m[10] + segmentLower.z};
            }

            const Gear::Vec3 nearest = closestOnSegment(start, segmentLower, segmentUpper);
            const f32 dx = nearest.x - start.x;
            const f32 dy = nearest.y - start.y;
            const f32 dz = nearest.z - start.z;

            if (std::sqrt((dy * dy + dx * dx) + dz * dz) > bodySize) {
                const f32 keep = bodySize * kBodyKeepFraction;
                const f32 sx = start.x - nearest.x;
                const f32 sy = start.y - nearest.y;
                const f32 sz = start.z - nearest.z;
                const f32 inv = 1.0f / std::sqrt((sy * sy + sx * sx) + sz * sz);

                start = {sx * inv * keep + nearest.x, sy * inv * keep + nearest.y, sz * inv * keep + nearest.z};
            }
        }
    } else {
        return;
    }

    // The cast: a 0.1 m sphere from the start to the view, the puppet's own bodies left out, the
    // query flags any 0x1047 and all 0x30000, one hit in world 0 (0x10062230, 0x10064DA0(1, 0))
    const Gear::Vec3 delta{view.m[12] - start.x, view.m[13] - start.y, view.m[14] - start.z};

    // 0x10012A20
    if (std::fabs(delta.x) <= 1e-07f && std::fabs(delta.y) <= 1e-07f && std::fabs(delta.z) <= 1e-07f) return;

    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* params = physicsInterface.queryParamsNew();
    physics::SphereSweep* sweep = physicsInterface.sphereSweepNew();

    sweep->set(kCastSphereRadius, &start, &delta);
    params->ignoreObject(puppet->object);
    params->queryMaskSet(kQueryMaskAny, 0);  // +0x10 / +0x14
    params->queryAllMaskSet(kQueryMaskAll, 0);  // +0x18 / +0x1C
    physics::World* world = physicsInterface.worldGet(kMainWorld);
    sweep->commit();
    params->commit();
    physics::Result* result = physicsInterface.castSphereSweepWorld(kQueryContextView, world, sweep, 1, params);
    physicsInterface.queriesRun(kQueryContextView);

    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);  // 0x1003CB20(0)
        const f32 length = std::sqrt((delta.y * delta.y + delta.x * delta.x) + delta.z * delta.z);
        if (hit && 1e-07f < std::fabs(length)) {
            // The view at the hit's distance along the cast
            const f32 inv = 1.0f / length;
            const Gear::Vec3 unit{delta.x * inv, delta.y * inv, delta.z * inv};
            const f32 distance = hit->distance;

            view.m[12] = unit.x * distance + start.x;
            view.m[13] = unit.y * distance + start.y;
            view.m[14] = unit.z * distance + start.z;

            // Mode 5, blocked within 0.3 of the way after 2 s on an action and with another to go
            // to: the custom camera's pick (0x101936C0), played when it's another (ACT_CurSet)
            if (camMode_ == kCamModeCustom && inv * distance < kBlockedFractionOfWay &&
                customTime_ > kBlockedActionTime && customActions_.size() > 1) {
                const i32 pick = customPick();
                if (pick != -1 && pick != customAction_) {
                    // ZD_LOOT_TRACE: the loot camera swings to another of its actions (the front view among them)
                    loot_trace::line("custom camera: blocked within 0.3 of the way for %.1f s, action %d -> %d of %d",
                                     f64(customTime_), customAction_, pick, int(customActions_.size()));
                    customAction_ = pick;
                    ai.ACT_CurSet(customKit_, customActions_[size_t(pick)], 0);
                    customTime_ = 0.0f;
                }
            }
        }
    }

    // 0x10062630
    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(params);
    physicsInterface.sphereSweepRelease(sweep);
}

// CAM_PlayableActorCamera's custom camera (mode 5): m_CustomCam_Object (GPE_Camera.obj, in
// _kit_PC_character), a skeleton whose camera bone (0x9CC8DB4C) and target bone (0x4D0FA0DC) its
// actions (GPE_Camera.aci) move, put on an object (the backpack's: the actor's) and played the
// action whose view the puppet sees best. docs/player.md, Camera, The third person's views.
#pragma clang fp contract(off)

void CAM_PlayableActorCamera::customInit() {
    // 0x10195860's part: the object (+0x144, the reflection's reference) applied a rank before the
    // camera, its action kit (MDF 0xF, +0x258) and skeleton (MDF 6, +0x25C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!custom_ && customObjectKey_) custom_ = g_ai_EngineInterface->kitObjectGet(customObjectKey_);
    if (!custom_) return;

    ai.OBJ_ApplyRankSet(custom_, ai.OBJ_ApplyRankGet(object) - 1);
    customKit_ = ai.OBJ_MDFGet(custom_, kMdfActionKit, 0);
    customSkeleton_ = ai.OBJ_MDFGet(custom_, kMdfSkeleton, 0);
}

void CAM_PlayableActorCamera::customSet(const CamModeParams& params) {
    // 0x10193060, mode 5: the object takes the block's object's transform (OBJ_RejoinAndOrient), then
    // the block's matrix in it, and follows it (OBJ_HieSetFather); the block's actions (+0x260),
    // the first played, or with more than one the pick's (0x101936C0)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (custom_) {
        ai.OBJ_RejoinAndOrient(custom_, params.object);
        Gear::Mat4 customMatrix;
        custom_->matrixGetM44(&customMatrix);
        customMatrix = mulRows(params.matrix, customMatrix);
        custom_->matrixSetM44(&customMatrix);  // OBJ_MatrixSetM44 (1108), the object's vt+0x40
        ai.OBJ_HieSetFather(custom_, params.object);
    }

    customActions_ = params.actions;
    customAction_ = 0;
    customTime_ = 0.0f;
    if (customActions_.size() > 1) {
        customAction_ = -1;
        customAction_ = customPick();
    }

    // (With no action the DLL reads the list's first slot all the same: no block here has none)
    if (customAction_ != -1 && size_t(customAction_) < customActions_.size())
        ai.ACT_CurSet(customKit_, customActions_[size_t(customAction_)], 0);
}

namespace {

// One ray of customPick (0x101936C0), per action of the block, with its query parameters and its result
struct Cast {
    physics::Ray* ray = nullptr;
    physics::QueryParams* params = nullptr;
    physics::Result* result = nullptr;
};

// customPick's choice, once the rays have run: a clear ray counts in `clear` and its fraction is -1 (the best is then
// reset: -1 before any blocked one), a blocked ray's fraction is how far along its ray the hit lies; `best` is the
// blocked one farthest along while none has been clear. With the current action unset or blocked: when none is clear
// the best, else a random clear one (the `skip`th, from the zd random stream); with the current one clear, none
i32 pickAction(const std::vector<Cast>& casts, std::vector<f32>& fractions, i32 currentAction) {
    const size_t actionCount = casts.size();
    i32 best = -1;
    i32 clear = 0;
    f32 bestFraction = 0.0f;

    for (size_t i = 0; i < actionCount; i++) {
        const Cast& cast = casts[i];
        if (!cast.result || cast.result->countGet() == 0) {
            clear++;
            best = -1;
            bestFraction = -1.0f;
            fractions[i] = -1.0f;
        } else {
            const physics::CastHit* hit = cast.result->hitGet(0);
            const f32 fraction = (hit ? hit->distance : 0.0f) / cast.ray->lengthGet();  // +0x34 / the ray's +0x1C
            fractions[i] = fraction;
            if (0.0f <= bestFraction && bestFraction < fraction) {
                best = i32(i);
                bestFraction = fraction;
            }
        }
    }

    i32 pick = -1;
    if (currentAction < 0 || 0.0f <= fractions[size_t(currentAction)]) {
        if (0.0f <= bestFraction) {
            pick = best;
        } else {
            i32 skip = i32(g_zd_Random.step()) % (clear < 0 ? -clear : clear);
            for (size_t j = 0; j < actionCount; j++) {
                if (fractions[j] < 0.0f) {
                    if (skip > 0) {
                        skip--;
                    } else {
                        pick = i32(j);
                        break;
                    }
                }
            }
        }
    }

    return pick;
}

// 0x1003EC90(3): the casts let go
void releaseCasts(physics::Interface& physicsInterface, std::vector<Cast>& casts) {
    for (Cast& cast : casts) {
        if (cast.result) physicsInterface.resultRelease(cast.result);
        physicsInterface.queryParamsRelease(cast.params);
        physicsInterface.rayRelease(cast.ray);
    }
}

}  // namespace

// FLAGGED: the function calls header inline functions (mulRows, projectOnLine, closestOnSegment); a cut of the
// segment or of the rays makes the compiler inline the unit's own (unfused) copy, so they stay here, the paragraphs
// marking them (the target's segment in the puppet's body; a ray per action). Only the choice and the release, which
// call none, are cut (pickAction, releaseCasts).
i32 CAM_PlayableActorCamera::customPick() {
    // 0x101936C0: for each action, its camera bone and target bone at its end (ACT_ActionDurationGet,
    // ACT_ActionItemBonePosGet, item 0) through the object's matrix; the target kept within the
    // puppet's body (the line of its DYN's shape 0 raised by its size, up a metre or, with an actor,
    // to its shape 2, nearest its eye); a ray from the target to the camera (any 0x1047, the puppet
    // left out) in query context 2. With the current action unset or blocked: when none is clear the
    // one blocked farthest along its ray, else a random clear one; with the current one clear, none.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!target_) return -1;

    HumanPuppet* puppet = target_->puppet();
    if (!puppet) return -1;

    MDF* dyn = puppet->dyn();  // +0x1F8
    if (!dyn || !custom_) return -1;

    Gear::Mat4 customMatrix;
    Gear::Mat4 puppetMatrix;
    custom_->matrixGetM44(&customMatrix);
    puppet->object->matrixGetM44(&puppetMatrix);
    const f32* pm = puppetMatrix.m;
    Gear::Vec3 bodyLocal;
    ai.DYN_ZDMLocalPosGet(dyn, kDynBodyShape, &bodyLocal);
    const Gear::Vec3 bodyOffset{(pm[4] * bodyLocal.y + pm[0] * bodyLocal.x) + pm[8] * bodyLocal.z,
                                (pm[5] * bodyLocal.y + pm[1] * bodyLocal.x) + pm[9] * bodyLocal.z,
                                (pm[6] * bodyLocal.y + pm[2] * bodyLocal.x) + pm[10] * bodyLocal.z};
    Gear::Vec3 segmentLower{pm[12] + bodyOffset.x, pm[13] + bodyOffset.y, pm[14] + bodyOffset.z};
    const f32 size = ai.DYN_ZDMSizeGet(dyn, kDynBodyShape);

    segmentLower = {pm[8] * size + segmentLower.x, pm[9] * size + segmentLower.y, pm[10] * size + segmentLower.z};
    Gear::Vec3 segmentUpper;
    if (Entity* actor = puppet->entity()) {  // +0xBC
        if (ai.DYN_ZDMTypeGet(dyn, kDynUpperShape) == -1) {
            segmentUpper = {pm[8] + segmentLower.x, pm[9] + segmentLower.y, pm[10] + segmentLower.z};
        } else {
            Gear::Vec3 upperLocal;
            ai.DYN_ZDMLocalPosGet(dyn, kDynUpperShape, &upperLocal);
            const Gear::Vec3 upperOffset{(pm[4] * upperLocal.y + pm[0] * upperLocal.x) + pm[8] * upperLocal.z,
                                         (pm[5] * upperLocal.y + pm[1] * upperLocal.x) + pm[9] * upperLocal.z,
                                         (pm[6] * upperLocal.y + pm[2] * upperLocal.x) + pm[10] * upperLocal.z};

            segmentUpper = {pm[12] + upperOffset.x, pm[13] + upperOffset.y, pm[14] + upperOffset.z};
        }

        segmentUpper = closestOnSegment(actor->eye(), segmentLower, segmentUpper);  // vt+0x5C
    } else {
        segmentUpper = {pm[8] + segmentLower.x, pm[9] + segmentLower.y, pm[10] + segmentLower.z};
    }

    physics::Interface& physicsInterface = *g_physics_Interface;
    const size_t actionCount = customActions_.size();

    // One ray per action
    std::vector<Cast> casts(actionCount);
    std::vector<f32> fractions(actionCount, 0.0f);
    for (size_t i = 0; i < actionCount; i++) {
        Cast& cast = casts[i];
        cast.params = physicsInterface.queryParamsNew();  // vt+0xF4
        cast.ray = physicsInterface.rayNew();  // vt+0xBC
        const i64 action = customActions_[i];
        const f32 endTime = ai.ACT_ActionDurationGet(customKit_, action, 0);
        Gear::Mat4 cameraFrame;
        Gear::Mat4 targetFrame;

        ai.ACT_ActionItemBonePosGet(customKit_, action, 0, endTime, kCameraBone, &cameraFrame);
        ai.ACT_ActionItemBonePosGet(customKit_, action, 0, endTime, kTargetBone, &targetFrame);
        cameraFrame = mulRows(cameraFrame, customMatrix);
        targetFrame = mulRows(targetFrame, customMatrix);
        const Gear::Vec3 cameraPosition{cameraFrame.m[12], cameraFrame.m[13], cameraFrame.m[14]};
        Gear::Vec3 target{targetFrame.m[12], targetFrame.m[13], targetFrame.m[14]};
        const Gear::Vec3 nearest = projectOnLine(target, segmentLower, segmentUpper);  // 0x10300F50
        const f32 dx = nearest.x - target.x;
        const f32 dy = nearest.y - target.y;
        const f32 dz = nearest.z - target.z;

        if (size < std::sqrt((dy * dy + dx * dx) + dz * dz)) {
            const f32 sx = target.x - nearest.x;
            const f32 sy = target.y - nearest.y;
            const f32 sz = target.z - nearest.z;
            const f32 inv = 1.0f / std::sqrt((sy * sy + sx * sx) + sz * sz);
            const f32 keep = size * kBodyKeepFraction;

            target = {sx * inv * keep + nearest.x, sy * inv * keep + nearest.y, sz * inv * keep + nearest.z};
        }

        const Gear::Vec3 direction{cameraPosition.x - target.x, cameraPosition.y - target.y,
                                   cameraPosition.z - target.z};
        cast.ray->set(&target, &direction);
        cast.params->queryMaskSet(kQueryMaskAny, 0);  // +0x10 / +0x14
        cast.params->ignoreObject(puppet->object);
        physics::World* world = physicsInterface.worldGet(kMainWorld);
        cast.ray->commit();
        cast.params->commit();
        cast.result = physicsInterface.castRayWorld(kQueryContextPick, world, cast.ray, 1, cast.params);
    }

    physicsInterface.queriesRun(kQueryContextPick);  // vt+0xFC(2)
    const i32 pick = pickAction(casts, fractions, customAction_);
    releaseCasts(physicsInterface, casts);

    return pick;
}

// CAM_PlayableActorCamera's modes: the requests, the switches the view makes from them, the view
// relative to the puppet and the death's flag. docs/player.md, Camera, The modes.

void CAM_PlayableActorCamera::globalFrameSet(const Gear::Mat4& frame, bool setPosition) {
    // 0x10194570 -> 0x102FF000.
    globalAngle_ = matrixAngles(frame);
    if (setPosition && target_ && target_->puppet())
        m_Global_Offset = Gear::Vec3{frame.m[12], frame.m[13], frame.m[14]} - target_->puppet()->object->posGet();
}

void CAM_PlayableActorCamera::firstPersonRequest(bool noBlend) {
    // 0x101935F0
    request_ = kRequestFirstPerson;
    requestNoBlend_ = noBlend;
}

void CAM_PlayableActorCamera::thirdPersonRequest(i32 camMode) {
    // 0x10193630
    request_ = kRequestThirdPersonMode;
    request3_.camMode = camMode;
    requestNoBlend_ = false;
}

void CAM_PlayableActorCamera::thirdPersonRequest(const CamModeParams& params) {
    // 0x10193610 (0x10192EA0: the parameters copied)
    request_ = kRequestThirdPersonParams;
    request3_ = params;
}

void CAM_PlayableActorCamera::view(Gear::Mat4& viewMatrix, f32 dt) {
    // vt+0x44 (0x10194DE0; the base's 0x10272340 does nothing). The view kept (+0x1F8)
    lastView_ = viewMatrix;
    HumanPuppet* puppet = target_->puppet();  // the target's vt+0xC
    if (!puppet) return;

    // The puppet's action's signals: 9000 a request 3 (0x100F46A0's parameters with the mode 0,
    // the times 0 and −1, no focal), else 9001 a request 1 that blends back unless
    // m_ThirdToFirstBlendTime is 0
    if (puppet->signalNow(kSignalThirdPerson)) {
        CamModeParams params;
        params.camMode = kCamModeAttachedToBone;
        params.firstToThirdTime = 0.0f;
        params.thirdToFirstTime = -1.0f;
        params.focal = -1.0f;
        params.flag2C = true;
        params.flag2D = false;
        params.collide = true;
        request_ = kRequestThirdPersonParams;
        request3_ = params;
    } else if (puppet->signalNow(kSignalFirstPerson)) {
        request_ = kRequestFirstPerson;
        requestNoBlend_ = 1e-07f <= m_ThirdToFirstBlendTime;
    }

    switch (request_) {
        case kRequestFirstPerson:
            firstPersonSet(requestNoBlend_);
            break;
        case kRequestThirdPersonMode:
            thirdPersonSet(request3_.camMode);
            break;
        case kRequestThirdPersonParams:
            thirdPersonSet(request3_);
            break;
        default:
            break;
    }

    request_ = kRequestNone;

    // The view in the puppet's frame (0x1005F560, 0x10012790): the first person's kept in +0x164;
    // a third-person puppet's (kind 2) first moved by m_CamMode (thirdView), kept in +0x1A4
    Gear::Mat4 puppetMatrix;
    puppet->object->matrixGetM44(&puppetMatrix);  // vt+0x3C
    const Gear::Mat4 inverse = inverseRows(puppetMatrix);
    if (puppet->kind() == kPuppetKindFirstPerson) {
        relFirst_ = mulRows(viewMatrix, inverse);
    } else if (puppet->kind() == kPuppetKindThirdPerson) {
        thirdView(viewMatrix, *puppet, puppetMatrix, dt);
        relThird_ = mulRows(viewMatrix, inverse);
    }

    // The mode's change: at once when there's no blend (back in the first person: the view from
    // +0x164 again, m_CamMode 0, +0x2C cleared); during a blend, +0x40 is the first person's view
    // through the puppet's matrix (toward mode 2) or +0x1A4's (back; the identity in the first
    // person, so the puppet's own matrix), and the change completes the frame after the blend has
    // run out. With no way-back time the two swap, so the blend's factor 0 lands on the view
    if (mode_ == prevMode_) return;

    if (blend_ == 0.0f) {
        if (mode_ == kModeFirstPerson) {
            viewMatrix = mulRows(relFirst_, puppetMatrix);
            lastView_ = viewMatrix;
            camMode_ = kCamModeAttachedToBone;
            CAM_BaseCamera::contextSet(kContextFirstPerson);  // 0x10190A00
            wayBackBlend_ = false;
        }

        prevMode_ = mode_;
        return;
    }

    if (mode_ == kModeOther) {
        blendFrom_ = mulRows(relFirst_, puppetMatrix);
        return;
    }

    if (mode_ == kModeFirstPerson) {
        blendFrom_ = mulRows(relThird_, puppetMatrix);
        viewMatrix = mulRows(relFirst_, puppetMatrix);
        if (blendTime_ < 1e-07f) {
            const Gear::Mat4 swapped = blendFrom_;
            blendFrom_ = viewMatrix;
            viewMatrix = swapped;
        }

        lastView_ = viewMatrix;
        if (wayBackBlend_) {
            CAM_BaseCamera::contextSet(kContextFirstPerson);  // 0x10190A00
            wayBackBlend_ = false;
        }
    }
}

void CAM_PlayableActorCamera::firstPersonSet(bool noBlend) {
    // 0x10192FE0: from the identity back to the focal kept at the switch (+0x23C) over
    // m_ThirdToFirstBlendTime, by m_ThirdToFirstBlendFactor
    if (mode_ == kModeFirstPerson) return;

    blendStart(Gear::Mat4{}, m_ThirdToFirstBlendTime, savedFocal_, m_ThirdToFirstBlendFactor);
    mode_ = kModeFirstPerson;
    prevMode_ = kModeOther;
    wayBackBlend_ = !noBlend;
    lagFollowsPad_ = false;
}

void CAM_PlayableActorCamera::thirdPersonSet(i32 camMode) {
    // 0x101934B0: the focal kept for the way back; the mode's focal (none for 4 and the others),
    // the lag cleared for 0, 3 and 4; the data's blend times; the blend toward the mode's focal over
    // m_FirstToThirdBlendTime, by m_FirstToThirdBlendFactor
    if (mode_ == kModeOther) return;

    savedFocal_ = focaleCurrent;
    f32 focal = -1.0f;
    bool clearLag = false;

    switch (camMode) {
        case kCamModeAttachedToBone:
            focal = m_Attached_To_Bone_Focale;
            clearLag = true;
            break;
        case kCamModeLookToAim:
            focal = m_Look_To_Aim_Focale;
            break;
        case kCamModeLocalOffset:
            focal = m_Local_Offset_Focale;
            break;
        case kCamModeGlobalOffset:
            focal = m_Global_Offset_Focale;
            clearLag = true;
            break;
        case kCamModeAttachedToObject:
            clearLag = true;
            break;
        default:
            break;
    }

    if (clearLag) lag_[0] = lag_[1] = 0.0f;  // DAT_1039A3BC, DAT_1039A3C0
    m_ThirdToFirstBlendTime = thirdToFirstTime0_;
    m_FirstToThirdBlendTime = firstToThirdTime0_;
    blendStart(Gear::Mat4{}, firstToThirdTime0_, focal, m_FirstToThirdBlendFactor);
    mode_ = kModeOther;
    prevMode_ = kModeFirstPerson;
    wayBackBlend_ = false;
    lagFollowsPad_ = false;
    collide_ = true;
    CAM_BaseCamera::contextSet(kContextThirdPerson);  // 0x10190A00
    camMode_ = camMode;
    thirdPersonEnd();
}

void CAM_PlayableActorCamera::thirdPersonSet(const CamModeParams& params) {
    // 0x10193060: the same with the parameters' times, focal, offsets and flags
    if (mode_ == kModeOther) return;

    savedFocal_ = focaleCurrent;
    f32 focal = params.focal;

    if (focal < 0.0f) {
        switch (params.camMode) {
            case kCamModeAttachedToBone:
                focal = m_Attached_To_Bone_Focale;
                break;
            case kCamModeLookToAim:
                focal = m_Look_To_Aim_Focale;
                break;
            case kCamModeLocalOffset:
                focal = m_Local_Offset_Focale;
                break;
            case kCamModeGlobalOffset:
                focal = m_Global_Offset_Focale;
                break;
            case kCamModeAttachedToObject:
                focal = m_Attached_To_Object_Focale;
                break;
            case kCamModeCustom:
                focal = m_CustomCam_Focale;
                break;
            default:
                break;
        }
    }

    m_FirstToThirdBlendTime = params.firstToThirdTime < 0.0f ? firstToThirdTime0_ : params.firstToThirdTime;
    m_ThirdToFirstBlendTime = params.thirdToFirstTime < 0.0f ? thirdToFirstTime0_ : params.thirdToFirstTime;
    camMode_ = params.camMode;
    bool clearLag = false;

    switch (params.camMode) {
        case kCamModeAttachedToBone:
            m_Attached_To_Bone_Offset = params.offset;
            clearLag = true;
            break;
        case kCamModeLookToAim:
            m_Look_To_Aim_Offset = params.offset;
            break;
        case kCamModeLocalOffset:
            m_Local_Offset = params.offset;
            localAngle_ = params.angle;
            break;
        case kCamModeGlobalOffset:
            m_Global_Offset = params.offset;
            globalAngle_ = params.angle;
            clearLag = true;
            break;
        case kCamModeAttachedToObject:
            followed_ = params.object;
            clearLag = true;
            break;  // 0x1000B810 on +0x138
        case kCamModeCustom:
            customSet(params);
            clearLag = true;
            break;
        default:
            break;
    }

    if (clearLag) lag_[0] = lag_[1] = 0.0f;
    blendStart(Gear::Mat4{}, m_FirstToThirdBlendTime, focal, m_FirstToThirdBlendFactor);
    mode_ = kModeOther;
    prevMode_ = kModeFirstPerson;
    wayBackBlend_ = !params.flag2C;
    lagFollowsPad_ = params.flag2D;
    collide_ = params.collide;
    CAM_BaseCamera::contextSet(kContextThirdPerson);  // 0x10190A00
    thirdPersonEnd();
}

void CAM_PlayableActorCamera::thirdPersonEnd() {
    // The target's puppet's actor's (vt+0xAC -> vt+0x12C) m_Rumble_Decorpo (+0xB28) to the pads'
    // rumble (0x10194510: the AI manager's +0x90, 0x102BE6B0).
    if (target_) target_->rumbleDecorpo();
}

void CAM_PlayableActorCamera::deadSet(bool dead) {
    // 0x10191E10. When it becomes set, unless the game flags' bit 6 ([DAT_10379E8C+0x10CC]+0x84,
    // multiplayer): the players list's sound helper (+0x11A4, on m_LoadingSoundBank) plays its item
    // 10 (0x1003A180(10, 0, 0, 0, 0, −1, 0)), and the music 0x29 (Mus_Endure_SafeHouse_Outro.set)
    // is asked for (0x102BBA80 on the AI manager's +0x88: priority 4000, 4000, at the zero vector
    // DAT_1039A3B0). In the Nightmare (the game flow's map +0xA8 at 0x68) only the music, 0x41
    // (Mus_Escape_Nightmare_Part2_Outro.set). [I] Without a game flow the flags are taken as clear
    if (dead_ == dead) return;

    dead_ = dead;
    if (!dead_) return;

    const GameFlow* gameFlow = GameFlow::instance();
    if (gameFlow && (gameFlow->flags() & GameFlow::kFlagMultiplayer)) return;

    i32 music = kMusicDeath;
    if (gameFlow && gameFlow->mapId() == kMapNightmare) {
        music = kMusicDeathNightmare;
    } else if (PlayerManager* playerManager = PlayerManager::instance()) {
        playerManager->loadingSounds().playItem(kDeathSoundItem, false, nullptr, 0, false, i64(kSoundItemNoSlot));
    }

    if (MusicManager* musicManager = MusicManager::instance()) {
        musicManager->play(music, kMusicDeathPriority, kMusicDeathPriority, Gear::Vec3{});
    }
}

// CAM_PlayableActorCamera's third-person views: 0x10194DE0's part for a puppet of kind 2, the view
// m_CamMode makes from the puppet's head frame (CamBox) and object, and the lag the pad's look
// gives it. docs/player.md, Camera, The third person's views.
#pragma clang fp contract(off)
namespace {

// 0x10300440: the rows X, Y, Z set (their w 0), the translation kept, m[15] 1
void rotationSet(Gear::Mat4& matrix, const Gear::Vec3 rows[3]) {
    for (int k = 0; k < 3; k++) {
        matrix.m[4 * k] = rows[k].x;
        matrix.m[4 * k + 1] = rows[k].y;
        matrix.m[4 * k + 2] = rows[k].z;
        matrix.m[4 * k + 3] = 0.0f;
    }

    matrix.m[15] = 1.0f;
}

}  // namespace

void CAM_PlayableActorCamera::thirdView(Gear::Mat4& viewMatrix, HumanPuppet& puppet, const Gear::Mat4& puppetMatrix,
                                        f32 dt) {
    // 0x10194DE0 (kind 2), by m_CamMode (+0xD4). `viewMatrix` is the head frame (vt+0x15C, CamBox),
    // `puppetMatrix` the puppet object's matrix
    switch (camMode_) {
        case kCamModeAttachedToBone: {
            // Attached to the bone: the head frame, the way back's start (+0x1A4 through the puppet)
            // on the frame the first person comes back with +0x1EC; the lag
            if (mode_ != prevMode_ && mode_ == kModeFirstPerson && wayBackBlend_)
                viewMatrix = mulRows(relThird_, puppetMatrix);

            lastView_ = viewMatrix;  // 0x10044650
            lagApply(viewMatrix, puppet, dt);

            break;
        }
        case kCamModeLookToAim: {
            // Look to aim: the frame of the look and its up (vt+0xFC, vt+0x100; 0x102FF6F0), placed
            // at the object's position moved by m_Look_To_Aim_Offset along the frame's X, the
            // object's sight turned 0.9 of the way to the look, and the object's Z (no lag)
            const Gear::Vec3 look = puppet.look();
            const Gear::Vec3 up = puppet.lookUp();
            Gear::Vec3 rows[3];

            frameRows(look, up, rows);
            rotationSet(viewMatrix, rows);
            const Gear::Vec3 sight = vecSlerp(puppet.object->sightGet(), look, kLookToAimTurn, true);  // 0x103006B0
            (void)vecSlerp(puppet.object->bankingGet(), up, kLookToAimTurn, true);  // (its result isn't read)
            const Gear::Vec3 z = puppet.object->bankingGet();  // vt+0x34
            const Gear::Vec3 position = puppet.object->posGet();  // vt+0x18
            const Gear::Vec3 offset = m_Look_To_Aim_Offset;
            const Gear::Vec3 x = rows[0];

            viewMatrix.m[12] = z.x * offset.z + ((x.x * offset.x + position.x) + sight.x * offset.y);
            viewMatrix.m[13] = z.y * offset.z + ((position.y + x.y * offset.x) + sight.y * offset.y);
            viewMatrix.m[14] = z.z * offset.z + ((position.z + x.z * offset.x) + sight.z * offset.y);
            break;
        }
        case kCamModeLocalOffset: {
            // A local offset: m_Local_Angle's rotation (0x102FF2B0) through the object's matrix, the
            // position moved by m_Local_Offset along the result's axes (no lag)
            viewMatrix = mulRows(eulerRotation(localAngle_), puppetMatrix);
            const Gear::Vec3 offset = m_Local_Offset;
            const f32* rows = viewMatrix.m;
            const f32 tx = rows[8] * offset.z + (offset.x * rows[0] + rows[4] * offset.y);
            const f32 ty = rows[9] * offset.z + (rows[1] * offset.x + rows[5] * offset.y);
            const f32 tz = rows[10] * offset.z + (rows[2] * offset.x + rows[6] * offset.y);

            viewMatrix.m[12] = tx + viewMatrix.m[12];
            viewMatrix.m[13] = viewMatrix.m[13] + ty;
            viewMatrix.m[14] = viewMatrix.m[14] + tz;
            break;
        }
        case kCamModeGlobalOffset: {
            // A global offset: the object's position moved by m_Global_Offset, m_Global_Angle's
            // rotation; the lag
            const Gear::Vec3 translation{m_Global_Offset.x + puppetMatrix.m[12], m_Global_Offset.y + puppetMatrix.m[13],
                                         m_Global_Offset.z + puppetMatrix.m[14]};
            viewMatrix = eulerRotation(globalAngle_);
            viewMatrix.m[12] = translation.x;
            viewMatrix.m[13] = translation.y;
            viewMatrix.m[14] = translation.z;
            lastView_ = viewMatrix;
            lagApply(viewMatrix, puppet, dt);

            break;
        }
        case kCamModeAttachedToObject: {
            // Attached to an object (+0x138, while it's there: 0x100247C0): its matrix; the lag
            if (followed_) followed_->matrixGetM44(&viewMatrix);
            lastView_ = viewMatrix;
            lagApply(viewMatrix, puppet, dt);

            break;
        }
        case kCamModeCustom: {
            // The custom camera: its skeleton's camera bone (0x9CC8DB4C) through its object's
            // matrix; the lag; its time
            if (customSkeleton_ && custom_) {
                Gear::Mat4 customMatrix;
                custom_->matrixGetM44(&customMatrix);
                g_AIFunctionTable->SKL_OwnerGet(customSkeleton_, kCameraBone, &viewMatrix);
                viewMatrix = mulRows(viewMatrix, customMatrix);
            }

            lastView_ = viewMatrix;
            lagApply(viewMatrix, puppet, dt);
            customTime_ = customTime_ + dt;
            break;
        }
        default:
            break;
    }
}

void CAM_PlayableActorCamera::lagApply(Gear::Mat4& viewMatrix, HumanPuppet& puppet, f32 dt) {
    // 0x10194DE0's lag: with +0x1ED the puppet's actor's (+0xBC -> vt+0xAC -> vt+0x12C) pad look
    // (+0xC24, +0xC28), else none (DAT_1039A3B0); each side scaled by its limit (+0x154 left,
    // +0x158 right, +0x15C down, +0x160 up: a negative input by its absolute value)
    f32 x = 0.0f;
    f32 y = 0.0f;
    if (lagFollowsPad_) {
        if (const auto* actor = dynamic_cast<const PlayableActor*>(puppet.entity())) {
            const Gear::Vec3 padLook = actor->rawLook();
            x = padLook.x;
            y = padLook.y;
        }
    }

    x = x < 0.0f ? std::fabs(x) * limits_[0] : limits_[1] * x;
    y = y < 0.0f ? std::fabs(y) * limits_[2] : limits_[3] * y;
    const f32 rate = dt * kLagRate;
    lag_[0] = (x * -1.0f - lag_[0]) * rate + lag_[0];  // +0x1F0
    lag_[1] = (y - lag_[1]) * rate + lag_[1];  // +0x1F4
    rotateWorldZ(viewMatrix, lag_[0]);  // 0x10195BE0
    rotateLocalX(viewMatrix, lag_[1]);  // 0x10024A40
}

}  // namespace Rabbids
