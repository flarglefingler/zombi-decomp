// Remote survivors use the scanner's spine and head IK while keeping their weapon clips.
// The body's own turn is the original's (movementStep, 0x1007F490: the body turns after the look is 0.8 rad off).
//
// The walk and the run (remoteStride) are ours [I]: the data has no locomotion for the survivor's body (docs/after-finishing/coop.md
// 12.13, 12.16, T515). A gait cycle by the body's speed (the original's walk is 3 m/s, its run 4.9: docs/player.md, Locomotion), the
// feet planted in the world through each stance (a two-bone IK puts each foot on its plant and over the swing's arc), the hips
// bobbing and swaying, the torso leaning forward with the speed and turning against the hips, the arms swinging against the legs
// (not with a weapon in the hands: then they are the weapon kit's), and a footstep sound as each foot lands.
#include <algorithm>
#include <cmath>

#include "Abi/Physics.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {

constexpr u32 kSpine1 = 0x8F39FA4E;
constexpr u32 kSpine2 = 0x1630ABF4;
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kHead = 0x07C159A2;

constexpr f32 kDegrees = 0.017453293f;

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

namespace {
constexpr f32 kKickRate = 23.0f;  // peak after 43 ms
constexpr f32 kMaxKick = 8.5f;  // degrees, including automatic bursts
}

void HumanPuppetThird::remoteShotKick(f32 degrees) {
    // An impulse on a critically damped spring. Limit stacked shots in a burst.
    recoilVelocity_ = std::min(kMaxKick * kKickRate * std::exp(1.0f),
                               std::max(0.0f, recoilVelocity_) + degrees * kKickRate * std::exp(1.0f));
}

void HumanPuppetThird::remoteRecoil(f32 dt) {
    if (remoteOwnClip_ || (recoilDegrees_ < 0.01f && recoilVelocity_ <= 0.0f)) {
        recoilDegrees_ = recoilVelocity_ = recoilTwist_ = 0.0f;
        return;
    }
    const f32 slope = recoilVelocity_ + kKickRate * recoilDegrees_;
    const f32 decay = std::exp(-kKickRate * dt);
    recoilDegrees_ = std::min(kMaxKick, (recoilDegrees_ + slope * dt) * decay);
    recoilVelocity_ = (recoilVelocity_ - kKickRate * slope * dt) * decay;
    if (recoilDegrees_ >= kMaxKick) recoilVelocity_ = 0.0f;

    // Move both solved grips with the chest. Let the firing shoulder give
    // slightly and keep the head steadier than the stock.
    const auto& ai = *g_AIFunctionTable;
    const Gear::Vec3 right{std::cos(aimYawWanted_), std::sin(aimYawWanted_), 0.0f};
    const f32 kick = recoilDegrees_ * kDegrees;
    // Keep the initial rise sharp. Let the firing shoulder follow through
    // a little longer, without accumulating extra rotation on every shot.
    recoilTwist_ += (kick - recoilTwist_) * (1.0f - std::exp(-dt / 0.045f));
    const f32 turn = 0.60f * kick + 0.22f * recoilTwist_;
    auto bend = [&](u32 bone, f32 pitch, f32 twist) {
        Gear::Mat4 m;
        ai.SKL_OwnerGet(skeleton_, bone, &m);
        turnAxes(m, right, pitch * kick);
        turnAxes(m, {0, 0, 1}, twist * turn);
        ai.SKL_OwnerSet(skeleton_, bone, &m);
    };
    // Let the right shoulder recoil farther than the support shoulder.
    // Counter most of that twist at the neck so the gaze stays on target.
    bend(kSpine, 0.45f, -0.35f);
    bend(kSpine1, 0.55f, -0.65f);
    bend(kNeck, -0.60f, 0.80f);
}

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

    if (!remoteOwnClip_) remoteLookPose(dt);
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

// Brace behind the weapon after the look solve. The arm solver uses this
// chest for the shoulder anchors but still aims both grips along the camera.
void HumanPuppetThird::remoteAimStance(f32 dt) {
    const bool gun = supportGrip_ == SupportGrip::Hold || supportGrip_ == SupportGrip::LongStock ||
                     supportGrip_ == SupportGrip::Pump || supportGrip_ == SupportGrip::DoubleBarrel;
    const bool aiming = gun && armsAimWanted_ > 0 && !remoteView_;
    const f32 duration = aiming ? 0.20f : 0.28f;
    aimStance_ = std::clamp(aimStance_ + (aiming ? dt : -dt) / duration, 0.0f, 1.0f);
    if (aimStance_ == 0) return;

    const f32 weight = smoothStep(aimStance_) * (1.0f - smoothStep(scopeBlend_));
    const f32 lean = 9.0f * kDegrees * weight * (1.0f - 0.4f * crouchShare());
    // Ease the twist when looking almost straight down so the support
    // shoulder doesn't swing past the grip.
    const f32 down = smoothStep((-aimPitchWanted_ / kDegrees - 48.0f) / 26.0f);
    const f32 twist = -(12.0f - 9.0f * down) * kDegrees * weight;
    // A small cant toward the stock keeps the brace visible head-on.
    const f32 cant = 2.0f * kDegrees * weight;
    const Vec right{std::cos(aimYawWanted_), std::sin(aimYawWanted_), 0};
    const Vec forward{-right.y, right.x, 0};
    const auto& ai = *g_AIFunctionTable;
    auto pose = [&](u32 bone, f32 pitch, f32 yaw, f32 roll) {
        Gear::Mat4 m;
        ai.SKL_OwnerGet(skeleton_, bone, &m);
        turnAxes(m, {0, 0, 1}, yaw);
        turnAxes(m, right, pitch);
        turnAxes(m, forward, roll);
        ai.SKL_OwnerSet(skeleton_, bone, &m);
    };
    pose(kSpine, -0.55f * lean, 0.4f * twist, 0);
    pose(kSpine1, -0.45f * lean, 0.6f * twist, cant);
    // Bring the cheek toward the sights, then raise the chin to keep looking forward.
    pose(kNeck, -4.5f * kDegrees * weight, -0.6f * twist, 2.0f * kDegrees * weight);
    pose(kHead, lean + 4.5f * kDegrees * weight, -0.4f * twist, 2.0f * kDegrees * weight);
}

