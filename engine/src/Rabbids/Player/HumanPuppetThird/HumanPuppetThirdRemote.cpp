// A remote player's body in a co-op session: a walk, and its head and upper spine following the look its owner sends. Ours: the original's
// third-person survivor turns them only through the aiming IK (HumanPuppetThird::aimingIk, 0x1007FBA0's flag-0x20 branch), which
// turns the spine by curves authored for aiming a weapon and reaches the hands for its props: for a body with none of that it
// leaned the torso back when its owner looked up. This puts the pitch where a look belongs, on the head and the neck, with a small
// share on the upper spine, and the yaw the same way, each bone within its own limit (docs/after-finishing/coop.md 12.12).
// The body's own turn is the original's (movementStep, 0x1007F490: the body turns after the look is 0.8 rad off).
//
// The walk and the run (remoteStride) are ours [I]: the data has no locomotion for the survivor's body (docs/after-finishing/coop.md
// 12.13, 12.16, T515). A gait cycle by the body's speed (the original's walk is 3 m/s, its run 4.9: docs/player.md, Locomotion), the
// feet planted in the world through each stance (a two-bone IK puts each foot on its plant and over the swing's arc), the hips
// bobbing and swaying, the torso leaning forward with the speed and turning against the hips, the arms swinging against the legs
// (not with a weapon in the hands: then they are the weapon kit's), and a footstep sound as each foot lands.
#include <algorithm>
#include <cmath>

#include "Gear/Logging/Trace.h"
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

constexpr u32 kHips = 0xDED10611;
constexpr u32 kSpine = 0x530EC1CB;
constexpr u32 kLeftFoot = 0x58988870;
constexpr u32 kRightFoot = 0x9B14362C;

// The speeds of the original's survivor (docs/player.md: NORMAL 3.0, RUN 4.9 m/s; aimed 2.0, crouched 1.5). A walker of this leg (0.85 m)
// breaks into a run at a Froude number of a half (v = sqrt(g L / 2), about 2.0 m/s) [I]: the gait is a walk up to kWalkMost, a run (the
// normal speed's jog, the run's run) from kRunFrom, and a blend between
constexpr f32 kWalkMost = 2.1f;
constexpr f32 kRunFrom = 2.6f;
constexpr f32 kMovingSpeed = 0.15f;  // m/s: below it the body stands; it is at full gait by kMovingFull
constexpr f32 kMovingFull = 0.5f;
constexpr f32 kBlendRate = 8.0f;  // per second: the gait's weight going to its target
constexpr f32 kDirectionRate = 10.0f;  // per second: the way of the gait following the way the body moves
constexpr f32 kRunRate = 4.0f;  // per second: the walk and the run's blend

// The step's length by the speed, the norms of human gait [I]: a walk's 0.35 + 0.30 v m (0.77 m at 1.4 m/s, about 120 steps a minute),
// a run's 0.35 + 0.265 v (1.15 m at 3 m/s, 1.65 m at 4.9: 157 and 178 steps a minute)
constexpr f32 kStepWalkBase = 0.35f;
constexpr f32 kStepWalkPerSpeed = 0.30f;
constexpr f32 kStepRunBase = 0.35f;
constexpr f32 kStepRunPerSpeed = 0.265f;
// A foot lands this far ahead of the hip and leaves at most this far behind it (with the heel up): the stance's way under the body is the
// two together, so the hips drop only what the front leg needs (a walker's knee is near straight at the heel's strike and bent 15 to 20
// degrees under the body, not bent the whole stance)
constexpr f32 kFrontWalk = 0.32f;
constexpr f32 kFrontRun = 0.28f;
constexpr f32 kRearMost = 0.50f;
constexpr f32 kDutyWalk = 0.62f;  // the share of the cycle a foot is on the ground: less as the speed grows
constexpr f32 kDutyWalkFast = 0.58f;
constexpr f32 kContactRun = 0.30f;  // s: a running foot's time on the ground at 3 m/s, and what each m/s takes off it
constexpr f32 kContactRunPerSpeed = 0.04f;
constexpr f32 kHeelRiseWalk =
    0.08f;  // m: the heel's rise at the push-off (the ankle goes up as the foot rolls onto its toes)
constexpr f32 kHeelRiseRun = 0.12f;
constexpr f32 kStepLiftBase = 0.06f;  // m: how high a swinging foot goes, and what each m/s adds; the run's knee lift
constexpr f32 kStepLiftPerSpeed = 0.035f;
constexpr f32 kStepLiftRun = 0.22f;
constexpr f32 kFootNarrow = 0.50f;  // the gait's feet's lateral place against the idle's
constexpr f32 kSwingCross = 0.04f;  // m: how far a swinging foot crosses toward the middle line
constexpr f32 kHipDropExtra = 0.01f;  // m: the hips' drop past what the front leg needs
constexpr f32 kBobWalk =
    0.04f;  // m: a walker's hips rise over the stance leg (an inverted pendulum, highest under the body)
