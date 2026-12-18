// rabbids::HumanPuppetThird's end of the object pass (its listener's event 0x2000, 0x1007FBA0):
// the steering into the DYN, the aiming IK and its blend, and the head's and camera box's caches.
// objectPassEnd is the pass itself; aimingIk (its flag-0x20 branch) turns the spine and shoulders
// toward the aim, solves the arms' chains to the hands' targets and turns the head; aimingPoseBlend
// sets each bone from the animation's local toward the kept IK pose. Built with -ffp-contract=off
// (the order of every float operation is the DLL's: no expression is split).
// docs/player.md, The survivor's puppets.
#include <algorithm>
#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Math/InverseKinematics.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"

namespace Rabbids {

namespace {

// The aiming IK's table (0x1007F890): the spine (+0x70C: Spine, Spine1, Spine2), the shoulders
// (+0x76C: the right arm's parent, +0x770: the left's), the arms' chains (+0x77C: LeftArm,
// LeftForeArm, the left hand; +0x788: RightArm, RightForeArm, the right hand)
constexpr int kSpineCount = 3;
constexpr int kShoulderCount = 2;
constexpr int kArmChainCount = 3;
constexpr u32 kSpine[kSpineCount] = {0x530EC1CB, 0x8F39FA4E, 0x1630ABF4};
constexpr u32 kShoulder[kShoulderCount] = {0xF60647E5, 0x2D4660A8};
constexpr u32 kLeftArm[kArmChainCount] = {0xEB830ADA, 0x89B93A80, 0xB675F36C};
constexpr u32 kRightArm[kArmChainCount] = {0x6BB3F727, 0x7257A1AA, 0x75F94D30};
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kCamBox = 0x9AB57F8A;

// The aim's pivot (its frame turned toward the aim) and the hands' props (RightProp1, the hammer's
// and the scanner pad's bone, and the left one)
constexpr u32 kAimPivot = 0xA2F1B7B2;
constexpr u32 kRightProp = 0x9820BF06;
constexpr u32 kLeftProp = 0xFA3E2E67;

// The action's custom flags (vt+0x118): bit 5 (0x20) turns the aiming IK on
constexpr u32 kCustomFlagAimingShift = 5;

// The blend and the aim's numbers (0x1007FBA0, 0x1007F890)
constexpr f32 kAimBlendRate = 20.0f;          // the blend's rate per second, up and down
constexpr f32 kAimRoomClear = 3.402822e+38f;  // 0x7F7FFFF8: the room ahead with the IK off (FLT_MAX)
constexpr f32 kAimConeLimit = 1.2f;           // rad: the body frame's look kept within it of the object's sight
constexpr f32 kAimRoomRadius = 0.1f;          // m: the sphere swept ahead of the pivot
constexpr u32 kAimRoomQueryMask = 0x1002;     // the sweep's query mask
constexpr f32 kAimRoomMax = 2.0f;             // m: the room grows by dt while below it
constexpr f32 kPropLeastShare = 0.3f;         // a prop is never pulled nearer than this share of its own distance
constexpr int kArmSolverPasses = 20;          // 0x10011F70: the chain's passes ...
constexpr f32 kArmSolverTolerance = 0.01f;    // ... and its tolerance, m
constexpr f32 kNeckTurnShare = 0.2f;          // Neck's share of the head's turn (0x102FEFB0)
constexpr f32 kHeadTurnShare = 0.6f;          // Head's share of the turn

// A point through a matrix (rows): ((x X + y Y) + z Z) + T
Gear::Vec3 pointThrough(Gear::Vec3 point, const Gear::Mat4& matrix) {
    const f32* rows = matrix.m;
    return {((point.x * rows[0] + rows[4] * point.y) + rows[8] * point.z) + rows[12],
            ((point.x * rows[1] + rows[5] * point.y) + rows[9] * point.z) + rows[13],
            ((point.x * rows[2] + rows[6] * point.y) + rows[10] * point.z) + rows[14]};
}

// A rate × dt kept to 1
f32 blendStep(f32 speed, f32 dt) {
    const f32 scaled = speed * dt;
    return 1.0f - scaled < 0.0f ? 1.0f : scaled;
}

}  // namespace

void HumanPuppetThird::objectPassEnd() {
    // 0x1007FBA0: nothing while its object doesn't apply (its vt+0x68)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsApply(object) == 0) return;
    const f32 dt = ai.TIME_GetDT();
    m_Steering.afterAnim(dt);             // 0x1027FAF0: the root motion, the push into the DYN
    m_Steering.frameEnd();                // 0x10280C20
    speed_ = m_Steering.measuredSpeed();  // +0x264 = +0x500

    // [I] The original has no test: the third-person puppet always has its skeleton
    if (!skeleton_) return;

    // The turn clip applies root yaw after network placement. Restore the
    // sampled facing before solving the arms in the rendered body's space.
    if (remoteView_) {
        frameLook_ = target_.look;
        const Gear::Vec3 up{0, 0, 1};
        object->sightBankingSet(&target_.dir, &up);
    }

    // Ours (co-op): a body holding a weapon or the pad takes the idle's pose but its clip's arms, before the animation's locals are read
    if (remoteAim_ && !remoteWholeClip_) remoteArmsBegin();

    // The animation's locals of the IK's bones
    AimingLocals anim;
    for (int i = 0; i < kSpineCount; i++) ai.SKL_LocalGet(skeleton_, kSpine[i], &anim.spine[i]);
    for (int i = 0; i < kShoulderCount; i++) ai.SKL_LocalGet(skeleton_, kShoulder[i], &anim.shoulder[i]);
    for (int i = 0; i < kArmChainCount; i++) {
        ai.SKL_LocalGet(skeleton_, kRightArm[i], &anim.rightArm[i]);
        ai.SKL_LocalGet(skeleton_, kLeftArm[i], &anim.leftArm[i]);
    }

    ai.SKL_LocalGet(skeleton_, kNeck, &anim.neck);
    ai.SKL_LocalGet(skeleton_, kHead, &anim.head);

    // The aiming IK while the action's custom flags (vt+0x118) have 0x20, its blend (+0x5DC) up
    // at 20 / s; else the blend down at 20 / s and the room ahead FLT_MAX
    // Ours (co-op, HumanPuppetThirdRemote.cpp): a remote body's walk, and its head and spine follow its owner's look; while it plays one of
    // the game's own third-person clips (the scanner's, a loot...: remoteOwnClipSet) the game's own IK does as above (coop.md 12.35)
    // (a whole-body clip, remoteWholeClipSet: none of ours, as the game's own clip)
    const bool remoteOwn = remoteAim_ && (remoteOwnClip_ || remoteWholeClip_);
    if (remoteAim_ && !remoteWholeClip_) {
        remoteStride(dt);
        if (vaultLanding_ > 0.0f) remoteVaultLand(dt);
        remoteLook(dt);
        remoteArmsEnd();
        remoteShouldersRaise(dt);
        remoteRecoil(dt);
    } else if (remoteAim_) {
        resetStrideContacts();
        aimStance_ = 0.0f;
        recoilDegrees_ = recoilVelocity_ = recoilTwist_ = 0.0f;
    }
    if (remoteAim_ && remoteWholeClip_) remoteGroundFit();

    if (remoteAim_ && !remoteOwn) {
        m_Aiming_Blend_Factor =
            0.0f;  // (the look's own turns stay; the IK's blend comes up from nothing in the next own clip)
        aimRoom_ = kAimRoomClear;
    } else if ((customFlags() >> kCustomFlagAimingShift) & 1u) {
        aimingIk(dt);
    } else {
        f32 blend = m_Aiming_Blend_Factor - dt * kAimBlendRate;
        if (blend < 0.0f) blend = 0.0f;
        m_Aiming_Blend_Factor = blend;
        aimRoom_ = kAimRoomClear;
    }

    if (ikRan_ && !(remoteAim_ && !remoteOwn)) aimingPoseBlend(anim);
    // The table link may already have consumed the previous pose this frame.
    // Refresh its identity-offset attachment after the final hand solve.
    if (remoteView_ && remotePad_) {
        if (OBJ* pad = ai.SCR_ObjRefResolve(remotePad_)) {
            Gear::Mat4 grip;
            ai.SKL_GlobalGet(skeleton_, kRightProp, &grip);
            pad->matrixSetM44(&grip);
        }
    }
    ai.SKL_GlobalGet(skeleton_, kHead, &head_);      // Head into +0x668
    ai.SKL_GlobalGet(skeleton_, kCamBox, &camBox_);  // CamBox into +0x6A8
}

// Left whole although it is long (about 245 lines): it calls Rabbids/Math/Matrix.h's inline mulRows,
// inverseRows and matrixSlerp, and a cut into steps would make the compiler inline this unit's own
// (unfused) copies instead of the one the linker keeps (the unit is built with -ffp-contract=off).
void HumanPuppetThird::aimingIk(f32 dt) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ikRan_ = true;  // +0xADC
    f32 blend = dt * kAimBlendRate + m_Aiming_Blend_Factor;
    if (1.0f - blend < 0.0f) blend = 1.0f;
    m_Aiming_Blend_Factor = blend;