void HumanPuppetThird::remoteArmsEnd() {
    const bool shoving = actions_.action() == kActionPush || actions_.action() == kActionPushCrouched;
    if (!shoving || !strideArmsFree_) shoveTime_ = 0.0f;
    if (!skeleton_ || !remoteMasked_ || !idleKnown_) {
        reloadTurn_ = {};
        reloadRelease_ = 0.0f;
        scopeBlend_ = stockBlend_ = reloadReach_ = mineGrip_ = 0.0f;
        aimStance_ = supportBlend_ = 0.0f;
        return;
    }
    faceKept_ = faceOffIdle(*g_AIFunctionTable, skeleton_, idleFaceNow_);  // (against this frame's idle)

    if (shoving && strideArmsFree_) {
        reloadTurn_ = {};
        reloadRelease_ = 0.0f;
        aimStance_ = 0.0f;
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
    // resulting hand transforms are the targets for the weapon IK below.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // (the clip's left hand against its right, before the turns below)
    Gear::Mat4 clipRight;
    Gear::Mat4 clipLeft;
    ai.SKL_OwnerGet(skeleton_, kHands[1], &clipRight);
    ai.SKL_OwnerGet(skeleton_, kHands[0], &clipLeft);
    // Bolt rifles hang from the support hand. Preserve the animated receiver
    // relative to the moving trigger hand before shortening the support reach.
    const bool bolt = weapon() && weapon()->attachIndex() == 0 &&
                      (weapon()->weaponType() == 0x11 || weapon()->weaponType() == 0x12);
    Gear::Mat4 receiverInHand;
    if (bolt) {
        Gear::Mat4 receiver;
        ai.SKL_OwnerGet(skeleton_, m_Weapon_AttachmentBoneIndexes[0], &receiver);
        receiverInHand = mulRows(receiver, inverseRows(clipRight));
    }
    const f32 gripDistance = vLen(vSub(matPos(clipLeft), matPos(clipRight)));
    const bool twoHands = gripDistance < kTwoHandsApartMost;
    const Gear::Mat4 leftInRight = mulRows(clipLeft, inverseRows(clipRight));

    remoteAimStance(ai.TIME_GetDT());
    armsAim_ += (armsAimWanted_ - armsAim_) * std::min(1.0f, kArmsAimRate * ai.TIME_GetDT());
    // The held clips point slightly left of the optic. Turn both hands
    // together by the measured sight offset as the scope comes up.
    const f32 opticBias = supportGrip_ == SupportGrip::ScopedBow ? 0.070f :
                          supportGrip_ == SupportGrip::ScopedRifle ? 0.026f : 0.0f;
    const f32 yaw = chestYaw_ + (aimYawWanted_ - chestYaw_) * armsAim_ - opticBias * scopeBlend_;
    const f32 pitchPast = (aimPitchWanted_ - chestPitch_) * armsAim_;
    const f32 claviclePitch =
        std::clamp(pitchPast * kClaviclePitchShare, -kClaviclePitchDownMost, kClaviclePitchUpMost);
    const f32 lean = kAimShoulderLean * armsAim_;
    const f32 armPitch = std::clamp(pitchPast - claviclePitch, -kArmPitchDownMost, kArmPitchUpMost) + lean;
    const Gear::Vec3 right{std::cos(yaw), std::sin(yaw), 0.0f};
    Gear::Mat4 chestNow;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &chestNow);
    Gear::Mat4 chest = chestInClip_;
    turnAxes(chest, {0.0f, 0.0f, 1.0f}, yaw);
    turnAxes(chest, right, chestPitch_ - lean);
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

    // Long guns can place the foregrip beyond the general two-hand threshold.
    // During reloads the hand leaves the foregrip. Keep the clavicle anchored
    // and follow the moving hand target sampled from each frame of the clip.
    const bool melee = supportGrip_ == SupportGrip::Melee;
    const bool independentHands = supportGrip_ == SupportGrip::Independent;
    const bool bag = independentHands && actions_.action() >= 120 && actions_.action() <= 123;
    const bool pump = supportGrip_ == SupportGrip::Pump;
    const bool pumpEnd = supportGrip_ == SupportGrip::PumpEnd;
    const bool barrelReload = supportGrip_ == SupportGrip::BarrelReload;
    const bool benelliReload = supportGrip_ == SupportGrip::BenelliReload;
    const bool stockReload = pumpEnd || barrelReload || benelliReload;
    const bool doubleBarrel = supportGrip_ == SupportGrip::DoubleBarrel;
    const bool scoped = supportGrip_ == SupportGrip::ScopedRifle || supportGrip_ == SupportGrip::ScopedBow;
    const bool longStock = pump || doubleBarrel || supportGrip_ == SupportGrip::LongStock ||
                           supportGrip_ == SupportGrip::ScopedRifle;
    // The hands can separate during a draw or push. Keep both shoulders anchored
    // through the entire clip, including the frames before the off hand finds the gun.
    // Bare pushes already returned through remoteShoveArms above.
    const bool movingGrip = supportGrip_ == SupportGrip::Draw || shoving;
    // Return to the idle elbow guide before the clip ends, so the elbow
    // doesn't change direction on the first frame of the weapon wait.
    const f32 phase = movingGrip ? actions_.nodeRatio(-1) : 0.0f;
    const f32 followClip = movingGrip ? smoothStep((1.0f - phase) / 0.3f) *
                                           (shoving ? smoothStep(phase / 0.15f) : 1.0f)
                                     : 0.0f;
    const bool grip = scoped || movingGrip || melee || independentHands || stockReload || supportGrip_ == SupportGrip::Reload ||
                      ((longStock || supportGrip_ == SupportGrip::Hold) && gripDistance < 0.58f);
    const f32 step = std::min(1.0f, 16.0f * ai.TIME_GetDT());
    // Rifle and shotgun idle poses already hold the stock clear of the shoulder.
    const f32 stockTarget = grip && longStock ? armsAimWanted_ : 0.0f;
    // Leave room for the elbow as the shotgun comes back to cycle or break open.
    const f32 reloadTarget = barrelReload ? 0.12f : 0.0f;
    reloadReach_ += (reloadTarget - reloadReach_) * step;
    scopeBlend_ += ((scoped ? 1.0f : 0.0f) - scopeBlend_) * step;
    stockBlend_ += (stockTarget - stockBlend_) * step;
    supportBlend_ += ((grip ? 1.0f : 0.0f) - supportBlend_) * step;
    // Solve the trigger arm first, preserving the weapon orientation. Build the
    // support target from the final trigger hand so both hands follow the same gun.
    Vec weaponPole{};
    auto solveArm = [&](bool trigger, Gear::Mat4& goal) {
        // Arm chains are left/right, clavicles in the kit are right/left.
        const int arm = trigger ? 1 : 0;
        const int collarIndex = 1 - arm;
        Gear::Mat4 upper;
        Gear::Mat4 elbow;
        ai.SKL_OwnerGet(skeleton_, kUpperArms[arm], &upper);
        ai.SKL_OwnerGet(skeleton_, kForeArms[arm], &elbow);
        const auto clipUpper = upper;
        Vec pole = vSub(matPos(elbow), matPos(upper));
        // A tight stock (especially the shotgun) already folds the wrist close
        // to the shoulder. Ease off the correction before the elbow folds shut.
        const f32 clearance = vLen(vSub(matPos(goal), matPos(upper)));
        const f32 blend = trigger && !movingGrip && !melee && !independentHands && !stockReload ? supportBlend_ * smoothStep((clearance - 0.10f) / 0.14f) : supportBlend_;
        if (trigger && blend < 0.001f) return;
        if (blend > 0.001f) {
            // Anchor the clavicle to the actual third-person chest. The FPS
            // chest is rotated for the camera and can pull the shoulder inside the ribs.
            Gear::Mat4 shoulder;
            ai.SKL_OwnerGet(skeleton_, kShoulderBones[collarIndex], &shoulder);
            const auto anchor = mulRows(idleArm_[collarIndex], chestNow);
            auto anchored = matrixSlerp(shoulder, anchor, blend);
            matPosSet(anchored, vAdd(matPos(shoulder), vMul(vSub(matPos(anchor), matPos(shoulder)), blend)));
            ai.SKL_OwnerSet(skeleton_, kShoulderBones[collarIndex], &anchored);
            ai.SKL_OwnerGet(skeleton_, kUpperArms[arm], &upper);
            // Swing the clavicle forward only as far as needed to keep a small
            // elbow bend. Its base stays on the chest and its length is fixed.
            Gear::Mat4 hand;
            ai.SKL_OwnerGet(skeleton_, kForeArms[arm], &elbow);
            ai.SKL_OwnerGet(skeleton_, kHands[arm], &hand);
            const f32 span = vLen(vSub(matPos(elbow), matPos(upper))) + vLen(vSub(matPos(hand), matPos(elbow)));
            // An overhead carry lifts both clavicles. Follow each wrist through
            // the lift and lowering so the upper arm isn't folded against a
            // level idle shoulder. Keep the shoulder base and bone length fixed.
            Vec collar = vSub(matPos(upper), matPos(anchored));
            const f32 lift = bag ? blend * smoothStep((goal.m[14] - upper.m[14] - 0.04f) / 0.25f) : 0.0f;
            if (lift > 0.0f) {
                const Vec axis = vCross(collar, {0, 0, 1});
                turnAxes(anchored, vUnit(axis, right), 21.0f * kDegrees * lift);
                ai.SKL_OwnerSet(skeleton_, kShoulderBones[collarIndex], &anchored);
                ai.SKL_OwnerGet(skeleton_, kUpperArms[arm], &upper);
                collar = vSub(matPos(upper), matPos(anchored));
                if (Gear::traceOn(Gear::Channel::Coop))
                    Gear::trace(Gear::Channel::Coop, "coop bag shoulder arm=%d lift=%.3f rise=%.3f\n",
                                arm, double(lift), double(collar.z));
            }
            const Vec target = vSub(matPos(goal), matPos(anchored));
            const f32 a = vLen(collar), b = vLen(target);
            if (a > 1e-4f && b > 1e-4f) {
                const Vec axis = vCross(collar, target);
                const f32 angle = std::atan2(vLen(axis), vDot(collar, target));
                const f32 reachLimit = span * 0.95f;
                const f32 wanted = std::acos(std::clamp((a*a + b*b - reachLimit*reachLimit) / (2.0f*a*b), -1.0f, 1.0f));
                // A downward strike should extend the arm without dragging the shoulder down.
                const f32 limit = (melee || shoving) ? 16.0f : 30.0f;
                const f32 swing = std::clamp(angle - wanted, 0.0f, limit * kDegrees);
                if (swing > 0.0f && vLen(axis) > 1e-6f) {
                    turnAxes(anchored, vUnit(axis, {0, 0, 1}), swing * blend);
                    ai.SKL_OwnerSet(skeleton_, kShoulderBones[collarIndex], &anchored);
                    ai.SKL_OwnerGet(skeleton_, kUpperArms[arm], &upper);
                }
            }
            const Vec reach = vUnit(vSub(matPos(goal), matPos(upper)), {0, 1, 0});
            // Keep the elbow below and outside the grip as aim rotates.
            const Vec outward = vMul(right, trigger ? 1.0f : -1.0f);
            const Vec guide = vAdd(vCross(reach, right), vMul(outward, trigger ? 1.2f : 0.85f));
            // Keep the swing's elbow direction through the wind-up and follow-through.
            const f32 guideWeight = (melee || independentHands) ? 0.35f * blend : (1.0f - 0.65f * followClip) * blend;
            pole = vAdd(vMul(vUnit(pole, guide), 1.0f - guideWeight), vMul(guide, guideWeight));
            const bool throwing = trigger && independentHands && !bag && weapon() &&
                                  weapon()->weaponType() >= 0x51 && weapon()->weaponType() <= 0x55;
            const f32 ready = throwing ? smoothStep(armsAim_) * blend : lift;
            if (ready > 0.0f) {
                // Preserve the clip's elbow plane when the arm folds above the shoulder.
                const Vec root = matPos(upper);
                const Vec original = vUnit(vSub(matPos(goal), matPos(clipUpper)), reach);
                auto windup = clipUpper;
                aimTurn(windup, original, reach);
                auto aligned = matrixSlerp(upper, windup, ready);
                matPosSet(aligned, root);
                ai.SKL_OwnerSet(skeleton_, kUpperArms[arm], &aligned);
                ai.SKL_OwnerGet(skeleton_, kForeArms[arm], &elbow);
                const Vec bend = vUnit(vSub(matPos(elbow), root), pole);
                pole = vAdd(vMul(pole, 1.0f - ready), vMul(bend, ready));

                // Leave clearance during the transition through the shoulder.
                const f32 gap = vLen(vSub(matPos(goal), root));
                const f32 extra = throwing ? std::max(0.0f, 0.30f - gap) * ready : 0.0f;
                matPosSet(goal, vAdd(matPos(goal), vMul(reach, extra)));
            }
            if (trigger) weaponPole = pole;
        }
        limbSolve(ai, skeleton_, kUpperArms[arm], kForeArms[arm], kHands[arm], matPos(goal), pole);
        if (grip || trigger) {
            // Carry the grip rotation without stretching the wrist past a fully extended arm.
            Gear::Mat4 solved;
            ai.SKL_OwnerGet(skeleton_, kHands[arm], &solved);
            matPosSet(goal, matPos(solved));
        }
        ai.SKL_OwnerSet(skeleton_, kHands[arm], &goal);
    };
    if (twoHands || grip) {
        Gear::Mat4 rightHand;
        ai.SKL_OwnerGet(skeleton_, kHands[1], &rightHand);
        // Weapon_TakeIn keeps the gun at camera height until the very last
        // frames. Lead that drop with both grips, yielding to the authored low pose.
        constexpr i32 kWeaponTakeIn = 49;
        if (supportGrip_ == SupportGrip::Draw && actions_.action() == kWeaponTakeIn) {
            const f32 lower = smoothStep(phase / 0.80f) * (1.0f - smoothStep((phase - 0.77f) / 0.08f));
            const f32 aboveHip = std::max(0.0f, rightHand.m[14] - chestNow.m[14] + 0.34f);
            rightHand.m[14] -= std::min(0.45f, aboveHip) * lower;
        }
        // The long-stock FPS grip sits almost at the shoulder. Move the stock
        // clear of the torso and let the support hand sit closer to the receiver
        // along the same fore-end so the left elbow still has room to bend.
        const f32 pitch = chestPitch_ + pitchPast;
        const Vec forward{-right.y * std::cos(pitch), right.x * std::cos(pitch), std::sin(pitch)};
        const f32 shift = (movingGrip || melee || independentHands) ? 0.0f : stockBlend_ * supportBlend_;
        f32 reach = (doubleBarrel ? 0.26f : 0.20f) * shift + (grip && !movingGrip ? reloadReach_ : 0.0f);
        if (stockReload) {
            // Keep the Benelli clear through each shell without pushing it
            // farther out when the closing stroke already clears the chest.
            const f32 depth = vDot(vSub(matPos(rightHand), matPos(chestNow)), forward);
            reach = std::max(reach, (barrelReload ? 0.21f : 0.24f) - depth);
        }
        // The crossbow's ordinary aim pulls the support arm across the chest.
        // Move both grips together, fading this offset out as the optic takes over.
        constexpr i32 kCrossbow = 4;
        if ((supportGrip_ == SupportGrip::Hold || supportGrip_ == SupportGrip::ScopedBow) &&
            weapon() && weapon()->weaponType() == kCrossbow) {
            const f32 weight = smoothStep(armsAim_) * (1.0f - smoothStep(scopeBlend_));
            matPosSet(rightHand, vSub(matPos(rightHand), vMul(right, 0.10f * weight)));
        }
        // Translate the grip before solving either arm, keeping both hands
        // together. Roll toward the stock around the current line of sight.
        if (scopeBlend_ > 0.001f && !movingGrip && !melee && !independentHands) {
            const f32 weight = smoothStep(scopeBlend_);
            const bool bow = weapon() && weapon()->weaponType() == kCrossbow;
            const Vec up = vCross(right, forward);
            reach -= (bow ? 0.065f : 0.045f) * weight;
            Vec offset = vMul(right, bow ? -0.135f : -0.085f);
            if (bow) offset = vAdd(offset, vMul(up, 0.115f));
            matPosSet(rightHand, vAdd(matPos(rightHand), vMul(offset, weight)));

            // Lean the neck toward the eyepiece, then lift the chin back
            // toward the sight line. Split the sideways tilt across both joints.
            Gear::Mat4 neck, head;
            ai.SKL_OwnerGet(skeleton_, kNeck, &neck);
            turnAxes(neck, right, -0.32f * weight);
            turnAxes(neck, forward, 0.22f * weight);
            ai.SKL_OwnerSet(skeleton_, kNeck, &neck);
            ai.SKL_OwnerGet(skeleton_, kHead, &head);
            turnAxes(head, forward, 0.17f * weight);
            turnAxes(head, right, 0.24f * weight);
            ai.SKL_OwnerSet(skeleton_, kHead, &head);
        }
        matPosSet(rightHand, vAdd(matPos(rightHand), vMul(forward, reach)));
        // Lower the shared grip with the sprint lean before solving either arm.
        // Fade back to the sights as the player raises the gun.
        if (grip && !remoteOwnClip_ && (supportGrip_ == SupportGrip::Hold || longStock || doubleBarrel) && !scoped) {
            const f32 sprint = strideSprint_ * strideBlend_ * (1.0f - crouchShare());
            rightHand.m[14] -= 0.08f * sprint * (1.0f - armsAim_) * supportBlend_;
        }
        if (supportBlend_ > 0.001f) solveArm(true, rightHand);
        if (benelliReload && Gear::traceOn(Gear::Channel::Coop))
            Gear::trace(Gear::Channel::Coop, "coop body Benelli reload action=%d depth=%.3f\n",
                        actions_.action(), vDot(vSub(matPos(rightHand), matPos(chestNow)), forward));
        Gear::Mat4 leftGoal = mulRows(leftInRight, rightHand);
        // Bag lifts and throwable clips move each hand independently. During the pump the
        // fore-end travels with the barrel, which pitches separately from the view.
        if (independentHands || (movingGrip && gripDistance >= 0.58f)) ai.SKL_OwnerGet(skeleton_, kHands[0], &leftGoal);
        Vec rail = forward;
        if (pump && weapon() && weapon()->attachIndex() == 1) {
            Gear::Mat4 gun;
            ai.SKL_OwnerGet(skeleton_, m_Weapon_AttachmentBoneIndexes[1], &gun);
            rail = vUnit({gun.m[4], gun.m[5], gun.m[6]}, forward);
        }
        matPosSet(leftGoal, vSub(matPos(leftGoal), vMul(rail, 0.14f * shift)));
        const Vec supportTarget = matPos(leftGoal);
        solveArm(false, leftGoal);
        // If the off hand reaches its limit on a two-handed swing, bring the
        // handle back with it instead of stretching the wrist or losing the grip.
        const Vec correction = vSub(matPos(leftGoal), supportTarget);
        if (((melee && twoHands) || (shoving && gripDistance < 0.58f)) && vLen(correction) > 0.001f) {
            const Vec goal = vAdd(matPos(rightHand), correction);
            limbSolve(ai, skeleton_, kUpperArms[1], kForeArms[1], kHands[1], goal, weaponPole);
            Gear::Mat4 solved;
            ai.SKL_OwnerGet(skeleton_, kHands[1], &solved);
            matPosSet(rightHand, matPos(solved));
            ai.SKL_OwnerSet(skeleton_, kHands[1], &rightHand);
        }
    }
    if (movingGrip && Gear::traceOn(Gear::Channel::Coop))
        Gear::trace(Gear::Channel::Coop, "coop body arm IK action=%d blend=%.3f grip=%.3f\n",
                    actions_.action(), supportBlend_, gripDistance);
    if (bolt && grip) {
        Gear::Mat4 hand;
        ai.SKL_OwnerGet(skeleton_, kHands[1], &hand);
        const auto gun = mulRows(receiverInHand, hand);
        ai.SKL_OwnerSet(skeleton_, m_Weapon_AttachmentBoneIndexes[0], &gun);
    }

    // Follow the receiver after solving both arms. Filter the turn rather
    // than the world position so a moving player never looks behind the gun.
    const bool reloading = stockReload || supportGrip_ == SupportGrip::Reload;
    Vec wanted{};
    if (reloading && weapon()) {
        const int attach = weapon()->attachIndex();
        if (attach >= 0 && attach < 3 && m_Weapon_AttachmentBoneIndexes[attach] != u32(-1)) {
            Gear::Mat4 head, gun;
            ai.SKL_OwnerGet(skeleton_, kHead, &head);
            ai.SKL_OwnerGet(skeleton_, m_Weapon_AttachmentBoneIndexes[attach], &gun);
            const Vec gaze = vUnit({head.m[4], head.m[5], head.m[6]}, {0, 1, 0});
            const Vec target = vUnit(vSub(matPos(gun), matPos(head)), gaze);
            const Vec axis = vCross(gaze, target);
            const f32 angle = std::atan2(vLen(axis), vDot(gaze, target));
            // Leave the last part of the glance to the eyes.
            wanted = vMul(vUnit(axis, {}), std::min(36.0f * kDegrees, 0.72f * angle));
        }
    }
    if (reloading || vLen(reloadTurn_) > 0.001f) {
        if (reloading) {
            const f32 follow = 1.0f - std::exp(-11.0f * ai.TIME_GetDT());
            reloadTurn_ = vAdd(reloadTurn_, vMul(vSub(wanted, reloadTurn_), follow));
            reloadRelease_ = 1.0f;
        } else if (reloadRelease_ > 0.0f) {
            // Ease both ends of the return, retaining the current pose if another shell starts.
            const f32 previous = smoothStep(reloadRelease_);
            reloadRelease_ = std::max(0.0f, reloadRelease_ - ai.TIME_GetDT() / 0.42f);
            reloadTurn_ = vMul(reloadTurn_, smoothStep(reloadRelease_) / previous);
        }
        const f32 angle = vLen(reloadTurn_);
        if (angle > 0.001f) {
            const Vec axis = vMul(reloadTurn_, 1.0f / angle);
            Gear::Mat4 neck, head;
            ai.SKL_OwnerGet(skeleton_, kNeck, &neck);
            turnAxes(neck, axis, 0.4f * angle);
            ai.SKL_OwnerSet(skeleton_, kNeck, &neck);
            ai.SKL_OwnerGet(skeleton_, kHead, &head);
            turnAxes(head, axis, 0.6f * angle);
            ai.SKL_OwnerSet(skeleton_, kHead, &head);
        }
    }

    // The mine's idle uses the flare pose with a camera-relative prop offset.
    // Match the wrist position measured in the mine's ready pose, in prop space.
    if (weapon() && weapon()->weaponType() == 0x12F && weapon()->attachIndex() == 1 && !shoving) {
        const int action = actions_.action();
        // Take out, idle, lower from aim, and put away. Leave placement alone.
        const bool carried = action == 30 || action == 39 || action == 48 || action == 49;
        mineGrip_ += ((carried ? 1.0f : 0.0f) - mineGrip_) * step;
        if (mineGrip_ > 0.001f && action != 42 && action != 40) {
            Gear::Mat4 hand, prop;
            ai.SKL_OwnerGet(skeleton_, kHands[1], &hand);
            ai.SKL_OwnerGet(skeleton_, m_Weapon_AttachmentBoneIndexes[1], &prop);
            Gear::Mat4 wrist = Gear::Mat4::identity();
            matPosSet(wrist, {-0.186f, -0.004f, 0.079f});
            const Vec delta = vSub(matPos(hand), matPos(mulRows(wrist, prop)));
            matPosSet(prop, vAdd(matPos(prop), vMul(delta, mineGrip_)));
            ai.SKL_OwnerSet(skeleton_, m_Weapon_AttachmentBoneIndexes[1], &prop);
        }
    } else {
        mineGrip_ = 0.0f;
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
    // Sleep and wake are authored relative to the bed. Feet can be above the floor.
    if (!skeleton_ || actions_.action() == PlayableActor::RemoteBodyShown::kBedAction) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    // Ladder clips are relative to the rung, including the mount and dismount. Never plant them on the floor.
    if (remoteLadderPhase_ >= 0) {
        const i32 action = actions_.action();
        // The FPS ascent looks about 35 degrees down. Lift the gaze toward the
        // next handhold without moving the shoulders or losing the clip's side-to-side look.
        f32 lookUp = 0.0f;
        switch (action) {
            case 310: lookUp = smoothStep(remoteLadderPhase_ / 0.8f); break;  // mount
            case 311: case 312: lookUp = 1.0f; break;
            case 319: case 320: case 326:  // reverse to up or finish peeking
                lookUp = smoothStep(remoteLadderPhase_);
                break;
            case 315: case 316:  // step off
                lookUp = 1.0f - smoothStep(remoteLadderPhase_ / 0.35f);
                break;
            case 317: case 318: case 324: case 325:  // reverse to down or peek
                lookUp = 1.0f - smoothStep(remoteLadderPhase_);
                break;
        }
        if (lookUp > 0.0f) {
            Gear::Mat4 neck, head;
            ai.SKL_OwnerGet(skeleton_, kNeck, &neck);
            turnAxes(neck, {1, 0, 0}, 0.36f * lookUp);
            ai.SKL_OwnerSet(skeleton_, kNeck, &neck);
            ai.SKL_OwnerGet(skeleton_, kHead, &head);
            turnAxes(head, {1, 0, 0}, 0.64f * lookUp);
            ai.SKL_OwnerSet(skeleton_, kHead, &head);
        }
        if (action == 311 || action == 312) {
            // Up has dangling legs. Reverse the opposite descent step at the owner's normalized phase.
            const i32 down = action == 311 ? 314 : 313;
            MDF* kit = actions_.kit();
            if (!kit || ai.ACT_ActionItemsNbGet(kit, down) <= 0) return;
            const f32 time = (1.0f - remoteLadderPhase_) * ai.ACT_ActionDurationGet(kit, down, 0);
            Gear::Mat4 downHips = Gear::Mat4::identity(), upHips;
            if (!ai.ACT_ActionItemBonePosGet(kit, down, 0, time, kHips, &downHips)) return;
            ai.SKL_LocalGet(skeleton_, kHips, &upHips);
            const auto align = mulRows(downHips, inverseRows(upHips));
            for (u32 bone : {kLeftUpLeg, kRightUpLeg, kLeftLeg, kRightLeg, kLeftFoot, kRightFoot}) {
                Gear::Mat4 local = Gear::Mat4::identity();
                if (!ai.ACT_ActionItemBonePosGet(kit, down, 0, time, bone, &local)) continue;
                if (bone == kLeftUpLeg || bone == kRightUpLeg) {
                    const auto joint = matPos(local);
                    local = mulRows(local, align);
                    matPosSet(local, joint);
                }
                ai.SKL_LocalSet(skeleton_, bone, &local);
            }

            // The up clip rises earlier than the reversed down clip. Its stationary hand is
            // 1.345 m above the opposite ankle on entry. Keep that spacing through the step.
            const bool leftPlanted = action == 311;
            Gear::Mat4 grip, planted;
            ai.SKL_OwnerGet(skeleton_, kHands[leftPlanted ? 1 : 0], &grip);
            ai.SKL_OwnerGet(skeleton_, leftPlanted ? kLeftFoot : kRightFoot, &planted);
            const f32 lift = std::clamp(matPos(grip).z - 1.345f - matPos(planted).z, -0.15f, 0.15f);
            for (bool left : {true, false}) {
                const u32 thigh = left ? kLeftUpLeg : kRightUpLeg;
                const u32 shin = left ? kLeftLeg : kRightLeg;
                const u32 foot = left ? kLeftFoot : kRightFoot;
                Gear::Mat4 hip, knee, ankle, solved;
                ai.SKL_OwnerGet(skeleton_, thigh, &hip);
                ai.SKL_OwnerGet(skeleton_, shin, &knee);
                ai.SKL_OwnerGet(skeleton_, foot, &ankle);
                Vec goal = matPos(ankle);
                goal.z += lift;
                limbSolve(ai, skeleton_, thigh, shin, foot, goal, vSub(matPos(knee), matPos(hip)));
                ai.SKL_OwnerGet(skeleton_, foot, &solved);
                matPosSet(ankle, matPos(solved));
                ai.SKL_OwnerSet(skeleton_, foot, &ankle);
            }
        }
        if (Gear::traceOn(Gear::Channel::Coop)) {
            Gear::Mat4 l, r, head;
            ai.SKL_OwnerGet(skeleton_, kHead, &head);
            ai.SKL_OwnerGet(skeleton_, kLeftFoot, &l);
            ai.SKL_OwnerGet(skeleton_, kRightFoot, &r);
            Gear::trace(Gear::Channel::Coop, "coop body ladder action=%d phase=%.3f gazeZ=%.3f feet=%.3f,%.3f,%.3f,%.3f\n",
                        action, remoteLadderPhase_, head.m[6], matPos(l).y, matPos(l).z, matPos(r).y, matPos(r).z);
        }
        return;
    }
    Gear::Mat4 left, right, hips;
    ai.SKL_OwnerGet(skeleton_, kLeftFoot, &left);
    ai.SKL_OwnerGet(skeleton_, kRightFoot, &right);
    const f32 lowest = std::min(matPos(left).z, matPos(right).z);
    ai.SKL_OwnerGet(skeleton_, kHips, &hips);
    if (actions_.action() == 232 || actions_.action() == 233) {
        remoteVaultFit(hips, lowest, actions_.action() == 233);
        return;
    }
    matPosSet(hips, vAdd(matPos(hips), Vec{0.0f, 0.0f, -lowest}));
    ai.SKL_OwnerSet(skeleton_, kHips, &hips);
}

// The FPS movement box rises before it travels. Keep the clip's limb articulation, but
// carry the pelvis over the obstacle in one arc. Only the rendered skeleton moves here.
void HumanPuppetThird::remoteVaultFit(Gear::Mat4 hips, f32 lowest, bool climb) {
    const auto& ai = *g_AIFunctionTable;
    const f32 t = actions_.nodeRatio(-1);
    const f32 weight = smoothStep(t / 0.14f) * smoothStep((1.0f - t) / 0.31f);
    Gear::Vec3 delta = vSub(object->posGet(), vaultOrigin_);
    Gear::Vec3 travel{};
    ai.OBJ_VecGlobalToLocal(object, &delta, &travel);

    // Use a single rounded crest. The feet tuck during the clip, so fitting
    // to the lower foot throughout would add the knee lift to the body's rise.
    const f32 rise = smoothStep((t - 0.06f) / 0.40f);
    const f32 fall = climb ? 0.0f : smoothStep((t - 0.46f) / 0.38f);
    const f32 height = 0.89f + (climb ? 0.82f : 0.67f) * rise * (1.0f - fall);
    const f32 forward = (climb ? 1.0f : 1.72f) * smoothStep((t - 0.04f) / 0.81f) - 0.09f;
    const f32 carry = climb ? weight : smoothStep(t / 0.13f) * smoothStep((1.0f - t) / 0.16f);
    hips.m[13] += carry * std::clamp(forward - travel.y - hips.m[13], -0.80f, 0.80f);
    hips.m[14] -= lowest;
    if (climb) {
        // A climb ends on the upper surface, at the owner's actual height.
        hips.m[14] += weight * std::clamp(height - travel.z - hips.m[14], -1.2f, 1.2f);
    } else {
        // JumpOver lands before the collision box comes down. Ground the feet
        // at the takeoff elevation until the replicated position settles.
        const f32 contact = smoothStep((t - 0.80f) / 0.15f);
        const f32 target = height + contact * (hips.m[14] - height) - travel.z;
        hips.m[14] += smoothStep(t / 0.13f) * std::clamp(target - hips.m[14], -1.65f, 1.65f);
        if (t >= 0.80f) vaultLanding_ = 0.20f;
    }
    ai.SKL_OwnerSet(skeleton_, kHips, &hips);

    // The camera clip leans backwards on takeoff. Lean into the obstacle and let
    // the head track the landing without forcing the arms into an aiming pose.
    Gear::Mat4 spine, head;
    ai.SKL_OwnerGet(skeleton_, kSpine, &spine);
    ai.SKL_OwnerGet(skeleton_, kHead, &head);
    const Vec torso = vSub(matPos(head), matPos(spine));
    const f32 lean = std::atan2(torso.y, torso.z);
    const f32 target = 0.12f + 0.32f * smoothStep(t / 0.32f) * smoothStep((0.84f - t) / 0.35f);
    turnAxes(spine, {1, 0, 0}, weight * std::clamp(lean - target, -0.85f, 0.45f));
    ai.SKL_OwnerSet(skeleton_, kSpine, &spine);
    ai.SKL_OwnerGet(skeleton_, kHead, &head);
    const Vec gaze{head.m[4], head.m[5], head.m[6]};
    const Vec ahead{0, 1, -0.18f};
    aimTurn(head, gaze, vUnit(vAdd(gaze, vMul(vSub(ahead, gaze), weight * 0.8f)), gaze));
    ai.SKL_OwnerSet(skeleton_, kHead, &head);
}

void HumanPuppetThird::remoteVaultLand(f32 dt) {
    if (!skeleton_) return;
    const auto& ai = *g_AIFunctionTable;
    Gear::Mat4 hips;
    ai.SKL_OwnerGet(skeleton_, kHips, &hips);
    const f32 above = object->posGet().z - vaultOrigin_.z;
    hips.m[14] -= std::clamp(above, 0.0f, 1.65f) * smoothStep(vaultLanding_ / 0.20f);
    ai.SKL_OwnerSet(skeleton_, kHips, &hips);
    vaultLanding_ = std::max(0.0f, vaultLanding_ - dt);
}

// Borrow the scanner's quarter turns without changing the active weapon kit
// action. MagicBox is the clip's independent root, sampled at the legs' clock.
void HumanPuppetThird::remoteTurnStep(f32 dt) {
    MDF* kit = actions_.kit();
    // The puppet initializes its steering during the first idle frame.
    // Align it once that pose exists, before measuring any turn.
    if (!facingInitialized_ && idleKnown_) {
        const Vec up{0, 0, 1};
        object->sightBankingSet(&target_.dir, &up);
        facingInitialized_ = true;
    }
    if (!remoteCanStep_ || remoteOwnClip_ || remoteWholeClip_ || !kit || !idleKnown_) {
        turnFading_ = false;
        turnClip_ = -1;
        turnWeight_ = 0.0f;
        return;
    }
    const auto& ai = *g_AIFunctionTable;
    // Let steering take over immediately on movement, but fade the last
    // step pose under the walk instead of snapping the legs back to idle.
    if (turnFading_ || std::hypot(strideVelocity_.x, strideVelocity_.y) > kMovingSpeed) {
        turnWeight_ = std::max(0.0f, turnWeight_ - dt / 0.12f);
        turnFading_ = turnWeight_ > 0.0f;
        if (!turnFading_) turnClip_ = -1;
        return;
    }
    const Vec facing = object->sightGet();
    const f32 yaw = std::atan2(facing.y, facing.x);
    const f32 gap = std::atan2(vCross(facing, target_.dir).z, vDot(facing, target_.dir));
    // BehaviourScanner::raisedTurns starts at 1.3 radians, then chains
    // the shorter follow-up when still over 1 radian off near the end.
    const bool follow = turnClip_ >= 0 && turnClock_ >= turnSpan_ * 0.95f && std::fabs(gap) > 1.0f;
    if (follow || (turnClip_ < 0 && std::fabs(gap) > 1.3f)) {
        const i32 clip = (gap > 0 ? 354 : 355) + (follow ? 2 : 0);
        if (ai.ACT_ActionItemsNbGet(kit, clip) <= 0) return;
        turnSpan_ = ai.ACT_ActionDurationGet(kit, clip, 0);
        if (turnSpan_ <= 0.0f) return;
        turnClip_ = clip;
        turnStartYaw_ = yaw;
        turnClock_ = 0.0f;
        Gear::trace(Gear::Channel::Coop, "coop idle turn clip=%d yaw=%.3f gap=%.3f\n", clip, yaw, gap);
    }
    if (turnClip_ >= 0) {
        turnClock_ = std::min(turnSpan_, turnClock_ + dt);
        Gear::Mat4 root = Gear::Mat4::identity();
        constexpr u32 kMagicBox = 0x9D9EEAFF;
        if (!ai.ACT_ActionItemBonePosGet(kit, turnClip_, 0, turnClock_, kMagicBox, &root)) {
            turnClip_ = -1;
            return;
        }
        const f32 next = turnStartYaw_ + std::atan2(root.m[1], root.m[0]);
        const Vec sight{std::cos(next), std::sin(next), 0}, up{0, 0, 1};
        object->sightBankingSet(&sight, &up);
        const f32 phase = turnClock_ / turnSpan_;
        // The scanner settles into a bent-knee stance. Fade its hips and legs
        // back to the live idle over the same time even on shorter follow-ups.
        constexpr f32 kTurnFadeSeconds = 0.40f;
        const f32 remaining = turnSpan_ - turnClock_;
        turnWeight_ = smoothStep(phase / 0.18f) * smoothStep(remaining / kTurnFadeSeconds);
        if (turnClock_ >= turnSpan_) turnClip_ = -1;
    }
    target_.dir = object->sightGet();
    turning_ = false;
}

void HumanPuppetThird::remoteTurnLegs() {
    if (turnClip_ < 0 || turnWeight_ <= 0.0f || !actions_.kit()) return;
    const auto& ai = *g_AIFunctionTable;
    Gear::Mat4 spine;
    ai.SKL_OwnerGet(skeleton_, kSpine, &spine);
    for (u32 bone : {kHips, kLeftUpLeg, kRightUpLeg, kLeftLeg, kRightLeg, kLeftFoot, kRightFoot}) {
        Gear::Mat4 idle;
        ai.SKL_LocalGet(skeleton_, bone, &idle);
        auto sample = idle;
        if (!ai.ACT_ActionItemBonePosGet(actions_.kit(), turnClip_, 0, turnClock_, bone, &sample)) continue;
        auto pose = matrixSlerp(idle, sample, turnWeight_);
        matPosSet(pose, vAdd(matPos(idle), vMul(vSub(matPos(sample), matPos(idle)), turnWeight_)));
        ai.SKL_LocalSet(skeleton_, bone, &pose);
    }
    // Carry the hip shift through the waist, but keep the idle spine orientation
    // for the look and arm solvers. No scanner shoulder or hand tracks.
    Gear::Mat4 moved;
    ai.SKL_OwnerGet(skeleton_, kSpine, &moved);
    matPosSet(spine, matPos(moved));
    ai.SKL_OwnerSet(skeleton_, kSpine, &spine);
}


namespace {
struct FloorHit {
    Vec normal{0, 0, 1};
    f32 offset = 0;
    bool found = false;
};

// Only accept walkable surfaces within a step of the replicated root. A miss
// must never drag a leg down to the bottom of a shaft or onto a wall.
FloorHit strideFloor(OBJ* body, Vec at, f32 rootZ) {
    FloorHit floor;
    if (!g_physics_Interface) return floor;
    auto& physics = *g_physics_Interface;
    auto* world = physics.worldGet(0);
    if (!world) return floor;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();
    at.z = rootZ + 0.36f;
    const Vec down{0, 0, -0.72f};
    ray->set(&at, &down);
    params->ignoreObject(body);
    params->queryMaskSet(0x1002, 0);
    ray->commit();
    params->commit();
    auto* result = physics.castRayWorld(0, world, ray, 1, params);
    physics.queriesRun(0);
    if (result && result->countGet()) {
        const auto* hit = result->hitGet(0);
        if (hit->normal.z > 0.60f) {
            floor.normal = hit->normal;
            floor.offset = std::clamp(hit->position.z - rootZ, -0.26f, 0.26f);
            floor.found = true;
        }
    }
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);
    return floor;
}
}  // namespace

