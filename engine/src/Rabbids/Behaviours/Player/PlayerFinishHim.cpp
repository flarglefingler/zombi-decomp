#include "Rabbids/Behaviours/Player/PlayerFinishHim.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"

#pragma clang fp contract(off)

namespace Rabbids {

namespace {

// The finishing blow's actions and bones
constexpr u32 kSnapBox1 = 0x9BD6CFAB;     // the bone of the action that meets the zombie's head
constexpr i32 kFinishHim = 0x1000003;     // the generic action of the finishing blow (the melee kit's 32 FinishHim)
const Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// The pull of the body onto the zombie's head (0x100FF360)
constexpr f32 kPullPerRatio = 3.3333333f;     // the pull reaches 1 at a third of the action
constexpr f32 kPositionLerpRate = 6.0f;       // the position lerps by at least 6 dt
constexpr f32 kRotationSlerpRate = 8.0f;      // the rotation slerps by at least 8 dt

// The move held back by the DYN's shapes (DYN_ZDM*) cast as rays
constexpr i32 kShapeCount = 3;           // the first three of the DYN's shapes
constexpr i64 kShapeOffFlag = 2;         // DYN_ZDMFlagsGet bit 2: the shape is off
constexpr u32 kRayQueryMask = 0x1002;    // the rays' query mask (the low word; the high word is 0)
constexpr i32 kRayQueryContext = 2;      // the physics query context the rays are cast in
constexpr i32 kWorldIndex = 0;           // world 0 (the level's)
constexpr u32 kFinishSoftColBits = 6;    // the soft collision's excluded bits during the blow (0x100130C0)

// The view mode of the blow and the time it takes (vt+0x1C8)
constexpr i32 kViewModeFinishHim = 2;
constexpr i32 kViewModeNormal = 0;
constexpr f32 kViewModeBlendTime = 0.2f;

Gear::Vec3 translation(const Gear::Mat4& matrix) { return {matrix.m[12], matrix.m[13], matrix.m[14]}; }

// Where the finishing action is: the action, its time and its ratio
struct FinishAction {
    i32 action;
    f32 time;
    f32 ratio;
};

// What the pull of the body gives: the frame (its translation already the pulled position), the position
// and the pull's strength
struct Pull {
    Gear::Mat4 frame;
    Gear::Vec3 pos;
    f32 strength;
};

// The early-out of the update (0x100FF360): the template, its object and the manager's list (0x102B5260 on the
// manager's +0x104 list) must all still be there
bool templateStillRegistered(const InteractiveTemplate* interactiveTemplate, OBJRef* objectRef) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const AIManager* aiManager = AIManager::instance();
    const InteractiveObjectsManager* objectsManager = aiManager ? aiManager->interactiveObjects() : nullptr;