    // The aim: the body frame's look (+0xB2C) kept within 1.2 rad of the object's sight (its
    // matrix's Y, vt+0x3C; 0x10300CD0). [I] The original also inverts the object's matrix
    // (0x1005F560) and never reads it
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);
    Gear::Vec3 sight{objectMatrix.m[4], objectMatrix.m[5], objectMatrix.m[6]};
    const Gear::Vec3 aim = coneClamp(frameLook_, sight, kAimConeLimit);

    // The pivot's matrix in the object's space and the aimed point: its position plus the aim in
    // the object's axes (the object's vt+0x48, OBJ_VecGlobalToLocal's)
    Gear::Mat4 pivot;
    ai.SKL_OwnerGet(skeleton_, kAimPivot, &pivot);
    const Gear::Vec3 pivotPos{pivot.m[12], pivot.m[13], pivot.m[14]};
    Gear::Vec3 aimLocal;
    ai.OBJ_VecGlobalToLocal(object, &aim, &aimLocal);
    const Gear::Vec3 target{aimLocal.x + pivotPos.x, aimLocal.y + pivotPos.y, aimLocal.z + pivotPos.z};

    // The room ahead (+0xAE0): a sphere of 0.1 m swept from the pivot in the world along the aim
    // (query mask 0x1002, the puppet's own bodies ignored, world 0, one hit): a hit's distance when
    // nearer than the room grown by dt; clear, the room grows by dt while below 2
    Gear::Vec3 from = pivotPos;
    ai.OBJ_VecLocalToGlobal(object, &from, &from);
    const Gear::Vec3 objectPosition = object->posGet();  // vt+0x18
    from = {objectPosition.x + from.x, objectPosition.y + from.y, objectPosition.z + from.z};
    const Gear::Vec3 sweepEnd{aim.x + from.x, aim.y + from.y, aim.z + from.z};
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* queryParams = physicsInterface.queryParamsNew();  // vt+0xF4
    physics::SphereSweep* sweep = physicsInterface.sphereSweepNew();        // vt+0xC4
    const Gear::Vec3 delta{sweepEnd.x - from.x, sweepEnd.y - from.y, sweepEnd.z - from.z};

    sweep->set(kAimRoomRadius, &from, &delta);
    queryParams->ignoreObject(object);
    queryParams->queryMaskSet(kAimRoomQueryMask, 0);
    physics::World* world = physicsInterface.worldGet(0);
    sweep->commit();
    queryParams->commit();
    physics::Result* result = physicsInterface.castSphereSweepWorld(0, world, sweep, 1, queryParams);
    physicsInterface.queriesRun(0);
    if (result == nullptr || result->countGet() == 0) {
        if (aimRoom_ < kAimRoomMax) aimRoom_ = aimRoom_ + dt;
    } else {
        const physics::CastHit* hit = result->hitGet(0);
        f32 room = aimRoom_ + dt;
        if (hit->distance - room < 0.0f) room = hit->distance;
        aimRoom_ = room;
    }

    // The hands' targets: each hand in its prop's frame (H·P⁻¹) and each prop in the pivot's
    // (P·V⁻¹), both from the animation's pose
    const Gear::Mat4 pivotInv = inverseRows(pivot);
    Gear::Mat4 rightHand;
    Gear::Mat4 rightProp;
    Gear::Mat4 leftHand;
    Gear::Mat4 leftProp;

    ai.SKL_OwnerGet(skeleton_, kRightArm[2], &rightHand);
    ai.SKL_OwnerGet(skeleton_, kRightProp, &rightProp);
    const Gear::Mat4 rightHandInProp = mulRows(rightHand, inverseRows(rightProp));
    ai.SKL_OwnerGet(skeleton_, kLeftArm[2], &leftHand);
    ai.SKL_OwnerGet(skeleton_, kLeftProp, &leftProp);
    const Gear::Mat4 leftHandInProp = mulRows(leftHand, inverseRows(leftProp));
    Gear::Mat4 rightPropInPivot = mulRows(rightProp, pivotInv);
    Gear::Mat4 leftPropInPivot = mulRows(leftProp, pivotInv);

    // Both props pulled back along the pivot's Z by the most either reaches past the room ahead,
    // never nearer than 0.3 of its own distance
    {
        f32 pull = 0.0f;
        f32 room = aimRoom_;
        const f32 rightPropZ = rightPropInPivot.m[14];
        f32 leftPropZ = leftPropInPivot.m[14];

        if (room < rightPropZ) {
            const f32 least = rightPropZ * kPropLeastShare;
            f32 pulledTo = room;
            if (room - least < 0.0f) pulledTo = least;
            pull = pulledTo - rightPropZ;
        }

        if (room < leftPropZ) {
            const f32 least = leftPropZ * kPropLeastShare;
            if (room - least < 0.0f) room = least;
            if ((room - leftPropZ) - pull < 0.0f) pull = room - leftPropZ;
        }

        leftPropInPivot.m[14] = leftPropZ + pull;
        rightPropInPivot.m[14] = rightPropZ + pull;
    }

    // The aim's yaw: from the pivot's Z to the aimed point in its frame flattened on its XZ plane,
    // about its Y (0x10300540); the pivot turned by it about its own Y; then the pitch the same
    // in the turned frame on its YZ plane about its X, the pivot turned about its own X
    const Gear::Vec3 inPivot = pointThrough(target, pivotInv);
    const f32 yaw = signedAngle({0.0f, 0.0f, 1.0f}, {inPivot.x, 0.0f, inPivot.z}, {0.0f, 1.0f, 0.0f});
    rotateLocalY(pivot, yaw);
    const Gear::Vec3 inTurned = pointThrough(target, inverseRows(pivot));
    const f32 pitch = signedAngle({0.0f, 0.0f, 1.0f}, {0.0f, inTurned.y, inTurned.z}, {1.0f, 0.0f, 0.0f});
    rotateLocalX(pivot, pitch);

    aimingSpine(dt, yaw, pitch);

    // The shoulders: the yaw curve's turn about their Z (the right one +, the left one −), the
    // pitch curve's about their Y (the same), at the shoulders' speed
    {
        Gear::Mat4 right;
        Gear::Mat4 left;
        ai.SKL_LocalGet(skeleton_, kShoulder[0], &right);
        ai.SKL_LocalGet(skeleton_, kShoulder[1], &left);
        const f32 follow = blendStep(m_Aiming_BlendSpeed_Shoulder, dt);
        if (m_HorizontalAiming_Shoulder) {
            f32& angle = shoulderAngles_[0];
            angle = (ai.MTH_FloatCurve(m_HorizontalAiming_Shoulder, yaw) - angle) * follow + angle;
            rotateLocalZ(right, angle);
            rotateLocalZ(left, -angle);
        }

        if (m_VerticalAiming_Shoulder) {
            f32& angle = shoulderAngles_[1];
            angle = (ai.MTH_FloatCurve(m_VerticalAiming_Shoulder, pitch) - angle) * follow + angle;
            rotateLocalY(right, angle);
            rotateLocalY(left, -angle);
        }

        shoulderPose_[0] = right;
        shoulderPose_[1] = left;
        ai.SKL_LocalSet(skeleton_, kShoulder[0], &right);
        ai.SKL_LocalSet(skeleton_, kShoulder[1], &left);
    }

    // The turn clips move the scanner pivot sideways. Keep the pad near the
    // camera ray, carrying both grip targets together before solving either arm.
    if (remoteView_ && remoteOwnClip_) {
        const auto pad = mulRows(rightPropInPivot, pivot);
        const f32 flat = std::hypot(aimLocal.x, aimLocal.y);
        if (flat > 0.001f) {
            const f32 x = aimLocal.y / flat, y = -aimLocal.x / flat;
            const f32 side = pad.m[12] * x + pad.m[13] * y;
            const f32 correction = 0.85f * std::clamp(side, -0.14f, 0.14f);
            pivot.m[12] -= correction * x;
            pivot.m[13] -= correction * y;
        }
    }

    // The arms: each prop carried from the pivot's first frame to its turned one (P·V⁻¹·V'), the
    // hand's target that prop's hand (H·P⁻¹·P'); the chain (arm, forearm, hand, in the object's
    // space after the turns above) solved toward it (0x10011F70: 20 passes, 0.01 m); kept as
    // locals: the arm against its shoulder, the forearm against the arm, the hand the target
    // against the forearm
    {
        Gear::Mat4 shoulder;
        ai.SKL_OwnerGet(skeleton_, kShoulder[0], &shoulder);
        const Gear::Mat4 shoulderInv = inverseRows(shoulder);
        Gear::Mat4 chain[kArmChainCount];
        for (int i = 0; i < kArmChainCount; i++) ai.SKL_OwnerGet(skeleton_, kRightArm[i], &chain[i]);
        const Gear::Mat4 handTarget = mulRows(rightHandInProp, mulRows(rightPropInPivot, pivot));
        chainSolve(chain, kArmChainCount, handTarget, kArmSolverPasses, kArmSolverTolerance);
        rightArmPose_[0] = mulRows(chain[0], shoulderInv);
        rightArmPose_[1] = mulRows(chain[1], inverseRows(chain[0]));
        rightArmPose_[2] = mulRows(handTarget, inverseRows(chain[1]));
    }

    {
        Gear::Mat4 shoulder;
        ai.SKL_OwnerGet(skeleton_, kShoulder[1], &shoulder);
        const Gear::Mat4 shoulderInv = inverseRows(shoulder);
        Gear::Mat4 chain[kArmChainCount];
        for (int i = 0; i < kArmChainCount; i++) ai.SKL_OwnerGet(skeleton_, kLeftArm[i], &chain[i]);
        const Gear::Mat4 handTarget = mulRows(leftHandInProp, mulRows(leftPropInPivot, pivot));
        chainSolve(chain, kArmChainCount, handTarget, kArmSolverPasses, kArmSolverTolerance);
        leftArmPose_[0] = mulRows(chain[0], shoulderInv);
        leftArmPose_[1] = mulRows(chain[1], inverseRows(chain[0]));
        leftArmPose_[2] = mulRows(handTarget, inverseRows(chain[1]));
    }

    aimingHead(dt, target);

    // vt+0xB8, vt+0xF8, vt+0xC8
    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(queryParams);
    physicsInterface.sphereSweepRelease(sweep);
}

