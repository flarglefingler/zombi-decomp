// rabbids::HumanPuppetThird's end of the object pass (its listener's event 0x2000, 0x1007FBA0):
// the steering into the DYN, the aiming IK and its blend, and the head's and camera box's caches.
// docs/player.md, The survivor's puppets.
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
constexpr u32 kSpine[3] = {0x530EC1CB, 0x8F39FA4E, 0x1630ABF4};
constexpr u32 kShoulder[2] = {0xF60647E5, 0x2D4660A8};
constexpr u32 kLeftArm[3] = {0xEB830ADA, 0x89B93A80, 0xB675F36C};
constexpr u32 kRightArm[3] = {0x6BB3F727, 0x7257A1AA, 0x75F94D30};
constexpr u32 kNeck = 0x8023796D, kHead = 0x07C159A2, kCamBox = 0x9AB57F8A;

// The aim's pivot (its frame turned toward the aim) and the hands' props (RightProp1, the hammer's
// and the scanner pad's bone, and the left one)
constexpr u32 kAimPivot = 0xA2F1B7B2;
constexpr u32 kRightProp = 0x9820BF06, kLeftProp = 0xFA3E2E67;

// A point through a matrix (rows): ((x X + y Y) + z Z) + T
Gear::Vec3 pointThrough(Gear::Vec3 p, const Gear::Mat4& m) {
    const f32* r = m.m;
    return {((p.x * r[0] + r[4] * p.y) + r[8] * p.z) + r[12], ((p.x * r[1] + r[5] * p.y) + r[9] * p.z) + r[13],
            ((p.x * r[2] + r[6] * p.y) + r[10] * p.z) + r[14]};
}

// A rate × dt kept to 1
f32 blendStep(f32 speed, f32 dt) {
    const f32 k = speed * dt;
    return 1.0f - k < 0.0f ? 1.0f : k;
}

}  // namespace

void HumanPuppetThird::objectPassEnd() {
    // 0x1007FBA0: nothing while its object doesn't apply (its vt+0x68)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsApply(object) == 0) return;
    const f32 dt = ai.TIME_GetDT();
    m_Steering.afterAnim(dt);  // 0x1027FAF0: the root motion, the push into the DYN
    m_Steering.frameEnd();     // 0x10280C20
    speed_ = m_Steering.measuredSpeed();  // +0x264 = +0x500

    // [I] The original has no test: the third-person puppet always has its skeleton
    if (!skeleton_) return;

    // The animation's locals of the IK's bones
    AimingLocals anim;
    for (int i = 0; i < 3; i++) ai.SKL_LocalGet(skeleton_, kSpine[i], &anim.spine[i]);
    for (int i = 0; i < 2; i++) ai.SKL_LocalGet(skeleton_, kShoulder[i], &anim.shoulder[i]);
    for (int i = 0; i < 3; i++) {
        ai.SKL_LocalGet(skeleton_, kRightArm[i], &anim.rightArm[i]);
        ai.SKL_LocalGet(skeleton_, kLeftArm[i], &anim.leftArm[i]);
    }

    ai.SKL_LocalGet(skeleton_, kNeck, &anim.neck);
    ai.SKL_LocalGet(skeleton_, kHead, &anim.head);

    // The aiming IK while the action's custom flags (vt+0x118) have 0x20, its blend (+0x5DC) up
    // at 20 / s; else the blend down at 20 / s and the room ahead FLT_MAX
    if ((customFlags() >> 5) & 1u) {
        aimingIk(dt);
    } else {
        f32 b = m_Aiming_Blend_Factor - dt * 20.0f;
        if (b < 0.0f) b = 0.0f;
        m_Aiming_Blend_Factor = b;
        aimRoom_ = 3.402822e+38f;  // 0x7F7FFFF8
    }

    if (ikRan_) aimingPoseBlend(anim);
    ai.SKL_GlobalGet(skeleton_, kHead, &head_);      // Head into +0x668
    ai.SKL_GlobalGet(skeleton_, kCamBox, &camBox_);  // CamBox into +0x6A8
}