    return !(!interactiveTemplate || !objectRef || !ai.SCR_ObjRefResolve(objectRef) || !objectsManager ||
             !objectsManager->registered(interactiveTemplate));
}

// The anchor: the zombie's head (its puppet's vt+0xF4, 0x1008D5A0: the Head bone's matrix after
// the physics) brought onto the zombie object's ground: its offset from the object taken into
// the object's frame (0x100246B0), its z dropped, and back
Gear::Vec3 zombieHeadAnchor(BaseEnemy_Puppet& zombiePuppet) {
    Gear::Vec3 anchor = translation(zombiePuppet.headMatrix());
    const Gear::Mat4 zombieMatrix = zombiePuppet.matrix();  // vt+0x3C
    const f32 headOffsetX = anchor.x - zombieMatrix.m[12];
    const f32 headOffsetY = anchor.y - zombieMatrix.m[13];
    const f32 headOffsetZ = anchor.z - zombieMatrix.m[14];
    const Gear::Mat4 zombieInverse = rigidInverseRows(zombieMatrix);
    const f32 localX =
        (zombieInverse.m[4] * headOffsetY + zombieInverse.m[0] * headOffsetX) + zombieInverse.m[8] * headOffsetZ;
    const f32 localY =
        (zombieInverse.m[5] * headOffsetY + zombieInverse.m[1] * headOffsetX) + zombieInverse.m[9] * headOffsetZ;
    const f32 localZ = 0.0f;
    const f32 groundedX = (zombieMatrix.m[0] * localX + zombieMatrix.m[4] * localY) + zombieMatrix.m[8] * localZ;
    const f32 groundedY = (zombieMatrix.m[1] * localX + zombieMatrix.m[5] * localY) + zombieMatrix.m[9] * localZ;
    const f32 groundedZ = (zombieMatrix.m[2] * localX + zombieMatrix.m[6] * localY) + zombieMatrix.m[10] * localZ;

    anchor = {zombieMatrix.m[12] + groundedX, zombieMatrix.m[13] + groundedY, zombieMatrix.m[14] + groundedZ};
    return anchor;
}

// The finishing action (the generic 0x1000003 for the player's category, 0x100D14C0) and where
// it is: its length times the node's ratio while it's the action wanted and not still waiting
// for its request (0x10273500, 0x102731E0, 0x10273260(−1)), else 0
FinishAction finishActionNow(HumanPuppet& player) {
    const i32 action = player.genericLookup(kFinishHim);
    f32 time = 0.0f, ratio = 0.0f;
    if (player.actions().action() == action && !player.actions().pending(action)) {
        const f32 length = player.actionDuration(action);
        ratio = player.actions().nodeRatio(-1);
        time = ratio * length;
    }

    return {action, time, ratio};
}

// Where the body should be: its SnapBox1 bone at that time (0x10273050:
// ACT_ActionItemBonePosGet, item 0) through the body's matrix (0x10012790), the body's frame
// relative to it (0x1005F560, 0x10012790); the bone turned about the body's position until its
// horizontal offset points at the anchor (0x10300540, 0x102FF610), then put on the anchor; the
// body's frame through it. [I] Without the bone the matrix is the identity (the DLL's stays
// uninitialised).
Gear::Mat4 bodyFrameOnAnchor(HumanPuppet& player, const Gear::Mat4& bodyMatrix, const FinishAction& finish,
                             const Gear::Vec3& anchor) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    Gear::Mat4 boneMatrix;
    ai.ACT_ActionItemBonePosGet(player.actions().kit(), finish.action, 0, finish.time, i64(kSnapBox1), &boneMatrix);
    boneMatrix = mulRows(boneMatrix, bodyMatrix);

    const Gear::Mat4 bodyInBone = mulRows(bodyMatrix, inverseRows(boneMatrix));
    const Gear::Vec3 toBone{boneMatrix.m[12] - bodyMatrix.m[12], boneMatrix.m[13] - bodyMatrix.m[13], 0.0f};
    const Gear::Vec3 toAnchor{anchor.x - bodyMatrix.m[12], anchor.y - bodyMatrix.m[13], 0.0f};
    const f32 angle = signedAngle(toBone, toAnchor, kUp);

    boneMatrix = mulRows(boneMatrix, rotationAbout(translation(bodyMatrix), kUp, angle));
    boneMatrix.m[12] = anchor.x;
    boneMatrix.m[13] = anchor.y;
    boneMatrix.m[14] = anchor.z;

    return mulRows(bodyInBone, boneMatrix);
}