void HumanPuppetThird::aimingSpine(f32 dt, f32 yaw, f32 pitch) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // Keep ordinary look smoothing separate from the scanner's clip transitions.
    auto& angles = remoteAim_ && !remoteOwnClip_ && !remoteWholeClip_ ? remoteSpineAngles_ : spineAngles_;
    // The spine: each bone's local turned about its X by its yaw curve's value and about its Z by
    // its pitch curve's, each turn following its curve at the bone's speed (+0x760..), set and kept
    for (int i = 0; i < kSpineCount; i++) {
        Gear::Mat4 local;
        ai.SKL_LocalGet(skeleton_, kSpine[i], &local);
        const f32 follow = blendStep(m_Aiming_BlendSpeed_Spine0[i], dt);
        if (m_HorizontalAiming_Spine0[i]) {
            f32& angle = angles[i][0];
            angle = (ai.MTH_FloatCurve(m_HorizontalAiming_Spine0[i], yaw) - angle) * follow + angle;
            rotateLocalX(local, angle);
        }

        if (m_VerticalAiming_Spine0[i]) {
            f32& angle = angles[i][1];
            angle = (ai.MTH_FloatCurve(m_VerticalAiming_Spine0[i], pitch) - angle) * follow + angle;
            rotateLocalZ(local, angle);
        }

        spinePose_[i] = local;
        ai.SKL_LocalSet(skeleton_, kSpine[i], &local);
    }
}