void HumanPuppetThird::aimingIk(f32 dt) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ikRan_ = true;  // +0xADC
    f32 b = dt * 20.0f + m_Aiming_Blend_Factor;
    if (1.0f - b < 0.0f) b = 1.0f;
    m_Aiming_Blend_Factor = b;

    // The aim: the body frame's look (+0xB2C) kept within 1.2 rad of the object's sight (its
    // matrix's Y, vt+0x3C; 0x10300CD0). [I] The original also inverts the object's matrix
    // (0x1005F560) and never reads it
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);
    Gear::Vec3 sight{objectMatrix.m[4], objectMatrix.m[5], objectMatrix.m[6]};
    const Gear::Vec3 aim = coneClamp(frameLook_, sight, 1.2f);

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
    const Gear::Vec3 pos = object->posGet();  // vt+0x18
    from = {pos.x + from.x, pos.y + from.y, pos.z + from.z};
    const Gear::Vec3 to{aim.x + from.x, aim.y + from.y, aim.z + from.z};
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();  // vt+0xF4
    physics::SphereSweep* sweep = physics.sphereSweepNew();   // vt+0xC4
    const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

    sweep->set(0.1f, &from, &delta);
    params->ignoreObject(object);
    params->queryMaskSet(0x1002, 0);
    physics::World* world = physics.worldGet(0);
    sweep->commit();
    params->commit();
    physics::Result* result = physics.castSphereSweepWorld(0, world, sweep, 1, params);
    physics.queriesRun(0);
    if (result == nullptr || result->countGet() == 0) {
        if (aimRoom_ < 2.0f) aimRoom_ = aimRoom_ + dt;
    } else {
        const physics::CastHit* hit = result->hitGet(0);
        f32 room = aimRoom_ + dt;
        if (hit->distance - room < 0.0f) room = hit->distance;
        aimRoom_ = room;
    }

    // The hands' targets: each hand in its prop's frame (H·P⁻¹) and each prop in the pivot's
    // (P·V⁻¹), both from the animation's pose
    const Gear::Mat4 pivotInv = inverseRows(pivot);
    Gear::Mat4 rightHand, rightProp, leftHand, leftProp;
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
        const f32 rz = rightPropInPivot.m[14];
        f32 lz = leftPropInPivot.m[14];

        if (room < rz) {
            const f32 least = rz * 0.3f;
            f32 m = room;
            if (room - least < 0.0f) m = least;
            pull = m - rz;
        }

        if (room < lz) {
            const f32 least = lz * 0.3f;
            if (room - least < 0.0f) room = least;
            if ((room - lz) - pull < 0.0f) pull = room - lz;
        }

        leftPropInPivot.m[14] = lz + pull;
        rightPropInPivot.m[14] = rz + pull;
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

    // The spine: each bone's local turned about its X by its yaw curve's value and about its Z by
    // its pitch curve's, each turn following its curve at the bone's speed (+0x760..), set and kept
    for (int i = 0; i < 3; i++) {
        Gear::Mat4 m;
        ai.SKL_LocalGet(skeleton_, kSpine[i], &m);
        const f32 k = blendStep(m_Aiming_BlendSpeed_Spine0[i], dt);
        if (m_HorizontalAiming_Spine0[i]) {
            f32& a = spineAngles_[i][0];
            a = (ai.MTH_FloatCurve(m_HorizontalAiming_Spine0[i], yaw) - a) * k + a;
            rotateLocalX(m, a);
        }

        if (m_VerticalAiming_Spine0[i]) {
            f32& a = spineAngles_[i][1];
            a = (ai.MTH_FloatCurve(m_VerticalAiming_Spine0[i], pitch) - a) * k + a;
            rotateLocalZ(m, a);
        }

        spinePose_[i] = m;
        ai.SKL_LocalSet(skeleton_, kSpine[i], &m);
    }

    // The shoulders: the yaw curve's turn about their Z (the right one +, the left one −), the
    // pitch curve's about their Y (the same), at the shoulders' speed
    {
        Gear::Mat4 right, left;
        ai.SKL_LocalGet(skeleton_, kShoulder[0], &right);
        ai.SKL_LocalGet(skeleton_, kShoulder[1], &left);
        const f32 k = blendStep(m_Aiming_BlendSpeed_Shoulder, dt);
        if (m_HorizontalAiming_Shoulder) {
            f32& a = shoulderAngles_[0];
            a = (ai.MTH_FloatCurve(m_HorizontalAiming_Shoulder, yaw) - a) * k + a;
            rotateLocalZ(right, a);
            rotateLocalZ(left, -a);
        }

        if (m_VerticalAiming_Shoulder) {
            f32& a = shoulderAngles_[1];
            a = (ai.MTH_FloatCurve(m_VerticalAiming_Shoulder, pitch) - a) * k + a;
            rotateLocalY(right, a);
            rotateLocalY(left, -a);
        }

        shoulderPose_[0] = right;
        shoulderPose_[1] = left;
        ai.SKL_LocalSet(skeleton_, kShoulder[0], &right);
        ai.SKL_LocalSet(skeleton_, kShoulder[1], &left);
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
        Gear::Mat4 chain[3];
        for (int i = 0; i < 3; i++) ai.SKL_OwnerGet(skeleton_, kRightArm[i], &chain[i]);
        const Gear::Mat4 handTarget = mulRows(rightHandInProp, mulRows(rightPropInPivot, pivot));
        chainSolve(chain, 3, handTarget, 20, 0.01f);
        rightArmPose_[0] = mulRows(chain[0], shoulderInv);
        rightArmPose_[1] = mulRows(chain[1], inverseRows(chain[0]));
        rightArmPose_[2] = mulRows(handTarget, inverseRows(chain[1]));
    }

    {
        Gear::Mat4 shoulder;
        ai.SKL_OwnerGet(skeleton_, kShoulder[1], &shoulder);
        const Gear::Mat4 shoulderInv = inverseRows(shoulder);
        Gear::Mat4 chain[3];
        for (int i = 0; i < 3; i++) ai.SKL_OwnerGet(skeleton_, kLeftArm[i], &chain[i]);
        const Gear::Mat4 handTarget = mulRows(leftHandInProp, mulRows(leftPropInPivot, pivot));
        chainSolve(chain, 3, handTarget, 20, 0.01f);
        leftArmPose_[0] = mulRows(chain[0], shoulderInv);
        leftArmPose_[1] = mulRows(chain[1], inverseRows(chain[0]));
        leftArmPose_[2] = mulRows(handTarget, inverseRows(chain[1]));
    }

    // Neck and Head: with m_Aiming_Head, the angle from Head's sight (its Y) to the aimed point,
    // about the axis (direction × sight) (0x10300540), through the curve, followed at the head's
    // speed (+0x794); its rotation (0x102FF480) 0.2 of the way from the identity for Neck's axes
    // (its position kept) and 0.6 for Head's (0x102FEFB0); Head carried with the turned Neck
    // first. Kept as locals: Neck against Spine2, Head against Neck's first matrix (so Head turns
    // with Neck's share twice)
    {
        Gear::Mat4 head, neck, spine2;
        ai.SKL_OwnerGet(skeleton_, kHead, &head);
        ai.SKL_OwnerGet(skeleton_, kNeck, &neck);
        ai.SKL_OwnerGet(skeleton_, kSpine[2], &spine2);
        const Gear::Mat4 spine2Inv = inverseRows(spine2);
        const Gear::Mat4 neckInv = inverseRows(neck);
        if (m_Aiming_Head) {
            const f32 k = blendStep(m_Aiming_BlendSpeed_Head, dt);
            Gear::Vec3 d{target.x - head.m[12], target.y - head.m[13], target.z - head.m[14]};
            const f32 dl = std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);

            if (dl == 0.0f) {
                d = {};
            } else {
                const f32 inv = 1.0f / dl;
                d = {inv * d.x, inv * d.y, inv * d.z};
            }

            const Gear::Vec3 h{head.m[4], head.m[5], head.m[6]};
            Gear::Vec3 axis{h.z * d.y - h.y * d.z, h.x * d.z - h.z * d.x, h.y * d.x - h.x * d.y};
            const f32 al = std::sqrt((axis.y * axis.y + axis.x * axis.x) + axis.z * axis.z);

            if (al == 0.0f) {
                axis = {};
            } else {
                const f32 inv = 1.0f / al;
                axis = {inv * axis.x, inv * axis.y, inv * axis.z};
            }

            const f32 angle = ai.MTH_FloatCurve(m_Aiming_Head, signedAngle(h, d, axis));
            headAngle_ = (angle - headAngle_) * k + headAngle_;
            const Gear::Mat4 turn = axisRotation(axis, headAngle_);
            const Gear::Mat4 identity;
            const Gear::Mat4 neckTurn = matrixSlerp(identity, turn, 0.2f);
            const Gear::Mat4 headTurn = matrixSlerp(identity, turn, 0.6f);
            const Gear::Vec3 neckPos{neck.m[12], neck.m[13], neck.m[14]};

            neck.m[12] = neck.m[13] = neck.m[14] = 0.0f;
            neck = mulRows(neck, neckTurn);
            neck.m[12] = neckPos.x, neck.m[13] = neckPos.y, neck.m[14] = neckPos.z;
            head = mulRows(mulRows(head, neckInv), neck);
            const Gear::Vec3 headPos{head.m[12], head.m[13], head.m[14]};
            head.m[12] = head.m[13] = head.m[14] = 0.0f;  // DAT_1039A3B0
            head = mulRows(head, headTurn);
            head.m[12] = headPos.x, head.m[13] = headPos.y, head.m[14] = headPos.z;
        }

        neckPose_ = mulRows(neck, spine2Inv);
        headPose_ = mulRows(head, neckInv);
    }

    // vt+0xB8, vt+0xF8, vt+0xC8
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.sphereSweepRelease(sweep);
}

