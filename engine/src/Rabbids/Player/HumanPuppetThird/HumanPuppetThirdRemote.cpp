// A remote player's body in a co-op session: its head and upper spine follow the look its owner sends. Ours: the original's
// third-person survivor turns them only through the aiming IK (HumanPuppetThird::aimingIk, 0x1007FBA0's flag-0x20 branch), which
// turns the spine by curves authored for aiming a weapon and reaches the hands for its props: for a body with none of that it
// leaned the torso back when its owner looked up. This puts the pitch where a look belongs, on the head and the neck, with a small
// share on the upper spine, and the yaw the same way, each bone within its own limit (docs/after-finishing/coop.md 12.12).
// The body's own turn is the original's (movementStep, 0x1007F490: the body turns after the look is 0.8 rad off).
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

}  // namespace Rabbids