constexpr f32 kBobRun = 0.045f;  // m: a runner's sink at mid-stance (a spring, lowest under the body)
constexpr f32 kSwayWalk = 0.02f;  // m: the hips' shift toward the stance leg
constexpr f32 kPelvisYaw = 0.08f;  // rad: the hips turn toward the forward leg, the spine against them
constexpr f32 kSpineAgainst = 0.10f;
constexpr f32 kLeanBase = 0.02f;  // rad: the torso's forward lean, and what each m/s adds
constexpr f32 kLeanPerSpeed = 0.045f;
constexpr f32 kArmSwingBase = 0.30f;  // rad: the upper arms' swing against the legs, and what each m/s adds
constexpr f32 kArmSwingPerSpeed = 0.07f;
constexpr f32 kForeArmWalk = 0.30f;  // rad: the forearms' bend forward; the run's
constexpr f32 kForeArmRun = 1.1f;
constexpr f32 kHeelStrike =
    0.30f;  // rad: the toe up at the heel's strike, down at the push-off, down in the swing and up to land
constexpr f32 kPushOff = -0.55f;
constexpr f32 kFootstepFoleyLead =
    0.05f;  // s: the foley comes before the step (the original's FolleyDelay, docs/player.md)
constexpr f32 kStepSoundSpeedMin = 0.4f;  // m/s: below it the original plays no steps

// The crouch (a crouch area's; docs/player.md, Crouch): the owner's first person drops its hips (and its eye) 0.80143 m, the Down hips
// curve's end, over half a second, and rises by the Up one. The data has no crouch for this body (the third person's kit has the crouch
// grabs' deaths and crunches only): [I] (ours, T546) it squats by that share, its hips at 0.5 m over the floor (from the idle's 0.95), a
// little behind the feet, and the torso bent forward 0.6 rad, so its head comes near the owner's crouched eye (0.80 m) and under the
// crouch areas' ceilings (1.21 m in the Safe House's subway); the knees bend forward over the planted feet (the legs' solve)
constexpr f32 kCrouchDropFull = 0.80143f;  // m: the owner's Down hips curve at its end
constexpr f32 kCrouchHipsHeight = 0.50f;  // m over the object's floor
constexpr f32 kCrouchHipsBack = 0.12f;  // m behind
constexpr f32 kCrouchLean = 0.60f;  // rad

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
    aimYawWanted_ = yawWanted;
    aimPitchWanted_ = pitchWanted;

    const f32 follow = std::min(1.0f, dt * kLookFollowRate);
    if (remoteOwnClip_) {
        // The clip is the game's own (the scanner's): the game's own aiming IK turns the spine and the head (objectPassEnd); the look is only measured
        for (int i = 0; i < 3; i++) {
            lookYaw_[i] -= lookYaw_[i] * follow;
            lookPitch_[i] -= lookPitch_[i] * follow;
        }

        return;
    }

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