void HumanPuppetThird::resetStrideContacts() {
    for (auto& foot : strideFoot_) foot = {};
    for (auto& contact : contacts_) contact = {};
    pelvisOffset_ = airborne_ = strideBlend_ = stridePhase_ = strideSprint_ = strideRun_ = 0;
    haveRoot_ = false;
}

void HumanPuppetThird::updateStrideMotion(f32 dt, f32 speed) {
    const auto& ai = *g_AIFunctionTable;
    // The way the body moves in its own space, kept while it stands still (so a stop doesn't turn the gait about another axis)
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
    if (strideBlend_ < 1e-3f) {
        strideBlend_ = stridePhase_ = strideSprint_ = 0;
        for (auto& foot : strideFoot_) foot = {};
    }
}

// Resolve both contacts before moving the pelvis so neither leg invalidates
// the other. Stride targets already include heel lift and swing clearance.
void HumanPuppetThird::fitStrideFeet(f32 dt, const Gear::Mat4& frame, const Gear::Mat4 (&feet)[2]) {
    const auto& ai = *g_AIFunctionTable;
    const Vec root = matPos(frame);
    const Vec up{0, 0, 1};
    const f32 follow = 1.0f - std::exp(-20.0f * dt);
    const f32 grounded = 1.0f - airborne_;
    const bool idle = strideBlend_ < 0.02f && turnWeight_ == 0 && !remoteOwnClip_ && airborne_ == 0;
    f32 lower = 0;
    for (int i = 0; i < 2; ++i) {
        auto& contact = contacts_[i];
        auto& foot = strideFoot_[i];
        Vec& target = foot.world;
        contact.refresh -= dt;
        if (idle) {
            // Keep breathing from sliding the soles. Release for turns, a
            // moving platform or a position correction.
            if (!contact.locked || vLen(vSub(target, contact.anchor)) > 0.075f) {
                contact.anchor = target;
                contact.refresh = 0;
            }
            target = contact.anchor;
            foot.stance = true;
        }
        contact.locked = idle;
        // Recheck stationary contacts at 8 Hz. In free fall only the root
        // probe needs to run until the surface is in reach again.
        if (!idle || contact.refresh <= 0) {
            const auto floor = grounded > 0 ? strideFloor(object, target, root.z) : FloorHit{};
            contact.sampledHeight = floor.offset;
            contact.sampledNormal = floor.normal;
            contact.refresh = 0.125f;
        }
        contact.height += (contact.sampledHeight * grounded - contact.height) * follow;
        contact.normal = vUnit(vAdd(contact.normal, vMul(vSub(contact.sampledNormal, contact.normal), follow)), up);
        target.z += contact.height;
        if (foot.stance || strideBlend_ == 0) lower = std::min(lower, contact.height);
    }

    pelvisOffset_ += (std::max(-0.17f, lower) - pelvisOffset_) * follow;
    Gear::Mat4 hips;
    ai.SKL_OwnerGet(skeleton_, kHips, &hips);
    hips.m[14] += pelvisOffset_;
    ai.SKL_OwnerSet(skeleton_, kHips, &hips);

    const u32 thighs[] = {kLeftUpLeg, kRightUpLeg};
    const u32 shins[] = {kLeftLeg, kRightLeg};
    const u32 ankles[] = {kLeftFoot, kRightFoot};
    for (int i = 0; i < 2; ++i) {
        auto& foot = strideFoot_[i];
        Vec delta = vSub(foot.world, root), goal{}, normal{};
        ai.OBJ_VecGlobalToLocal(object, &delta, &goal);
        ai.OBJ_VecGlobalToLocal(object, &contacts_[i].normal, &normal);
        // A loose stagger in free fall, independent of the last stair or step.
        const Vec loose{feet[i].m[12], i ? -0.12f : 0.09f, feet[i].m[14] + (i ? 0.13f : 0.06f)};
        goal = vAdd(goal, vMul(vSub(loose, goal), airborne_));
        Gear::Mat4 hip;
        ai.SKL_OwnerGet(skeleton_, thighs[i], &hip);
        goal.z = std::clamp(goal.z, -0.20f, std::max(0.0f, hip.m[14] - 0.14f));
        limbSolve(ai, skeleton_, thighs[i], shins[i], ankles[i], goal, {0, 1, 0});

        Gear::Mat4 ankle;
        ai.SKL_OwnerGet(skeleton_, ankles[i], &ankle);
        Gear::Mat4 flat = feet[i];
        aimTurn(flat, up, vUnit(vAdd(up, vMul(vSub(normal, up), grounded)), up));
        turnAxes(flat, {1, 0, 0}, foot.roll * grounded - 0.32f * airborne_);
        matPosSet(flat, matPos(ankle));
        ai.SKL_OwnerSet(skeleton_, ankles[i], &flat);
    }
}

