// rabbids::Sondra, the aim half (class registered at 0x1018CF40): reads the aim curves and rates from the reflected
// fields (aimFieldsRead), eases an angle along a curve (AimCurve::follow) and poses her spine, shoulders, arms, neck
// and head toward the aim direction (aimPoseUpdate, 0x10188DB0). It is a second file on purpose: this one is built with
// -ffp-contract=off (the aim math calls header inline functions and must stay unfused) and Sondra.cpp is not, so each
// stays equal to the old file's instructions.
// Was: sondra_aim.cpp (the class is declared in Sondra.h, the old sondra.h).
// Docs: docs/gameplay/flow/scripts.md (Sondra's Swamp encounter: the aim solve at 0x10188DB0, its 1.2 rad cone and
// the 20-pass arm solve).

#include "Rabbids/Gameplay/Sondra.h"

#include <algorithm>
#include <string>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Math/InverseKinematics.h"
#include "Rabbids/Math/Matrix.h"

namespace Rabbids {
namespace {

// The bone the aim is measured from: the right shoulder's prop frame (docs/gameplay/flow/scripts.md: yaw, then pitch,
// "in the RightShoulderProp1 frame").
constexpr u32 kAimPivot = 0xA2F1B7B2;

// The two prop frames the hands hold, right then left (Sondra.h names the hashes).
constexpr u32 kProps[] = {Sondra::kBoneRightProp1, Sondra::kBoneLeftProp1};  // RightProp1, LeftProp1

// The indexes of the aim chain's joints in kBones: three spine bones, the right and left shoulder (3, 4), the right arm
// (upper arm, forearm, hand: 5..7), the left arm (8..10), the neck and the head.
enum Joint { kSpine, kRightShoulder = 3, kRightArm = 5, kLeftArm = 8, kNeck = 11, kHead };

// The 13 bones of the aim chain, in Joint order: the DLL's hashes [V]. The table has no names; the roles are by use
// [I], except the first, which the docs call the Spine (SKL_GlobalGet(0x530EC1CB), 0x1008695C).
constexpr std::array<u32, 13> kBones{
    0x530EC1CB,  // 0 spine (the Spine bone: 0x1008D6E0's cache)
    0x8F39FA4E,  // 1 spine
    0x1630ABF4,  // 2 spine (the neck's parent)
    0xF60647E5,  // 3 right shoulder
    0x2D4660A8,  // 4 left shoulder
    0x6BB3F727,  // 5 right upper arm
    0x7257A1AA,  // 6 right forearm
    0x75F94D30,  // 7 right hand
    0xEB830ADA,  // 8 left upper arm
    0x89B93A80,  // 9 left forearm
    0xB675F36C,  // 10 left hand
    0x8023796D,  // 11 neck
    0x07C159A2,  // 12 head
};

constexpr Gear::Vec3 kX{1, 0, 0};
constexpr Gear::Vec3 kY{0, 1, 0};
constexpr Gear::Vec3 kZ{0, 0, 1};

// 0x10188DB0: the action item's custom bit that asks for the aim solve; it ramps the blend up at ten per second and
// off again at the same rate when the item no longer has it.
constexpr u32 kItemSolveAim = 0x20;
constexpr f32 kAimBlendRate = 10.0f;

constexpr f32 kAimCone = 1.2f;  // radians around the actor's sight (0x10300CD0)

// The arm chains are solved by 0x10011F70: three bones, 20 passes, to 0.01 m.
constexpr int kArmChainLength = 3;
constexpr int kArmSolvePasses = 20;
constexpr f32 kArmSolveTolerance = 0.01f;

// How far the neck and the head follow the head turn (the matrixSlerp factors from the identity). [I] untraced: the
// values are the code's.
constexpr f32 kNeckTurnShare = 0.2f;
constexpr f32 kHeadTurnShare = 0.6f;

// The translation of a matrix is its row 3: m[12], m[13], m[14].
Gear::Vec3 translation(const Gear::Mat4& matrix) { return {matrix.m[12], matrix.m[13], matrix.m[14]}; }

void turnAtJoint(Gear::Mat4& joint, const Gear::Mat4& rotation) {
    const Gear::Vec3 position = translation(joint);
    joint.m[14] = 0.0f;
    joint.m[13] = 0.0f;
    joint.m[12] = 0.0f;
    joint = mulRows(joint, rotation);
    joint.m[12] = position.x;
    joint.m[13] = position.y;
    joint.m[14] = position.z;
}
}  // namespace

void Sondra::aimFieldsRead(const reflx::View& values) {
    // 0x1018CF40 and 0x10188900: the curve handles, rates and initial blend of the aim listener.
    auto readJoint = [&](AimJoint& joint, const std::string& suffix) {
        joint.yaw.curve = curveGet(values.keyField("m_HorizontalAiming_" + suffix).value_or(0));
        joint.pitch.curve = curveGet(values.keyField("m_VerticalAiming_" + suffix).value_or(0));
        joint.speed = values.f32Field("m_Aiming_BlendSpeed_" + suffix).value_or(0);
    };

    for (size_t i = 0; i < spineAim_.size(); ++i) readJoint(spineAim_[i], "Spine" + std::to_string(i));
    readJoint(shoulderAim_, "Shoulder");
    headAim_.curve = curveGet(values.keyField("m_Aiming_Head").value_or(0));
    headAimSpeed_ = values.f32Field("m_Aiming_BlendSpeed_Head").value_or(0);
    initialAimBlend_ = values.f32Field("m_Aiming_Blend_Factor").value_or(0);
}

void Sondra::AimCurve::follow(f32 target, f32 step) {
    if (curve) angle += (g_AIFunctionTable->MTH_FloatCurve(curve, target) - angle) * step;
}

void Sondra::aimPoseUpdate(f32 dt) {
    // 0x10188DB0: pose after ACT and before the rifle and laser follow the hand.
    const auto& ai = *g_AIFunctionTable;
    const u32 flags = u32(ai.ACT_ActionCustomBitGet(kit_, action_, ai.ACT_ItemCurGet(kit_)));
    const bool solve = (flags & kItemSolveAim) != 0;

    aimBlend_ = std::clamp(aimBlend_ + (solve ? dt : -dt) * kAimBlendRate, 0.0f, 1.0f);
    if (solve) aimSolved_ = true;
    if (!aimSolved_ || aimBlend_ == 0.0f) return;

    // A bone's matrix in the object's space.
    auto boneInOwner = [&](u32 bone) {
        Gear::Mat4 matrix;
        ai.SKL_OwnerGet(skeleton_, bone, &matrix);
        return matrix;
    };

    std::array<Gear::Mat4, kBones.size()> animated;
    for (size_t i = 0; i < kBones.size(); ++i) ai.SKL_LocalGet(skeleton_, kBones[i], &animated[i]);

    if (solve) {
        Gear::Vec3 sight = object->sightGet();
        const Gear::Vec3 worldAim = coneClamp(aimDirection_, sight, kAimCone);
        Gear::Vec3 localAim;

        ai.OBJ_VecGlobalToLocal(object, &worldAim, &localAim);
        Gear::Mat4 pivot = boneInOwner(kAimPivot);
        const Gear::Mat4 pivotInverse = inverseRows(pivot);
        const Gear::Vec3 target = translation(pivot) + localAim;
        Gear::Mat4 propInPivot[2];
        Gear::Mat4 handInProp[2];

        for (size_t side = 0; side < 2; ++side) {
            const Gear::Mat4 prop = boneInOwner(kProps[side]);
            propInPivot[side] = mulRows(prop, pivotInverse);
            handInProp[side] = mulRows(boneInOwner(kBones[kRightArm + side * 3 + 2]), inverseRows(prop));
        }

        // The pitch is measured after turning the pivot in yaw.
        const Gear::Vec3 inPivot = pivotInverse.transformPoint(target);
        const f32 yaw = signedAngle(kZ, {inPivot.x, 0, inPivot.z}, kY);
        rotateLocalY(pivot, yaw);
        const Gear::Vec3 inTurnedPivot = inverseRows(pivot).transformPoint(target);
        const f32 pitch = signedAngle(kZ, {0, inTurnedPivot.y, inTurnedPivot.z}, kX);
        rotateLocalX(pivot, pitch);

        for (size_t i = 0; i < spineAim_.size(); ++i) {
            AimJoint& joint = spineAim_[i];
            const f32 step = std::min(joint.speed * dt, 1.0f);
            joint.yaw.follow(yaw, step);
            joint.pitch.follow(pitch, step);
            Gear::Mat4& pose = aimedLocals_[kSpine + i];
            pose = animated[kSpine + i];
            rotateLocalX(pose, joint.yaw.angle);
            rotateLocalZ(pose, joint.pitch.angle);
            ai.SKL_LocalSet(skeleton_, kBones[kSpine + i], &pose);
        }

        const f32 shoulderStep = std::min(shoulderAim_.speed * dt, 1.0f);
        shoulderAim_.yaw.follow(yaw, shoulderStep);
        shoulderAim_.pitch.follow(pitch, shoulderStep);
        for (size_t side = 0; side < 2; ++side) {
            const size_t shoulder = kRightShoulder + side;
            const f32 sign = side == 0 ? 1.0f : -1.0f;
            Gear::Mat4& pose = aimedLocals_[shoulder];

            pose = animated[shoulder];
            rotateLocalZ(pose, sign * shoulderAim_.yaw.angle);
            rotateLocalY(pose, sign * shoulderAim_.pitch.angle);
            ai.SKL_LocalSet(skeleton_, kBones[shoulder], &pose);
        }

        // Carry the hand-to-prop offsets through the turned pivot. The two
        // chains keep the authored grip (0x10011F70, 20 passes and 0.01 m).
        for (size_t side = 0; side < 2; ++side) {
            const size_t arm = kRightArm + side * 3;
            Gear::Mat4 chain[] = {boneInOwner(kBones[arm]), boneInOwner(kBones[arm + 1]), boneInOwner(kBones[arm + 2])};
            const Gear::Mat4 wrist = mulRows(handInProp[side], mulRows(propInPivot[side], pivot));

            chainSolve(chain, kArmChainLength, wrist, kArmSolvePasses, kArmSolveTolerance);
            aimedLocals_[arm] = mulRows(chain[0], inverseRows(boneInOwner(kBones[kRightShoulder + side])));
            aimedLocals_[arm + 1] = mulRows(chain[1], inverseRows(chain[0]));
            aimedLocals_[arm + 2] = mulRows(wrist, inverseRows(chain[1]));
        }

        Gear::Mat4 neck = boneInOwner(kBones[kNeck]);
        Gear::Mat4 head = boneInOwner(kBones[kHead]);
        const Gear::Mat4 neckInverse = inverseRows(neck);

        if (headAim_.curve) {
            const Gear::Vec3 direction = Gear::normalize(target - translation(head));
            const Gear::Vec3 headSight = {head.m[4], head.m[5], head.m[6]};
            const Gear::Vec3 axis = Gear::normalize(Gear::cross(direction, headSight));

            headAim_.follow(signedAngle(headSight, direction, axis), std::min(headAimSpeed_ * dt, 1.0f));
            const Gear::Mat4 turn = axisRotation(axis, headAim_.angle);
            const Gear::Mat4 identity;
            turnAtJoint(neck, matrixSlerp(identity, turn, kNeckTurnShare));
            head = mulRows(mulRows(head, neckInverse), neck);
            turnAtJoint(head, matrixSlerp(identity, turn, kHeadTurnShare));
        }

        aimedLocals_[kNeck] = mulRows(neck, inverseRows(boneInOwner(kBones[kSpine + 2])));
        aimedLocals_[kHead] = mulRows(head, neckInverse);
    }

    // Both paths blend the animation toward the cached IK locals.
    for (size_t i = 0; i < kBones.size(); ++i) {
        const Gear::Mat4& aimed = aimedLocals_[i];
        const Gear::Vec3 from = translation(animated[i]);
        const Gear::Vec3 position = from + (translation(aimed) - from) * aimBlend_;
        Gear::Mat4 pose = matrixSlerp(animated[i], aimed, aimBlend_);

        pose.m[12] = position.x;
        pose.m[13] = position.y;
        pose.m[14] = position.z;
        ai.SKL_LocalSet(skeleton_, kBones[i], &pose);
    }
}
}  // namespace Rabbids