namespace {

using Vec = Gear::Vec3;

Vec vSub(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec vAdd(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec vMul(const Vec& a, f32 k) { return {a.x * k, a.y * k, a.z * k}; }
f32 vDot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec vCross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
f32 vLen(const Vec& a) { return std::sqrt(vDot(a, a)); }
Vec vUnit(const Vec& a, const Vec& fallback) {
    const f32 l = vLen(a);
    return l > 1e-6f ? vMul(a, 1.0f / l) : fallback;
}
f32 smoothStep(f32 t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
Vec matPos(const Gear::Mat4& m) { return {m.m[12], m.m[13], m.m[14]}; }
void matPosSet(Gear::Mat4& m, const Vec& p) { m.m[12] = p.x, m.m[13] = p.y, m.m[14] = p.z; }

// The turn that takes the direction `from` to `to`, applied to a bone's axes (its position kept)
void aimTurn(Gear::Mat4& bone, const Vec& from, const Vec& to) {
    const Vec axis = vCross(from, to);
    const f32 sine = vLen(axis);
    if (sine < 1e-6f) return;

    turnAxes(bone, vMul(axis, 1.0f / sine), std::atan2(sine, std::clamp(vDot(from, to), -1.0f, 1.0f)));
}

// A two-bone limb (the thigh and the shin, the arm and the forearm) put on a goal in the object's space with its joint toward `pole`: the
// upper bone turned to the joint's place, the lower bone to the goal, from the pose as it stands (the lengths are the skeleton's)
void limbSolve(const ai::AIFunctionTable& ai, MDF* skeleton, u32 upperBone, u32 lowerBone, u32 endBone, const Vec& goal,
               const Vec& pole) {
    Gear::Mat4 upper;
    Gear::Mat4 lower;
    Gear::Mat4 end;
    ai.SKL_OwnerGet(skeleton, upperBone, &upper);
    ai.SKL_OwnerGet(skeleton, lowerBone, &lower);
    ai.SKL_OwnerGet(skeleton, endBone, &end);

    const Vec root = matPos(upper);
    const f32 first = vLen(vSub(matPos(lower), root));
    const f32 second = vLen(vSub(matPos(end), matPos(lower)));
    const Vec direction = vUnit(vSub(goal, root), Vec{0.0f, 0.0f, -1.0f});
    const f32 distance =
        std::clamp(vLen(vSub(goal, root)), std::fabs(first - second) + 0.01f, (first + second) * 0.995f);
    const Vec reached = vAdd(root, vMul(direction, distance));
    const f32 cosine =
        std::clamp((first * first + distance * distance - second * second) / (2.0f * first * distance), -1.0f, 1.0f);
    const f32 sine = std::sqrt(1.0f - cosine * cosine);
    const Vec bend = vUnit(vSub(pole, vMul(direction, vDot(pole, direction))), Vec{0.0f, 1.0f, 0.0f});
    const Vec jointGoal = vAdd(root, vAdd(vMul(direction, first * cosine), vMul(bend, first * sine)));

    aimTurn(upper, vUnit(vSub(matPos(lower), root), direction), vUnit(vSub(jointGoal, root), direction));
    ai.SKL_OwnerSet(skeleton, upperBone, &upper);

    ai.SKL_OwnerGet(skeleton, lowerBone, &lower);
    ai.SKL_OwnerGet(skeleton, endBone, &end);
    aimTurn(lower, vUnit(vSub(matPos(end), matPos(lower)), direction), vUnit(vSub(reached, matPos(lower)), direction));
    ai.SKL_OwnerSet(skeleton, lowerBone, &lower);
}

constexpr u32 kMaskedBones[12] = {kHips,      kSpine,      kSpine1,  kSpine2,   kNeck,     kHead,
                                  kLeftUpLeg, kRightUpLeg, kLeftLeg, kRightLeg, kLeftFoot, kRightFoot};
constexpr u32 kFaceBones[33] = {0x864EE6AB, 0x4E1F6AB1, 0x39B92201, 0x2E6A5C4B, 0x92A12444, 0x143556EA, 0xF6BB36C7,
                                0xA58F0410, 0x231B76BE, 0xE847A51B, 0xF54295A3, 0xDD31220A, 0xEDD5235B, 0x59F084A3,
                                0xF87F3B1F, 0x5A9325B9, 0xDC075717, 0xD9647D62, 0xB8B91BAD, 0x1D71BE2F, 0x9BE5CC81,
                                0x2DFB118A, 0x2A5F9E7B, 0xACCBECD5, 0x67973F70, 0x7A920FC8, 0x06710547, 0xE5635E51,
                                0xECF4107F, 0x77AFA174, 0x8EC8C804, 0x085CBAAA, 0x836CC393};
constexpr u32 kHands[2] = {0xB675F36C, 0x75F94D30};
constexpr u32 kShoulderBones[2] = {0xF60647E5, 0x2D4660A8};  // the clavicles (HumanPuppetThirdIK.cpp's kShoulder)
constexpr f32 kArmsAimRate = 8.0f;  // per second: the arms toward the whole look when the weapon is raised
// The aim's pitch past the spine's share, shared out on the arms as a body's is ([I], a human's ranges): the clavicles' share and range,
// the upper arms' range at their joints past the clip's own (level ahead: 90 degrees of elevation, so 150 at most up)
constexpr f32 kClaviclePitchShare = 0.25f;
constexpr f32 kClaviclePitchUpMost = 20.0f * kDegrees;
constexpr f32 kClaviclePitchDownMost = 10.0f * kDegrees;
constexpr f32 kArmPitchUpMost = 60.0f * kDegrees;
constexpr f32 kArmPitchDownMost = 70.0f * kDegrees;
// Aimed, the clavicles' frame leans forward about the chest by this much (the clip's chest, the first person's, holds them some 20 cm
// behind the feet: the user found the shoulders too far back) and the upper arms turn back by as much, so the weapon stays on the look.
// [I] (ours, coop.md 12.23)
constexpr f32 kAimShoulderLean = 30.0f * kDegrees;
// Two hands on the weapon: the left hand held where the clip has it against the right (the weapon's), its arm solved to it, as the game's
// own aiming IK keeps each hand in its prop's frame (0x1007F890, HumanPuppetThirdIK.cpp); a clip whose hands are further apart than
// this holds the weapon in one hand ([I], ours, coop.md 12.46)
constexpr f32 kTwoHandsApartMost = 0.35f;  // m
// The bat's raised shoulders (the user's ask, ours, coop.md 12.46, 12.48): the clavicles up by this much, eased in and out at the rate;
// and down a little while a weapon is aimed (the user's ask, 12.48)
constexpr f32 kBatShoulderRaise = 0.035f;  // m
constexpr f32 kAimShoulderDrop = 0.015f;  // m, at the full aim (armsAim_)
constexpr f32 kShoulderRaiseRate = 6.0f;  // per second
// A melee weapon readied (the aim held with it: the user's ask, coop.md 12.59): no aim's drop, and up by this much more
constexpr f32 kMeleeReadyShoulderRaise = 0.01f;  // m
constexpr u32 kArmBones[8] = {0xF60647E5,   0x2D4660A8,    kLeftArm,   kRightArm,
                              kLeftForeArm, kRightForeArm, 0xB675F36C, 0x75F94D30};
// A bare shove's arms (ours, [I]): both hands at the chest, thrust ahead along the look and drawn back (the clip's own arms spin on this
// body: they are the first person's)
constexpr f32 kShoveGuardReach = 0.20f;  // m ahead of the chest
constexpr f32 kShoveThrust = 0.38f;
constexpr f32 kShoveSide = 0.13f;
constexpr f32 kShoveDrop = 0.05f;  // m under the chest bone
constexpr f32 kShoveThrustStart = 0.10f;  // s
constexpr f32 kShoveThrustTime = 0.15f;
constexpr f32 kShoveHold = 0.37f;
constexpr f32 kShoveReturnTime = 0.35f;
constexpr u32 kForeArms[2] = {kLeftForeArm, kRightForeArm};
constexpr u32 kUpperArms[2] = {kLeftArm, kRightArm};
constexpr f32 kStandingAction = 283;
constexpr i32 kActionPush =
    46;  // the arms' shove (Weapon_Pickaxe_Push), crouched 212: the first person's clips (PlayerShooting.cpp)
constexpr i32 kActionPushCrouched = 212;

}  // namespace

namespace {

// The largest difference of an element of a face bone's local from the idle's
f32 faceOffIdle(const ai::AIFunctionTable& ai, MDF* skeleton, const Gear::Mat4* idle) {
    f32 largest = 0.0f;
    for (int i = 0; i < 33; i++) {
        Gear::Mat4 now;
        ai.SKL_LocalGet(skeleton, kFaceBones[i], &now);
        for (int element = 0; element < 16; element++)
            largest = std::max(largest, std::fabs(now.m[element] - idle[i].m[element]));
    }

    return largest;
}

}  // namespace

void HumanPuppetThird::remoteArmsBegin() {
    if (!skeleton_) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // The standing idle's locals, kept once while it plays (the animation has just posed the body)
    if (!idleKnown_ && actions_.action() == i32(kStandingAction)) {
        for (int i = 0; i < kMaskedBoneCount; i++) ai.SKL_LocalGet(skeleton_, kMaskedBones[i], &idleLocal_[i]);
        for (int i = 0; i < 8; i++) ai.SKL_LocalGet(skeleton_, kArmBones[i], &idleArm_[i]);
        for (int i = 0; i < kFaceBoneCount; i++) ai.SKL_LocalGet(skeleton_, kFaceBones[i], &idleFace_[i]);
        idleKnown_ = true;
    }

    if (!remoteMasked_ || !idleKnown_) return;

    // The clip's chest, whose orientation the arms keep (remoteArmsEnd)
    ai.SKL_OwnerGet(skeleton_, kSpine2, &chestInClip_);

    // The rest of the body is the idle's as it plays (the order is the skeleton's: a bone then what hangs on it), the face too: the idle's
    // clip (283) sampled at its own clock, which runs and loops while a weapon's clip has the arms (a snapshot of one frame stood the body
    // still); the snapshot only where the kit gives no sample
    // (the idle's items: a short lead-in and the loop; the longest is the loop)
    MDF* kit = actions_.kit();
    f32 idleLength = 0.0f;
    i32 idleItem = 0;
    const i64 idleItems = kit ? ai.ACT_ActionItemsNbGet(kit, i32(kStandingAction)) : 0;
    for (i32 item = 0; item < i32(idleItems); item++) {
        const f32 length = ai.ACT_ActionDurationGet(kit, i32(kStandingAction), item);
        if (length > idleLength) {
            idleLength = length;
            idleItem = item;
        }
    }
    idleSpan_ = idleLength;
    if (idleLength > 0.0f) {
        idleClock_ += ai.TIME_GetDT() * kRemoteIdleSpeed;
        idleClock_ = std::fmod(idleClock_, idleLength);
    }
    auto idleSample = [&](u32 bone, const Gear::Mat4& snapshot) {
        Gear::Mat4 local = snapshot;
        if (idleLength > 0.0f &&
            ai.ACT_ActionItemBonePosGet(kit, i32(kStandingAction), idleItem, idleClock_, bone, &local) == 0)
            local = snapshot;
        return local;
    };
    for (int i = 0; i < kMaskedBoneCount; i++) {
        const Gear::Mat4 local = idleSample(kMaskedBones[i], idleLocal_[i]);
        ai.SKL_LocalSet(skeleton_, kMaskedBones[i], &local);
    }
    faceClipMoved_ = faceOffIdle(ai, skeleton_, idleFace_);
    for (int i = 0; i < kFaceBoneCount; i++) {
        idleFaceNow_[i] = idleSample(kFaceBones[i], idleFace_[i]);
        ai.SKL_LocalSet(skeleton_, kFaceBones[i], &idleFaceNow_[i]);
    }
    // A bare shove's arms are not the clip's
    if (strideArmsFree_ && (actions_.action() == kActionPush || actions_.action() == kActionPushCrouched))
        for (int i = 0; i < 8; i++) ai.SKL_LocalSet(skeleton_, kArmBones[i], &idleArm_[i]);
}

void HumanPuppetThird::remoteShoveArms(f32 dt) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    shoveTime_ += dt;
    const f32 phase = smoothStep((shoveTime_ - kShoveThrustStart) / kShoveThrustTime) -
                      smoothStep((shoveTime_ - kShoveHold) / kShoveReturnTime);
    const f32 reach = kShoveGuardReach + kShoveThrust * phase;

    Gear::Mat4 chest;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &chest);
    const f32 yaw = aimYawWanted_;
    const f32 pitch = aimPitchWanted_;
    const Vec forward{-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
    const Vec right{std::cos(yaw), std::sin(yaw), 0.0f};
    for (int i = 0; i < 2; i++) {
        const f32 outward = i == 0 ? -1.0f : 1.0f;
        Vec goal = vAdd(matPos(chest), vMul(forward, reach));
        goal = vAdd(goal, vMul(right, outward * kShoveSide));
        goal.z -= kShoveDrop;
        limbSolve(ai, skeleton_, kUpperArms[i], kForeArms[i], kHands[i], goal, Vec{outward * 0.5f, -0.2f, -1.0f});
    }
}

void HumanPuppetThird::remoteShoveTrace() const {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // For the shove's check (tools/check_coop_world.py): the body's hips, head and hands against its place while it shoves
    Gear::Mat4 hips;
    Gear::Mat4 head;
    Gear::Mat4 right;
    Gear::Mat4 left;
    ai.SKL_OwnerGet(skeleton_, kHips, &hips);
    ai.SKL_OwnerGet(skeleton_, kHead, &head);
    ai.SKL_OwnerGet(skeleton_, kHands[1], &right);
    ai.SKL_OwnerGet(skeleton_, kHands[0], &left);
    Gear::trace(Gear::Channel::Coop, "coop body shove hips=%.2f head=%.2f right=%.2f,%.2f,%.2f left=%.2f,%.2f,%.2f\n",
                double(hips.m[14]), double(head.m[14]), double(right.m[12]), double(right.m[13]), double(right.m[14]),
                double(left.m[12]), double(left.m[13]), double(left.m[14]));
}

void HumanPuppetThird::remoteArmsEnd() {
    const bool shoving = actions_.action() == kActionPush || actions_.action() == kActionPushCrouched;
    if (!shoving || !strideArmsFree_) shoveTime_ = 0.0f;
    if (!skeleton_ || !remoteMasked_ || !idleKnown_) return;
    faceKept_ = faceOffIdle(*g_AIFunctionTable, skeleton_, idleFaceNow_);  // (against this frame's idle)

    if (shoving && strideArmsFree_) {
        remoteShoveArms(g_AIFunctionTable->TIME_GetDT());
        remoteShoveTrace();

        return;
    }

    // A weapon's clip: its arm bones are the body's as they are, but the shoulders (and all that hangs on them) take the clip's chest's
    // orientation, not the idle's: the first person's clips bend the chest so that the arms point ahead of the camera, and on the upright
    // idle chest they pointed at the ground. That chest is turned by the look (the spine's share of it while the weapon is held, all of
    // it while it is aimed). The pitch past the spine's share is not turned about the chest (that swung the clavicles back into the
    // head and the arms behind it when the owner looked up): it is shared out as a body's is, the clavicles a quarter of it (at most
    // 20 degrees up and 10 down), the upper arms the rest at their own joints (at most 60 up and 70 down past the clip's own, which
    // holds them level ahead: 150 degrees of elevation at most), each turned where it stands, so the shoulders stay on the body. The
    // elbows and the hands are the clip's (no reach is solved, nothing to flip or stretch)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // (the clip's left hand against its right, before the turns below)
    Gear::Mat4 clipRight;
    Gear::Mat4 clipLeft;
    ai.SKL_OwnerGet(skeleton_, kHands[1], &clipRight);
    ai.SKL_OwnerGet(skeleton_, kHands[0], &clipLeft);
    const bool twoHands = vLen(vSub(matPos(clipLeft), matPos(clipRight))) < kTwoHandsApartMost;
    const Gear::Mat4 leftInRight = mulRows(clipLeft, inverseRows(clipRight));

    armsAim_ += (armsAimWanted_ - armsAim_) * std::min(1.0f, kArmsAimRate * ai.TIME_GetDT());
    const f32 yaw = lookYaw_[0] + (aimYawWanted_ - lookYaw_[0]) * armsAim_;
    const f32 pitchPast = (aimPitchWanted_ - lookPitch_[0]) * armsAim_;
    const f32 claviclePitch =
        std::clamp(pitchPast * kClaviclePitchShare, -kClaviclePitchDownMost, kClaviclePitchUpMost);
    const f32 lean = kAimShoulderLean * armsAim_;
    const f32 armPitch = std::clamp(pitchPast - claviclePitch, -kArmPitchDownMost, kArmPitchUpMost) + lean;
    const Gear::Vec3 right{std::cos(yaw), std::sin(yaw), 0.0f};
    Gear::Mat4 chestNow;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &chestNow);
    Gear::Mat4 chest = chestInClip_;
    turnAxes(chest, {0.0f, 0.0f, 1.0f}, yaw);
    turnAxes(chest, right, lookPitch_[0] - lean);
    matPosSet(chest, matPos(chestNow));
    for (int i = 0; i < 2; i++) {
        Gear::Mat4 local;
        ai.SKL_LocalGet(skeleton_, kShoulderBones[i], &local);
        Gear::Mat4 clavicle = mulRows(local, chest);
        turnAxes(clavicle, right, claviclePitch);
        ai.SKL_OwnerSet(skeleton_, kShoulderBones[i], &clavicle);
        Gear::Mat4 arm;
        ai.SKL_OwnerGet(skeleton_, kUpperArms[i], &arm);
        turnAxes(arm, right, armPitch);
        ai.SKL_OwnerSet(skeleton_, kUpperArms[i], &arm);
    }

    // Each shoulder turned at its own joint moves the hands apart (the clip's shoulders are not side by side): the left hand back on the
    // weapon, its elbow on the side it bends to
    if (twoHands) {
        Gear::Mat4 rightHand;
        ai.SKL_OwnerGet(skeleton_, kHands[1], &rightHand);
        const Gear::Mat4 leftGoal = mulRows(leftInRight, rightHand);
        Gear::Mat4 upper;
        Gear::Mat4 elbow;
        ai.SKL_OwnerGet(skeleton_, kUpperArms[0], &upper);
        ai.SKL_OwnerGet(skeleton_, kForeArms[0], &elbow);
        limbSolve(ai, skeleton_, kUpperArms[0], kForeArms[0], kHands[0], matPos(leftGoal),
                  vSub(matPos(elbow), matPos(upper)));
        ai.SKL_OwnerSet(skeleton_, kHands[0], &leftGoal);
    }
}

void HumanPuppetThird::remoteShouldersRaise(f32 dt) {
    shouldersRaise_ += (shouldersRaiseWanted_ - shouldersRaise_) * std::min(1.0f, kShoulderRaiseRate * dt);
    meleeReady_ += (meleeReadyWanted_ - meleeReady_) * std::min(1.0f, kShoulderRaiseRate * dt);
    const f32 aimed = remoteMasked_ ? armsAim_ : 0.0f;  // (the arms' aim, eased: remoteArmsEnd)
    const f32 up = kBatShoulderRaise * shouldersRaise_ - kAimShoulderDrop * aimed * (1.0f - meleeReady_) +
                   (kAimShoulderDrop * aimed + kMeleeReadyShoulderRaise) * meleeReady_;
    if (!skeleton_ || std::fabs(up) < 1e-5f) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (u32 bone : kShoulderBones) {
        Gear::Mat4 clavicle;
        ai.SKL_OwnerGet(skeleton_, bone, &clavicle);
        clavicle.m[14] += up;
        ai.SKL_OwnerSet(skeleton_, bone, &clavicle);
    }
}

f32 HumanPuppetThird::crouchShare() const { return std::clamp(crouchDrop_ / kCrouchDropFull, 0.0f, 1.0f); }

void HumanPuppetThird::remoteGroundFit() {
    if (!skeleton_) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 left, right, hips;
    ai.SKL_OwnerGet(skeleton_, kLeftFoot, &left);
    ai.SKL_OwnerGet(skeleton_, kRightFoot, &right);
    const f32 lowest = std::min(matPos(left).z, matPos(right).z);
    ai.SKL_OwnerGet(skeleton_, kHips, &hips);
    matPosSet(hips, vAdd(matPos(hips), Vec{0.0f, 0.0f, -lowest}));
    ai.SKL_OwnerSet(skeleton_, kHips, &hips);
}

void HumanPuppetThird::remoteStride(f32 dt) {
    if (!skeleton_ || dt <= 0.0f) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The way the body moves in its own space, kept while it stands still (so a stop doesn't turn the gait about another axis)
    const f32 speed = std::sqrt(strideVelocity_.x * strideVelocity_.x + strideVelocity_.y * strideVelocity_.y);
    strideSpeed_ = speed;
    if (speed > kMovingSpeed) {
        Gear::Vec3 way{strideVelocity_.x / speed, strideVelocity_.y / speed, 0.0f};
        Gear::Vec3 local{};
        ai.OBJ_VecGlobalToLocal(object, &way, &local);
        const f32 length2 = std::sqrt(local.x * local.x + local.y * local.y);
        if (length2 > 1e-4f) {
            const Gear::Vec3 target{local.x / length2, local.y / length2, 0.0f};
            const f32 follow = std::min(1.0f, dt * kDirectionRate);
            Gear::Vec3 next{strideWay_.x + (target.x - strideWay_.x) * follow,
                            strideWay_.y + (target.y - strideWay_.y) * follow, 0.0f};
            const f32 nextLength = std::sqrt(next.x * next.x + next.y * next.y);
            strideWay_ = nextLength > 1e-4f ? Gear::Vec3{next.x / nextLength, next.y / nextLength, 0.0f} : target;
        }
    }

    const f32 moving = std::clamp((speed - kMovingSpeed) / (kMovingFull - kMovingSpeed), 0.0f, 1.0f);
    strideBlend_ += (moving - strideBlend_) * std::min(1.0f, dt * kBlendRate);
    const f32 crouch = crouchShare();
    if (strideBlend_ < 1e-3f) {
        strideBlend_ = 0.0f;
        stridePhase_ = 0.0f;
        for (StrideFoot& foot : strideFoot_) foot = StrideFoot{};
        if (crouch <= 0.0f)
            return;  // (crouched, the legs are solved standing still too: the feet where the idle has them)
    }

    // Walk or run, and the gait's numbers by the speed: the step's length gives the cycle (two steps), the stance's way under the body is
    // where the foot lands ahead of the hip to where it leaves behind it, and its share of the cycle follows (the body covers that way
    // while the foot is down)
    const f32 runTarget = std::clamp((speed - kWalkMost) / (kRunFrom - kWalkMost), 0.0f, 1.0f);
    strideRun_ += (runTarget - strideRun_) * std::min(1.0f, dt * kRunRate);
    const f32 safeSpeed = std::max(speed, kMovingSpeed);
    const f32 dutyWalk = kDutyWalk + (kDutyWalkFast - kDutyWalk) * std::min(speed / kWalkMost, 1.0f);
    const f32 stepWalk = kStepWalkBase + kStepWalkPerSpeed * speed;
    const f32 stanceWalk = std::min(2.0f * dutyWalk * stepWalk, kFrontWalk + kRearMost);
    const f32 cycleWalk = stanceWalk / (dutyWalk * safeSpeed);
    const f32 frontWalk = std::min(kFrontWalk, 0.5f * stanceWalk);
    const f32 stepRun = kStepRunBase + kStepRunPerSpeed * speed;
    const f32 cycleRun = 2.0f * stepRun / safeSpeed;
    const f32 contact = std::clamp(kContactRun - kContactRunPerSpeed * (speed - 3.0f), 0.18f, 0.34f);
    const f32 stanceRun = std::min(safeSpeed * contact, kFrontRun + kRearMost);
    const f32 dutyRun = std::clamp(stanceRun / (safeSpeed * cycleRun), 0.2f, 0.5f);
    const f32 run = strideRun_;
    const f32 front = frontWalk + (kFrontRun - frontWalk) * run;
    const f32 duty = dutyWalk + (dutyRun - dutyWalk) * run;
    const f32 cycleSeconds = cycleWalk + (cycleRun - cycleWalk) * run;
    const f32 heelRise = kHeelRiseWalk + (kHeelRiseRun - kHeelRiseWalk) * run;
    stridePhase_ += dt / cycleSeconds;
    stridePhase_ -= std::floor(stridePhase_);
    const f32 phase = stridePhase_;

    // The body's frame in the world (its object's rows: right, sight, up, position) to take a point to its space and back
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);
    const Vec right{objectMatrix.m[0], objectMatrix.m[1], objectMatrix.m[2]};
    const Vec forward{objectMatrix.m[4], objectMatrix.m[5], objectMatrix.m[6]};
    const Vec up{objectMatrix.m[8], objectMatrix.m[9], objectMatrix.m[10]};
    const Vec origin = matPos(objectMatrix);
    auto toLocal = [&](const Vec& world) {
        const Vec d = vSub(world, origin);
        return Vec{vDot(d, right), vDot(d, forward), vDot(d, up)};
    };
    auto toWorld = [&](const Vec& local) {
        return vAdd(origin, vAdd(vAdd(vMul(right, local.x), vMul(forward, local.y)), vMul(up, local.z)));
    };

    const Vec way{strideWay_.x, strideWay_.y, 0.0f};  // forward of the gait, in the object's space
    const Vec lateral{strideWay_.y, -strideWay_.x, 0.0f};  // its right
    const Vec velocityWorld{strideVelocity_.x, strideVelocity_.y, strideVelocity_.z};

    // The animation's pose as it stands (the idle: the feet flat on the floor under the hips), in the object's space
    struct Pose {
        Gear::Mat4 hips, upLeg[2], leg[2], foot[2];
    } idle;
    const u32 upLegs[2] = {kLeftUpLeg, kRightUpLeg};
    const u32 legs[2] = {kLeftLeg, kRightLeg};
    const u32 feet[2] = {kLeftFoot, kRightFoot};
    ai.SKL_OwnerGet(skeleton_, kHips, &idle.hips);
    for (int i = 0; i < 2; i++) {
        ai.SKL_OwnerGet(skeleton_, upLegs[i], &idle.upLeg[i]);
        ai.SKL_OwnerGet(skeleton_, legs[i], &idle.leg[i]);
        ai.SKL_OwnerGet(skeleton_, feet[i], &idle.foot[i]);
    }

    const f32 footHeight = std::max(0.0f, matPos(idle.foot[0]).z);
    const f32 legMost =
        vLen(vSub(matPos(idle.leg[0]), matPos(idle.upLeg[0]))) + vLen(vSub(matPos(idle.foot[0]), matPos(idle.leg[0])));

    // The hips: down far enough for the front leg's reach, bobbing (walking highest as a foot passes under them, running lowest) and swaying toward the stance leg and
    // turning toward the forward one; the torso leaning forward and turning against the hips
    const f32 weight = strideBlend_;
    const f32 drop = (legMost - std::sqrt(std::max(legMost * legMost - front * front, 0.0f)) + kHipDropExtra) * weight;
    // (up over the stance leg walking, down on it running: the walk's and the run's bobs blended)
    const f32 bobAmplitude = kBobWalk * (1.0f - run) - kBobRun * run;
    const f32 twoPi = 6.2831853f;
    // (a game-own clip's hips are its own but for the drop the legs' reach needs: the pad, hung on a bone of its own, stays in the hands)
    const f32 own = remoteOwnClip_ ? 0.0f : 1.0f;
    const f32 bob = own * bobAmplitude * 0.5f * (1.0f + std::cos(2.0f * twoPi * (phase - duty * 0.5f))) * weight;
    const f32 sway = -own * kSwayWalk * std::cos(twoPi * (phase - duty * 0.5f)) * weight * (1.0f - strideRun_);
    const f32 speedScale = std::min(speed / 2.0f, 1.0f) * weight;
    const f32 pelvisYaw = -own * kPelvisYaw * std::cos(twoPi * phase) * speedScale;
    {
        Gear::Mat4 hips = idle.hips;
        const f32 squat = crouch * std::max(0.0f, matPos(idle.hips).z - kCrouchHipsHeight);
        matPosSet(hips, vAdd(matPos(hips),
                             Vec{lateral.x * sway, lateral.y * sway - crouch * kCrouchHipsBack, bob - drop - squat}));
        turnAxes(hips, {0.0f, 0.0f, 1.0f}, pelvisYaw);
        ai.SKL_OwnerSet(skeleton_, kHips, &hips);

        if (!remoteOwnClip_) {  // (a game-own clip's spine is its own)
            Gear::Mat4 spine;
            ai.SKL_OwnerGet(skeleton_, kSpine, &spine);
            turnAxes(spine, {0.0f, 0.0f, 1.0f}, -pelvisYaw * (kSpineAgainst / kPelvisYaw));
            turnAxes(spine, lateral, -(kLeanBase + kLeanPerSpeed * std::min(speed, 5.0f)) * weight);
            turnAxes(spine, {1.0f, 0.0f, 0.0f}, -kCrouchLean * crouch);
            ai.SKL_OwnerSet(skeleton_, kSpine, &spine);
        }
    }

    // The arms against the legs, from the animation's pose; with a weapon in the hands they are its kit's
    if (strideArmsFree_ && !remoteOwnClip_) {
        const f32 armSwing = (kArmSwingBase + kArmSwingPerSpeed * speed) * weight;
        const f32 foreArm = (kForeArmWalk + (kForeArmRun - kForeArmWalk) * strideRun_) * weight;
        const f32 swing = std::cos(twoPi * phase);
        struct Limb {
            u32 bone;
            f32 angle;
        };
        const Limb limbs[4] = {{kLeftArm, -armSwing * swing},
                               {kLeftForeArm, foreArm},
                               {kRightArm, armSwing * swing},
                               {kRightForeArm, foreArm}};
        for (const Limb& limb : limbs) {
            Gear::Mat4 bone;
            ai.SKL_OwnerGet(skeleton_, limb.bone, &bone);
            turnAxes(bone, lateral, limb.angle);
            ai.SKL_OwnerSet(skeleton_, limb.bone, &bone);
        }
    }

    // The legs: each foot on its plant through the stance (fixed in the world) and over an arc through the swing to the next one
    for (int i = 0; i < 2; i++) {
        StrideFoot& foot = strideFoot_[i];
        const f32 own = phase + 0.5f * f32(i);
        const f32 p = own - std::floor(own);
        const bool stance = p < duty;

        const Vec idleFoot = matPos(idle.foot[i]);
        // where it stands at rest, on the floor, the feet brought in toward the hips' width (a walker's feet fall under the hips, not
        // wider: the idle's stance is wider than a gait's)
        const Vec base{idleFoot.x * (1.0f - (1.0f - kFootNarrow) * weight), idleFoot.y, footHeight};
        const Vec landing = toWorld(vAdd(base, vMul(way, front)));

        if (!foot.planted) {
            foot.planted = true;
            foot.stance = stance;
            foot.plant = toWorld(base);
            foot.liftoff = foot.plant;
        }

        if (stance && !foot.stance) {  // lands: its plant is where the swing was going
            foot.stance = true;
            foot.plant = landing;
            foot.foleyDone = false;
            strideSteps_++;
            if (speed > kStepSoundSpeedMin) footstepPlay(remoteRunning_ ? 8 + i : i);
        } else if (!stance && foot.stance) {  // lifts (from its toes: the ankle up by the heel's rise)
            foot.stance = false;
            foot.liftoff = vAdd(foot.plant, vMul(up, heelRise));
            foot.foleyDone = false;
        }

        Vec target;
        f32 roll;
        if (foot.stance) {
            const f32 t = p / duty;  // 0 at the heel's strike, 1 at the toe's push-off
            target = foot.plant;
            roll = kHeelStrike * (1.0f - smoothStep(t / 0.25f)) + kPushOff * smoothStep((t - 0.6f) / 0.4f);
            // the heel comes up from 0.6 of the stance, the foot rolling onto its toes: the ankle rises (the toes stay where they stand)
            target = vAdd(target, vMul(up, heelRise * smoothStep((t - 0.6f) / 0.4f)));
        } else {
            const f32 q = (p - duty) / (1.0f - duty);
            const f32 remaining = (1.0f - q) * (1.0f - duty) * cycleSeconds;
            const Vec next = vAdd(landing, vMul(velocityWorld, remaining));
            target = vAdd(foot.liftoff, vMul(vSub(next, foot.liftoff), smoothStep(q)));
            const f32 lift = kStepLiftBase + kStepLiftPerSpeed * speed;
            const f32 lifted = lift + (kStepLiftRun - lift) * strideRun_;
            target = vAdd(target, vMul(up, lifted * std::sin(3.14159265f * q)));
            // the swing foot passes the other leg's side, over the middle line, not out to the side
            target = vAdd(target, vMul(right, (idleFoot.x > 0.0f ? -kSwingCross : kSwingCross) *
                                                  std::sin(3.14159265f * q) * weight));
            roll = kPushOff + (kHeelStrike - kPushOff) * smoothStep(q);

            // The foley comes before the step
            const f32 swingSeconds = (1.0f - duty) * cycleSeconds;
            if (!foot.foleyDone && q >= 1.0f - kFootstepFoleyLead / std::max(swingSeconds, 1e-3f)) {
                foot.foleyDone = true;
                if (speed > kStepSoundSpeedMin) footstepPlay(remoteRunning_ ? 10 + i : 6 + i);
            }
        }

        // Standing to walking and back: the foot goes from where the animation had it to where the gait puts it
        const Vec idleWorld = toWorld(idleFoot);
        target = vAdd(idleWorld, vMul(vSub(target, idleWorld), weight));
        foot.world = target;
        foot.roll = roll * weight;

        // The two-bone solve in the object's space: the knee toward the front
        limbSolve(ai, skeleton_, upLegs[i], legs[i], feet[i], toLocal(target), Vec{0.0f, 1.0f, 0.0f});
        Gear::Mat4 ankle;

        // The foot flat as the animation has it, turned about its axis across by the roll (toe up positive)
        ai.SKL_OwnerGet(skeleton_, feet[i], &ankle);
        Gear::Mat4 flat = idle.foot[i];
        turnAxes(flat, {1.0f, 0.0f, 0.0f}, foot.roll);
        matPosSet(flat, matPos(ankle));
        ai.SKL_OwnerSet(skeleton_, feet[i], &flat);
    }
}

}  // namespace Rabbids
