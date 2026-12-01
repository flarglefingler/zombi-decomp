// A remote player's body in a co-op session: a walk, and its head and upper spine following the look its owner sends. Ours: the original's
// third-person survivor turns them only through the aiming IK (HumanPuppetThird::aimingIk, 0x1007FBA0's flag-0x20 branch), which
// turns the spine by curves authored for aiming a weapon and reaches the hands for its props: for a body with none of that it
// leaned the torso back when its owner looked up. This puts the pitch where a look belongs, on the head and the neck, with a small
// share on the upper spine, and the yaw the same way, each bone within its own limit (docs/after-finishing/coop.md 12.12).
// The body's own turn is the original's (movementStep, 0x1007F490: the body turns after the look is 0.8 rad off).
//
// The walk (remoteStride) is ours [I]: the data has no walk for the survivor's body (docs/after-finishing/coop.md 12.13, T515).
// The legs and arms swing about the axis across the way the body moves, from the idle's pose, by a phase that grows with the
// distance travelled so the feet keep up with the floor.
#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"

namespace Rabbids {

namespace {

constexpr u32 kSpine1 = 0x8F39FA4E;
constexpr u32 kSpine2 = 0x1630ABF4;
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kHead = 0x07C159A2;

// The look's yaw and pitch shared out along the chain, bottom up, and what each bone may turn at most (radians). The total yaw the
// chain turns, 72 degrees, is past the 0.8 rad (46 degrees) at which the body turns; the pitch, 88 degrees up and 83 down, past
// the 80 degrees the owner's look can be clamped to.
struct LookBone {
    u32 bone;
    u32 parent;
    f32 yawShare;
    f32 pitchShare;
    f32 yawLimit;
    f32 pitchUpLimit;
    f32 pitchDownLimit;
};

constexpr f32 kDegrees = 0.017453293f;
constexpr LookBone kLookBones[3] = {
    {kSpine2, kSpine1, 0.15f, 0.08f, 12.0f * kDegrees, 8.0f * kDegrees, 8.0f * kDegrees},
    {kNeck, kSpine2, 0.30f, 0.25f, 20.0f * kDegrees, 25.0f * kDegrees, 25.0f * kDegrees},
    {kHead, kNeck, 0.55f, 0.67f, 40.0f * kDegrees, 55.0f * kDegrees, 50.0f * kDegrees},
};

// The walk's bones (H_M_reg_Skelet.skn, the ragdoll's table in docs/formats/motion.md): thighs, shins, upper arms, forearms
constexpr u32 kRightUpLeg = 0x757F1291;
constexpr u32 kLeftUpLeg = 0x176183F0;
constexpr u32 kRightLeg = 0x863D09FC;
constexpr u32 kLeftLeg = 0x060DF401;
constexpr u32 kRightArm = 0x6BB3F727;
constexpr u32 kLeftArm = 0xEB830ADA;
constexpr u32 kRightForeArm = 0x7257A1AA;
constexpr u32 kLeftForeArm = 0x89B93A80;

constexpr f32 kLegLength = 0.85f;  // m, hip to foot: with the swing it gives the step the body covers in half a cycle
constexpr f32 kSwingBase = 0.20f;  // rad: the thighs' swing at a crawl, and what each m/s adds, to the most
constexpr f32 kSwingPerSpeed = 0.12f;
constexpr f32 kSwingMost = 0.62f;
constexpr f32 kKneeMost = 0.95f;  // rad: the shin's bend at the swing's middle, at the most swing
constexpr f32 kArmShare = 0.45f;  // the arms' swing as a share of the thighs' (opposite them)
constexpr f32 kForeArmBend = 0.35f;  // rad: the forearms' bend forward at the most swing
constexpr f32 kMovingSpeed = 0.15f;  // m/s: below it the body stands; it is at full swing by kMovingFull
constexpr f32 kMovingFull = 0.5f;
constexpr f32 kBlendRate = 8.0f;  // per second: the swing's weight going to its target
constexpr f32 kDirectionRate = 10.0f;  // per second: the way of the swing following the way the body moves

constexpr f32 kLookFollowRate = 14.0f;  // per second: how fast a bone's angle goes to its target
constexpr f32 kPitchLimit = 80.0f * kDegrees;

// A vector turned about the unit axis by the angle (Rodrigues)
Gear::Vec3 turned(const Gear::Vec3& v, const Gear::Vec3& axis, f32 angle) {
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);
    const f32 dot = axis.x * v.x + axis.y * v.y + axis.z * v.z;
    const Gear::Vec3 cross{axis.y * v.z - axis.z * v.y, axis.z * v.x - axis.x * v.z, axis.x * v.y - axis.y * v.x};