// The pull: k = (3.33 × ratio)², at most 1 (a third of the action brings it to 1); the
// position lerped by max(6 dt, k) within 0..1, the rotation slerped by max(8 dt, k)
// (0x102FEFB0)
Pull pullBodyTowardFrame(const Gear::Mat4& bodyMatrix, const Gear::Mat4& wantedFrame, f32 ratio, f32 dt) {
    Gear::Mat4 frame = wantedFrame;
    f32 k = ratio * kPullPerRatio;
    if (1.0f - k < 0.0f) k = 1.0f;
    k = k * k;

    f32 move = dt * kPositionLerpRate;
    if (move - k < 0.0f) move = k;
    f32 positionFactor = move < 0.0f ? 0.0f : move;
    if (1.0f - move < 0.0f) positionFactor = 1.0f;
    Gear::Vec3 pos{(frame.m[12] - bodyMatrix.m[12]) * positionFactor + bodyMatrix.m[12],
                   (frame.m[13] - bodyMatrix.m[13]) * positionFactor + bodyMatrix.m[13],
                   (frame.m[14] - bodyMatrix.m[14]) * positionFactor + bodyMatrix.m[14]};
    f32 turn = dt * kRotationSlerpRate;

    if (turn - k < 0.0f) turn = k;
    frame = matrixSlerp(bodyMatrix, frame, turn);
    frame.m[12] = pos.x;
    frame.m[13] = pos.y;
    frame.m[14] = pos.z;

    return {frame, pos, k};
}

// The move held back by the DYN's spheres: for each of the first three that is there and on
// (DYN_ZDMTypeGet, DYN_ZDMFlagsGet bit 2), a ray from its centre now to its centre at the new
// frame, lengthened by its size (DYN_ZDMSizeGet), mask 0x1002, the puppet's un-collided objects
// (+0x250) ignored, world 0, context 2; the move cut to the nearest hit's share of a ray (0
// when the hit is within the sphere's size)
Gear::Vec3 holdBackByShapes(HumanPuppet& player, const Gear::Mat4& bodyMatrix, const Gear::Mat4& frame,
                            Gear::Vec3 pos) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    if (1e-07f < std::fabs(pos.x - bodyMatrix.m[12]) || 1e-07f < std::fabs(pos.y - bodyMatrix.m[13]) ||
        1e-07f < std::fabs(pos.z - bodyMatrix.m[14])) {
        physics::Interface& physicsInterface = *g_physics_Interface;

        struct Query {
            physics::Ray* ray = nullptr;
            physics::QueryParams* params = nullptr;
            physics::Result* result = nullptr;
        } queries[kShapeCount];

        for (Query& query : queries) {
            query.params = physicsInterface.queryParamsNew();
            query.ray = physicsInterface.rayNew();
        }

        MDF* dyn = player.dyn();  // +0x1F8
        const std::vector<OBJ*> ignored = player.unColList();  // (0x10043FF0: a copy)
        f32 sizes[kShapeCount];

        for (i64 i = 0; i < kShapeCount; i++) {
            sizes[i] = -1.0f;
            if (ai.DYN_ZDMTypeGet(dyn, i) == -1 || (ai.DYN_ZDMFlagsGet(dyn, i) & kShapeOffFlag) != 0) continue;

            Gear::Vec3 localPos;
            ai.DYN_ZDMLocalPosGet(dyn, i, &localPos);

            const Gear::Vec3 centreNow{
                bodyMatrix.m[12] +
                    ((bodyMatrix.m[4] * localPos.y + bodyMatrix.m[0] * localPos.x) + bodyMatrix.m[8] * localPos.z),
                bodyMatrix.m[13] +
                    ((bodyMatrix.m[5] * localPos.y + bodyMatrix.m[1] * localPos.x) + bodyMatrix.m[9] * localPos.z),
                bodyMatrix.m[14] +
                    ((bodyMatrix.m[6] * localPos.y + bodyMatrix.m[2] * localPos.x) + bodyMatrix.m[10] * localPos.z)};
            const f32 offsetX = (frame.m[4] * localPos.y + frame.m[0] * localPos.x) + frame.m[8] * localPos.z;
            const f32 offsetY = (frame.m[5] * localPos.y + frame.m[1] * localPos.x) + frame.m[9] * localPos.z;
            const f32 offsetZ = (frame.m[6] * localPos.y + frame.m[2] * localPos.x) + frame.m[10] * localPos.z;
            Gear::Vec3 rayDir{(frame.m[12] + offsetX) - centreNow.x, (frame.m[13] + offsetY) - centreNow.y,
                              (frame.m[14] + offsetZ) - centreNow.z};

            if (!(1e-07f < std::fabs(rayDir.x) || 1e-07f < std::fabs(rayDir.y) || 1e-07f < std::fabs(rayDir.z))) {
                continue;
            }

            // 0x10011710: the length, the direction made unit
            const f32 length = std::sqrt(rayDir.x * rayDir.x + rayDir.y * rayDir.y + rayDir.z * rayDir.z);
            if (0.0f < length) {
                const f32 inverseLength = 1.0f / length;
                rayDir = {inverseLength * rayDir.x, inverseLength * rayDir.y, inverseLength * rayDir.z};
            }

            const f32 size = ai.DYN_ZDMSizeGet(dyn, i);
            sizes[i] = size;
            const f32 rayLength = size + length;
            rayDir = {rayDir.x * rayLength, rayDir.y * rayLength, rayDir.z * rayLength};

            Query& query = queries[i];
            query.ray->set(&centreNow, &rayDir);
            query.params->queryMaskSet(kRayQueryMask, 0);
            for (OBJ* ignoredObject : ignored) query.params->ignoreObject(ignoredObject);
            physics::World* world = physicsInterface.worldGet(kWorldIndex);
            query.ray->commit();
            query.params->commit();
            if (query.result) physicsInterface.resultRelease(query.result);
            query.result = physicsInterface.castRayWorld(kRayQueryContext, world, query.ray, 1, query.params);
        }

        physicsInterface.queriesRun(kRayQueryContext);

        f32 share = 1.0f;
        for (int i = 0; i < kShapeCount; i++) {
            const Query& query = queries[i];
            if (!(0.0f < sizes[i]) || !query.result || query.result->countGet() == 0) continue;

            f32 hitShare = 0.0f;
            const physics::CastHit* hit = query.result->hitGet(0);
            if (sizes[i] <= hit->distance && hit->distance != sizes[i]) {
                hitShare = hit->distance / query.ray->lengthGet();
            }

            if (hitShare < share) share = hitShare;
        }

        f32 moveShare = share < 0.0f ? 0.0f : share;
        if (1.0f - share < 0.0f) moveShare = 1.0f;
        pos = {(pos.x - bodyMatrix.m[12]) * moveShare + bodyMatrix.m[12],
               (pos.y - bodyMatrix.m[13]) * moveShare + bodyMatrix.m[13],
               (pos.z - bodyMatrix.m[14]) * moveShare + bodyMatrix.m[14]};

        for (int i = kShapeCount - 1; i >= 0; i--) {
            if (queries[i].result) physicsInterface.resultRelease(queries[i].result);
            if (queries[i].params) physicsInterface.queryParamsRelease(queries[i].params);
            if (queries[i].ray) physicsInterface.rayRelease(queries[i].ray);
        }
    }

    return pos;
}