void HumanPuppetThird::aimingPoseBlend(AimingLocals& anim) {
    // Each bone in the IK's order: its translation lerped from the animation's local toward the
    // kept one by the blend (kept to 0..1), its rotation slerped (0x102FEFB0), set (SKL_LocalSet)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto blend = [&](Gear::Mat4& m, const Gear::Mat4& pose, u32 bone) {
        const f32 f = m_Aiming_Blend_Factor;
        f32 c = f;
        if (f < 0.0f) c = 0.0f;
        if (1.0f - f < 0.0f) c = 1.0f;
        const f32 x = (pose.m[12] - m.m[12]) * c + m.m[12];
        const f32 y = (pose.m[13] - m.m[13]) * c + m.m[13];
        const f32 z = (pose.m[14] - m.m[14]) * c + m.m[14];

        m = matrixSlerp(m, pose, f);
        m.m[12] = x, m.m[13] = y, m.m[14] = z;
        ai.SKL_LocalSet(skeleton_, bone, &m);
    };

    for (int i = 0; i < 3; i++) blend(anim.spine[i], spinePose_[i], kSpine[i]);
    for (int i = 0; i < 2; i++) blend(anim.shoulder[i], shoulderPose_[i], kShoulder[i]);
    for (int i = 0; i < 3; i++) {
        blend(anim.rightArm[i], rightArmPose_[i], kRightArm[i]);
        blend(anim.leftArm[i], leftArmPose_[i], kLeftArm[i]);
    }

    blend(anim.neck, neckPose_, kNeck);
    blend(anim.head, headPose_, kHead);
}

}  // namespace Rabbids