    return {v.x * c + cross.x * s + axis.x * dot * (1.0f - c), v.y * c + cross.y * s + axis.y * dot * (1.0f - c),
            v.z * c + cross.z * s + axis.z * dot * (1.0f - c)};
}

// A bone's matrix (rows x, y, z, position) with its axes turned about an axis in the object's space, its position kept
void turnAxes(Gear::Mat4& m, const Gear::Vec3& axis, f32 angle) {
    for (int row = 0; row < 3; row++) {
        const Gear::Vec3 v{m.m[row * 4], m.m[row * 4 + 1], m.m[row * 4 + 2]};
        const Gear::Vec3 t = turned(v, axis, angle);
        m.m[row * 4] = t.x;
        m.m[row * 4 + 1] = t.y;
        m.m[row * 4 + 2] = t.z;
    }
}

}  // namespace

void HumanPuppetThird::remoteLook(f32 dt) {
    if (!skeleton_) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The look in the object's space: its yaw (left positive) and pitch (up positive) off the body's facing
    Gear::Vec3 look = frameLook_;
    Gear::Vec3 local{};
    ai.OBJ_VecGlobalToLocal(object, &look, &local);
    const f32 yawWanted = std::atan2(-local.x, local.y);
    const f32 pitchWanted = std::clamp(std::asin(std::clamp(local.z, -1.0f, 1.0f)), -kPitchLimit, kPitchLimit);

    const f32 follow = std::min(1.0f, dt * kLookFollowRate);
    f32 cumulativeYaw = 0.0f;
    for (int i = 0; i < 3; i++) {
        const LookBone& bone = kLookBones[i];
        const f32 yawTarget = std::clamp(yawWanted * bone.yawShare, -bone.yawLimit, bone.yawLimit);
        const f32 pitchTarget = std::clamp(pitchWanted * bone.pitchShare, -bone.pitchDownLimit, bone.pitchUpLimit);
        lookYaw_[i] += (yawTarget - lookYaw_[i]) * follow;
        lookPitch_[i] += (pitchTarget - lookPitch_[i]) * follow;
        cumulativeYaw += lookYaw_[i];

        // The bone's matrix in the object's space, turned about the object's up by its yaw and then about the heading's right by its
        // pitch (the bones below it have been turned already, so it carries theirs); its local against its parent's current matrix
        Gear::Mat4 owner;
        Gear::Mat4 parent;
        ai.SKL_OwnerGet(skeleton_, bone.bone, &owner);
        ai.SKL_OwnerGet(skeleton_, bone.parent, &parent);
        turnAxes(owner, {0.0f, 0.0f, 1.0f}, lookYaw_[i]);
        turnAxes(owner, {std::cos(cumulativeYaw), std::sin(cumulativeYaw), 0.0f}, lookPitch_[i]);
        const Gear::Mat4 localPose = mulRows(owner, inverseRows(parent));
        ai.SKL_LocalSet(skeleton_, bone.bone, &localPose);
    }
}