// The body placed (vt+0xD8): the position, the frame's Y as the sight and the look, its Z as
// the up, nothing else
void placeBody(HumanPuppet& player, const Gear::Mat4& frame, const Gear::Vec3& pos) {
    SteeringTarget target;
    target.pos = pos;
    target.dir = {frame.m[4], frame.m[5], frame.m[6]};
    target.up = {frame.m[8], frame.m[9], frame.m[10]};
    target.look = target.dir;
    player.place(target);
}

}  // namespace

void BehaviourFinishHim::templateSet(InteractiveTemplate* interactiveTemplate) {
    // 0x100E2770
    template_ = interactiveTemplate;
    objectRef_ = interactiveTemplate ? g_AIFunctionTable->OBJ_ObjRefGet(interactiveTemplate->object) : nullptr;
    viewMode_ = false;
}

void BehaviourFinishHim::enter(bool) {
    // 0x100F7A40
    if (!template_ || !objectRef_ || !g_AIFunctionTable->SCR_ObjRefResolve(objectRef_)) return;

    PlayableActor& player = *actor_;
    HumanPuppet* puppet = player.puppet();
    player.interactionsAllow(template_->canUseInteractiveTemp());  // +0xF60 = the template's +0x36
    if (!viewMode_) {
        viewMode_ = true;
        if (puppet) puppet->viewModeSet(kViewModeFinishHim, kViewModeBlendTime);  // vt+0x1C8
    }

    template_->use(player.player());  // vt+0xC8 (+0x328)
    const i32 generic = template_->genericAction();  // vt+0xB0
    if (puppet) {
        puppet->playGenericAction(generic, false, false, 0);  // the actor's 0x1025BF90
        puppet->softColGet()->excludedSet(kFinishSoftColBits, 0);  // vt+0xE0 -> 0x100130C0
        // ours (co-op, coop.md 12.67): the blow played on this player's body on the other machines
        if (!player.remoteBody())
            CoopLink::bodyEventSend(u8(PlayableActor::RemoteBodyEvent::Finish), player.weaponTypeShown(),
                                    puppet->genericLookup(generic));
    }

    player.followModeSet(2);  // +0x1A4
}