void HumanPuppetThird::aimingHead(f32 dt, const Gear::Vec3& target) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // Neck and Head: with m_Aiming_Head, the angle from Head's sight (its Y) to the aimed point,
    // about the axis (direction × sight) (0x10300540), through the curve, followed at the head's
    // speed (+0x794); its rotation (0x102FF480) 0.2 of the way from the identity for Neck's axes
    // (its position kept) and 0.6 for Head's (0x102FEFB0); Head carried with the turned Neck
    // first. Kept as locals: Neck against Spine2, Head against Neck's first matrix (so Head turns
    // with Neck's share twice)
    {
        Gear::Mat4 head;
        Gear::Mat4 neck;
        Gear::Mat4 spine2;

        ai.SKL_OwnerGet(skeleton_, kHead, &head);
        ai.SKL_OwnerGet(skeleton_, kNeck, &neck);
        ai.SKL_OwnerGet(skeleton_, kSpine[2], &spine2);
        const Gear::Mat4 spine2Inv = inverseRows(spine2);
        const Gear::Mat4 neckInv = inverseRows(neck);
        if (m_Aiming_Head) {
            const f32 follow = blendStep(m_Aiming_BlendSpeed_Head, dt);
            Gear::Vec3 direction{target.x - head.m[12], target.y - head.m[13], target.z - head.m[14]};
            const f32 directionLength =
                std::sqrt((direction.y * direction.y + direction.x * direction.x) + direction.z * direction.z);

            if (directionLength == 0.0f) {
                direction = {};
            } else {
                const f32 inverseLength = 1.0f / directionLength;
                direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
            }

            const Gear::Vec3 headSight{head.m[4], head.m[5], head.m[6]};
            Gear::Vec3 axis{headSight.z * direction.y - headSight.y * direction.z,
                            headSight.x * direction.z - headSight.z * direction.x,
                            headSight.y * direction.x - headSight.x * direction.y};
            const f32 axisLength = std::sqrt((axis.y * axis.y + axis.x * axis.x) + axis.z * axis.z);

            if (axisLength == 0.0f) {
                axis = {};
            } else {
                const f32 inverseLength = 1.0f / axisLength;
                axis = {inverseLength * axis.x, inverseLength * axis.y, inverseLength * axis.z};
            }

            const f32 angle = ai.MTH_FloatCurve(m_Aiming_Head, signedAngle(headSight, direction, axis));
            auto& headAngle = remoteAim_ && !remoteOwnClip_ && !remoteWholeClip_ ? remoteHeadAngle_ : headAngle_;
            headAngle = (angle - headAngle) * follow + headAngle;
            const Gear::Mat4 turn = axisRotation(axis, headAngle);
            const Gear::Mat4 identity;
            const Gear::Mat4 neckTurn = matrixSlerp(identity, turn, kNeckTurnShare);
            const Gear::Mat4 headTurn = matrixSlerp(identity, turn, kHeadTurnShare);
            const Gear::Vec3 neckPos{neck.m[12], neck.m[13], neck.m[14]};

            neck.m[14] = 0.0f;
            neck.m[13] = 0.0f;
            neck.m[12] = 0.0f;
            neck = mulRows(neck, neckTurn);
            neck.m[12] = neckPos.x;
            neck.m[13] = neckPos.y;
            neck.m[14] = neckPos.z;
            head = mulRows(mulRows(head, neckInv), neck);
            const Gear::Vec3 headPos{head.m[12], head.m[13], head.m[14]};
            head.m[14] = 0.0f;
            head.m[13] = 0.0f;
            head.m[12] = 0.0f;  // DAT_1039A3B0
            head = mulRows(head, headTurn);
            head.m[12] = headPos.x;
            head.m[13] = headPos.y;
            head.m[14] = headPos.z;
        }

        neckPose_ = mulRows(neck, spine2Inv);
        headPose_ = mulRows(head, neckInv);
    }
}