void HumanPuppetThird::remoteStride(f32 dt) {
    if (!skeleton_ || dt <= 0.0f) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The way the body moves in its own space, kept while it stands still (so a stop doesn't swing the legs about another axis)
    const f32 speed = std::sqrt(strideVelocity_.x * strideVelocity_.x + strideVelocity_.y * strideVelocity_.y);
    if (speed > kMovingSpeed) {
        Gear::Vec3 way{strideVelocity_.x / speed, strideVelocity_.y / speed, 0.0f};
        Gear::Vec3 local{};
        ai.OBJ_VecGlobalToLocal(object, &way, &local);
        const f32 length = std::sqrt(local.x * local.x + local.y * local.y);
        if (length > 1e-4f) {
            const Gear::Vec3 target{local.x / length, local.y / length, 0.0f};
            const f32 follow = std::min(1.0f, dt * kDirectionRate);
            Gear::Vec3 next{strideWay_.x + (target.x - strideWay_.x) * follow,
                            strideWay_.y + (target.y - strideWay_.y) * follow, 0.0f};
            const f32 nextLength = std::sqrt(next.x * next.x + next.y * next.y);
            strideWay_ = nextLength > 1e-4f ? Gear::Vec3{next.x / nextLength, next.y / nextLength, 0.0f} : target;
        }
    }

    const f32 moving = std::clamp((speed - kMovingSpeed) / (kMovingFull - kMovingSpeed), 0.0f, 1.0f);
    strideBlend_ += (moving - strideBlend_) * std::min(1.0f, dt * kBlendRate);
    if (strideBlend_ < 1e-3f) {
        strideBlend_ = 0.0f;
        return;
    }

    // The swing and the phase: half a cycle is one step, 2 L sin(swing) long, which the body covers at its speed
    const f32 swing = std::min(kSwingBase + kSwingPerSpeed * speed, kSwingMost);
    const f32 step = 2.0f * kLegLength * std::sin(swing);
    stridePhase_ += 3.14159265f * speed / step * dt;
    if (stridePhase_ > 6.2831853f) stridePhase_ -= 6.2831853f;

    const f32 weight = strideBlend_ * (swing / kSwingMost);
    const Gear::Vec3 axis{strideWay_.y, -strideWay_.x,
                          0.0f};  // way x up: a positive turn takes the hanging limb forward

    struct Limb {
        u32 bone;
        f32 angle;
    };
    const f32 sine = std::sin(stridePhase_);
    const f32 cosine = std::cos(stridePhase_);
    const f32 thigh = swing * strideBlend_ * sine;
    const f32 leftKnee = -kKneeMost * weight * std::max(0.0f, cosine);
    const f32 rightKnee = -kKneeMost * weight * std::max(0.0f, -cosine);
    const f32 arm = kArmShare * swing * strideBlend_ * sine;
    const Limb limbs[8] = {
        {kLeftUpLeg, thigh},   {kLeftLeg, leftKnee},
        {kRightUpLeg, -thigh}, {kRightLeg, rightKnee},
        {kLeftArm, -arm},      {kLeftForeArm, kForeArmBend * weight},
        {kRightArm, arm},      {kRightForeArm, kForeArmBend * weight},
    };
    for (const Limb& limb : limbs) {
        // The bone's matrix in the object's space turned about the axis (its parent's turn is in it already: the parent was set
        // first), set as a local against its parent's matrix (read back from the owner and the local)
        Gear::Mat4 owner;
        Gear::Mat4 local;
        ai.SKL_OwnerGet(skeleton_, limb.bone, &owner);
        ai.SKL_LocalGet(skeleton_, limb.bone, &local);
        const Gear::Mat4 parent = mulRows(inverseRows(local), owner);  // owner = local x parent
        turnAxes(owner, axis, limb.angle);
        const Gear::Mat4 localPose = mulRows(owner, inverseRows(parent));
        ai.SKL_LocalSet(skeleton_, limb.bone, &localPose);
    }
}

}  // namespace Rabbids