i32 BehaviourFinishHim::update(f32 dt, bool abort) {
    // 0x100FF360
    if (!templateStillRegistered(template_, objectRef_)) return kAborted;

    PlayableActor& player = *actor_;
    HumanPuppet* playerPuppet = player.puppet();
    if (playerPuppet) playerPuppet->accelScaleSet(1.0f);  // the actor's vt+0x78(1)
    template_->refresh(player.player());                  // vt+0xBC
    const i32 generic = template_->genericAction();       // vt+0xB0
    Actor* zombie = instanceOf<Actor>(template_->object);  // 0x10090330
    BaseEnemy_Puppet* zombiePuppet = zombie ? dynamic_cast<BaseEnemy_Puppet*>(zombie->puppet()) : nullptr;

    if (!playerPuppet || !zombiePuppet) return abort ? kAborted : kRunning;  // [I] the DLL reads through them

    const Gear::Vec3 anchor = zombieHeadAnchor(*zombiePuppet);
    const FinishAction finish = finishActionNow(*playerPuppet);

    const Gear::Mat4 bodyMatrix = playerPuppet->matrix();  // vt+0x3C
    const Gear::Mat4 wantedFrame = bodyFrameOnAnchor(*playerPuppet, bodyMatrix, finish, anchor);
    const Pull pull = pullBodyTowardFrame(bodyMatrix, wantedFrame, finish.ratio, dt);
    const Gear::Vec3 pos = holdBackByShapes(*playerPuppet, bodyMatrix, pull.frame, pull.pos);

    placeBody(*playerPuppet, pull.frame, pos);

    // The zombie not playing its own reaction (+0x21C) and alive: its head smashed (vt+0x5C(1),
    // 0x100861D0) once k is 1, every frame from then on
    if (zombiePuppet->actions().generic() != kFinishHim && 0.0f < zombie->health() && 1.0f <= pull.strength) {
        zombiePuppet->effectSignal(1);
    }

    if (generic_ != generic) playerPuppet->playGenericAction(generic, false, false, 0);  // 0x1025BF90
    generic_ = generic;

    // Done once the generic action isn't waiting for its request (0x1025BEE0 -> 0x10273530) and
    // has played (0x1025BEA0)
    const PuppetActions& playerActions = playerPuppet->actions();
    const bool waiting = playerActions.generic() == generic_ && playerActions.pending(playerActions.action());
    if (!waiting && playerActions.genericDone(generic_)) return kDone;

    return abort ? kAborted : kRunning;
}

void BehaviourFinishHim::exit(bool aborted) {
    // 0x100F96D0
    PlayableActor& player = *actor_;
    HumanPuppet* puppet = player.puppet();
    player.followModeSet(0);
    if (template_ && objectRef_ && g_AIFunctionTable->SCR_ObjRefResolve(objectRef_)) template_->endUse(aborted);
    player.interactionsAllow(true);
    if (viewMode_) {
        viewMode_ = false;
        if (puppet) puppet->viewModeSet(kViewModeNormal, kViewModeBlendTime);
    }

    if (puppet) puppet->softColGet()->excludedSet(0, kFinishSoftColBits);
}

}  // namespace Rabbids