void HumanPuppetThird::remoteStride(f32 dt) {
    if (!skeleton_ || dt <= 0.0f) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    remoteTurnLegs();

    const Vec root = object->posGet();
    const Vec delta = vSub(root, lastRoot_);
    if (haveRoot_ && vLen(delta) > 0.8f) resetStrideContacts();
    const bool vertical = haveRoot_ && std::abs(delta.z) > dt * 0.5f;
    lastRoot_ = root;
    haveRoot_ = true;
    bool unsupported = false;
    if (vertical || airborne_ > 0.0f) {
        const auto floor = strideFloor(object, root, root.z);
        unsupported = !floor.found || floor.offset < -0.22f;
    }
    airborne_ = std::clamp(airborne_ + dt * (unsupported ? 8.0f : -6.0f), 0.0f, 1.0f);
    if (unsupported) {
        for (auto& foot : strideFoot_) foot = {};
    }

    const f32 speed = unsupported ? 0.0f : std::hypot(strideVelocity_.x, strideVelocity_.y);
    updateStrideMotion(dt, speed);
    const f32 crouch = crouchShare();
    if (strideBlend_ == 0 && crouch == 0 && (remoteOwnClip_ || vaultLanding_ > 0)) {
        resetStrideContacts();
        return;
    }

    // Walk or run, and the gait's numbers by the speed: the step's length gives the cycle (two steps), the stance's way under the body is
    // where the foot lands ahead of the hip to where it leaves behind it, and its share of the cycle follows (the body covers that way
    // while the foot is down)
    const f32 runTarget = std::clamp((speed - kWalkMost) / (kRunFrom - kWalkMost), 0.0f, 1.0f);
    strideRun_ += (runTarget - strideRun_) * std::min(1.0f, dt * kRunRate);
    // The jog already uses the running cycle at 3 m/s. Only lean into a sprint
    // when the owner is running and actually gaining ground.
    const f32 sprintTarget = remoteRunning_ ? smoothStep((speed - 3.0f) / 1.5f) : 0.0f;
    strideSprint_ += (sprintTarget - strideSprint_) * (1.0f - std::exp(-10.0f * dt));
    const f32 sprint = remoteOwnClip_ ? 0.0f : strideSprint_ * (1.0f - crouch) * strideBlend_;
    const f32 safeSpeed = std::max(speed, kMovingSpeed);
    const f32 dutyWalk = kDutyWalk + (kDutyWalkFast - kDutyWalk) * std::min(speed / kWalkMost, 1.0f);
    const f32 stepWalk = kStepWalkBase + kStepWalkPerSpeed * speed;
    const f32 stanceWalk = std::min(2.0f * dutyWalk * stepWalk, kFrontWalk + kRearMost);
    const f32 cycleWalk = stanceWalk / (dutyWalk * safeSpeed);
    const f32 frontWalk = std::min(kFrontWalk, 0.5f * stanceWalk);
    const f32 stepRun = kStepRunBase + kStepRunPerSpeed * speed;
    const f32 cycleRun = 2.0f * stepRun / safeSpeed;
    const f32 contact = std::clamp(kContactRun - kContactRunPerSpeed * (speed - 3.0f), 0.18f, 0.34f);
    const f32 stanceRun = std::min(safeSpeed * contact, kFrontRun + kRearMost) - 0.08f * sprint;
    const f32 dutyRun = std::clamp(stanceRun / (safeSpeed * cycleRun), 0.2f, 0.5f);
    const f32 run = strideRun_;
    const f32 front = frontWalk + (kFrontRun - frontWalk) * run;
    const f32 duty = dutyWalk + (dutyRun - dutyWalk) * run;
    const f32 cycleSeconds = cycleWalk + (cycleRun - cycleWalk) * run;
    const f32 heelRise = kHeelRiseWalk + (kHeelRiseRun - kHeelRiseWalk) * run + 0.035f * sprint;
    const f32 strike = kHeelStrike - 0.22f * sprint;
    const f32 pushOff = kPushOff - 0.24f * sprint;
    if (strideBlend_ > 0) stridePhase_ += dt / cycleSeconds;
    stridePhase_ -= std::floor(stridePhase_);
    const f32 phase = stridePhase_;

    // The body's frame in the world (its object's rows: right, sight, up, position) to take a point to its space and back
    Gear::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);
    const Vec right{objectMatrix.m[0], objectMatrix.m[1], objectMatrix.m[2]};
    const Vec forward{objectMatrix.m[4], objectMatrix.m[5], objectMatrix.m[6]};
    const Vec up{objectMatrix.m[8], objectMatrix.m[9], objectMatrix.m[10]};
    const Vec origin = matPos(objectMatrix);
    auto toWorld = [&](const Vec& local) {
        return vAdd(origin, vAdd(vAdd(vMul(right, local.x), vMul(forward, local.y)), vMul(up, local.z)));
    };

    const Vec way{strideWay_.x, strideWay_.y, 0.0f};  // forward of the gait, in the object's space
    const Vec lateral{strideWay_.y, -strideWay_.x, 0.0f};  // its right
    const Vec travel = vAdd(vMul(right, way.x), vMul(forward, way.y));
    const Vec velocityWorld{strideVelocity_.x, strideVelocity_.y, 0};
    const Vec across = vUnit({velocityWorld.y, -velocityWorld.x, 0}, right);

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
    const f32 bobAmplitude = kBobWalk * (1.0f - run) - kBobRun * run - 0.015f * sprint;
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
            const f32 lean = (kLeanBase + kLeanPerSpeed * std::min(speed, 5.0f)) * weight;
            turnAxes(spine, lateral, -lean - 7.5f * kDegrees * sprint);
            turnAxes(spine, {1.0f, 0.0f, 0.0f}, -kCrouchLean * crouch);
            ai.SKL_OwnerSet(skeleton_, kSpine, &spine);
            if (sprint > 0.001f) {
                // Round the upper back and counter the lead knee with the opposite
                // shoulder. The look and weapon solves follow this chest pose.
                Gear::Mat4 upper;
                ai.SKL_OwnerGet(skeleton_, kSpine1, &upper);
                turnAxes(upper, lateral, -5.0f * kDegrees * sprint);
                turnAxes(upper, {0, 0, 1}, 6.0f * kDegrees * sprint * std::cos(twoPi * phase));
                ai.SKL_OwnerSet(skeleton_, kSpine1, &upper);
            }
        }
    }

    // The arms against the legs, from the animation's pose; with a weapon in the hands they are its kit's
    if (strideArmsFree_ && !remoteOwnClip_) {
        const f32 armSwing = (kArmSwingBase + kArmSwingPerSpeed * speed) * weight + 0.16f * sprint;
        const f32 foreArm = (kForeArmWalk + (kForeArmRun - kForeArmWalk) * strideRun_) * weight + 0.23f * sprint;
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
            foot.liftoff = foot.plant;
            foot.foleyDone = false;
        }

        // Only XY stays planted in world space. Never carry the old floor height into a fall.
        foot.plant.z = origin.z + footHeight;
        foot.liftoff.z = origin.z + footHeight + heelRise;
        Vec target;
        f32 roll;
        if (foot.stance) {
            const f32 t = p / duty;  // 0 at the heel's strike, 1 at the toe's push-off
            target = foot.plant;
            roll = strike * (1.0f - smoothStep(t / 0.25f)) + pushOff * smoothStep((t - 0.6f) / 0.4f);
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
            // Fold the trailing leg early, then drive the knee forward. Both
            // offsets vanish at toe-off and touchdown, leaving the plants fixed.
            const f32 tuck = sprint * smoothStep(q / 0.28f) * smoothStep((0.76f - q) / 0.48f);
            target = vAdd(target, vMul(up, 0.18f * tuck));
            const f32 drive = sprint * smoothStep((q - 0.25f) / 0.38f) * smoothStep((1.0f - q) / 0.37f);
            target = vAdd(target, vMul(travel, 0.14f * drive));
            roll = pushOff + (strike - pushOff) * smoothStep(q) - 0.22f * tuck;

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
        // A sudden change of direction can leave the old plant far out
        // to the side. Let it slip inward only when beyond a natural stance.
        const f32 side = vDot(vSub(target, origin), across);
        const f32 excess = side - std::clamp(side, -0.135f, 0.135f);
        foot.world = vSub(target, vMul(across, excess * weight));
        foot.roll = roll * weight;
    }
    fitStrideFeet(dt, objectMatrix, idle.foot);
}

}  // namespace Rabbids