// Use the scanner's curves without sweeping for prop clearance or solving its hand targets.
void HumanPuppetThird::remoteLookPose(f32 dt) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 before, after, head;
    ai.SKL_OwnerGet(skeleton_, kSpine[2], &before);
    Gear::Vec3 sight{0.0f, 1.0f, 0.0f};
    Gear::Vec3 look;
    ai.OBJ_VecGlobalToLocal(object, &frameLook_, &look);
    const auto aim = coneClamp(look, sight, kAimConeLimit);
    // The idle and weapon clips have no aligned scanner pivot. In its neutral frame
    // X points right, Y down and Z forward. Keep the target relative to the head.
    aimingSpine(dt, std::atan2(aim.x, aim.y), std::atan2(aim.z, std::hypot(aim.x, aim.y)));
    ai.SKL_OwnerGet(skeleton_, kHead, &head);
    const Gear::Vec3 target{head.m[12] + aim.x, head.m[13] + aim.y, head.m[14] + aim.z};
    aimingHead(dt, target);
    ai.SKL_LocalSet(skeleton_, kNeck, &neckPose_);
    ai.SKL_LocalSet(skeleton_, kHead, &headPose_);

    // The weapon clip needs the combined chest turn, so only the remaining aim goes to the arms.
    ai.SKL_OwnerGet(skeleton_, kSpine[2], &after);
    const auto delta = mulRows(inverseRows(before), after);
    chestYaw_ = std::atan2(-delta.m[4], delta.m[5]);
    chestPitch_ = std::atan2(delta.m[6], std::hypot(delta.m[4], delta.m[5]));
}

void HumanPuppetThird::aimingPoseBlend(AimingLocals& anim) {
    // Each bone in the IK's order: its translation lerped from the animation's local toward the
    // kept one by the blend (kept to 0..1), its rotation slerped (0x102FEFB0), set (SKL_LocalSet)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto blend = [&](Gear::Mat4& local, const Gear::Mat4& pose, u32 bone) {
        const f32 factor = m_Aiming_Blend_Factor;
        f32 clamped = factor;
        if (factor < 0.0f) clamped = 0.0f;
        if (1.0f - factor < 0.0f) clamped = 1.0f;
        const f32 x = (pose.m[12] - local.m[12]) * clamped + local.m[12];
        const f32 y = (pose.m[13] - local.m[13]) * clamped + local.m[13];
        const f32 z = (pose.m[14] - local.m[14]) * clamped + local.m[14];

        local = matrixSlerp(local, pose, factor);
        local.m[12] = x;
        local.m[13] = y;
        local.m[14] = z;
        ai.SKL_LocalSet(skeleton_, bone, &local);
    };

    for (int i = 0; i < kSpineCount; i++) blend(anim.spine[i], spinePose_[i], kSpine[i]);
    for (int i = 0; i < kShoulderCount; i++) blend(anim.shoulder[i], shoulderPose_[i], kShoulder[i]);
    for (int i = 0; i < kArmChainCount; i++) {
        blend(anim.rightArm[i], rightArmPose_[i], kRightArm[i]);
        blend(anim.leftArm[i], leftArmPose_[i], kLeftArm[i]);
    }

    blend(anim.neck, neckPose_, kNeck);
    blend(anim.head, headPose_, kHead);
}

}  // namespace Rabbids
