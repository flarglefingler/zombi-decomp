#include "rabbids/human_puppet_fps.h"

#include <cmath>

#include "core/log.h"
#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/tuning.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {

constexpr i64 kSpine2 = 0x1630ABF4;  // the bone the IK turns (0x10079530, 0x10078E90)
// The component classes the puppet's init asks its object for (OBJ_MDFGet)
constexpr i64 kSkeleton = 6, kDyn = 0x15;

core::Vec3 column(const core::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }
void setColumn(core::Mat4& m, int c, core::Vec3 v) {
    m.at(0, c) = v.x;
    m.at(1, c) = v.y;
    m.at(2, c) = v.z;
}

}  // namespace

HumanPuppetFPS::HumanPuppetFPS(const reflx::View& puppet) {
    Tuning t(puppet, kClassName);
    steering_.load(puppet.structField("m_Steering"));
    steering_.snapToGround = true;  // the puppet's init (vt+0x14, 0x1007B560) sets the steering's +0x23C
    lookUp_ = t.f("m_View_VerticalLookAtMax_Up");
    lookDown_ = t.f("m_View_VerticalLookAtMax_Down");
    runRollCurve_ = curveGet(t.key("m_IK_RunRollEffect_AngleFromRotationSpeed"));
    runRollDelay_ = t.f("m_IK_RunRollEffect_DelayToReachMaxAngleFromZero");
    landingCoef_ = curveGet(t.key("m_IK_Landing_CoefCurve"));
    landingHips_ = curveGet(t.key("m_IK_Landing_HipsCurve"));
    // The animation's stamina weights (0x1007A8A0)
    restCurve_ = curveGet(t.key("m_Animation_StaminaBlendFilter_Resting"));
    runCurve_ = curveGet(t.key("m_Animation_StaminaBlendFilter_Running"));
    // The footsteps (0x10075D60)
    stepDelayCurve_ = curveGet(t.key("m_Footsteps_DelayToPlayFSFromSpeed"));
    foleyDelay_ = t.f("m_Footsteps_FolleyDelay");
    scuffFrequency_ = u8(t.u("m_SpinningTopFootsteps_ScuffFrequency"));
    spinDelayCurve_ = curveGet(t.key("m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed"));
    // The camera bone: m_HeadFrame_JointIndex, a bone name hash (CamProp1), which the DLL pushes
    // sign-extended
    headJoint_ = i64(i32(t.u("m_HeadFrame_JointIndex")));
}

void HumanPuppetFPS::zd_Init() {
    // 0x1007B560 -> 0x10072C50 -> 0x10263C20 -> the base's init (0x10275DC0): the object's action
    // kit (+0xE4) and the action tree
    actions_.init(object);
    // 0x1007B560: the object's skeleton and DYN
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);
    // Callback_Action_AfterApply on the action kit, run right after its apply (0x1000B2E0 with
    // id 0x2FFFF)
    g_ai_EngineInterface->zd_CallbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackActionAfterApply);
    // The base's init (0x10275DC0): the sound helper on the object's sound kits
    sounds_.init(object);
    // 0x1007B780: the feet, head and torso spheres' centres, and ten iterations
    const core::Vec3 feet{0, 0, 0.4f}, head{0, 0, 1.4f}, torso{0, 0, 0.9f};
    ai.DYN_ZDMLocalPosSet(dyn_, 0, &feet);
    ai.DYN_ZDMLocalPosSet(dyn_, 1, &head);
    ai.DYN_ZDMLocalPosSet(dyn_, 2, &torso);
    ai.DYN_MaxRecSet(dyn_, 10);
    // 0x1007B560's end: the footsteps from the left, the first one's foley skipped, the scuff
    // counter at its frequency
    stepTime_ = 0;
    foleyDone_ = true;
    stepRight_ = false;
    spinTime_ = 0;
    scuffCount_ = scuffFrequency_;
}

i32 HumanPuppetFPS::playSound(i32 item, zd_SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank) {
    // 0x10274DE0
    i32 instance = -1;
    if (soundsAlways_ || &list != &ownSounds_) {
        // (the flags pushed as 0xFFFFFFFF, 0: SND_Play's for an untracked list)
        instance = sounds_.play(list, item, object, kitRank, false, i64(0xFFFFFFFFu), switchVariable, switchValue, 0);
        soundListParamSet(list, 0x78, soundParam10_ ? 1.0f : 0.0f);  // 0x10039E00
        if (recordedItem_ >= 0 && item == recordedItem_) recordedInstance_ = instance;
        if (followMode_ != 0) g_slib_ai->zd_InstanceOwnerSet(instance, object, 1, 1, followMode_);
    }
    return instance;
}

void HumanPuppetFPS::setActor(PlayableActor* actor) {
    // 0x10274B00: the actor (+0xBC); the puppet's apply rank is the actor's + 1
    actor_ = actor;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (actor && actor->object != object) ai.OBJ_ApplyRankSet(object, ai.OBJ_ApplyRankGet(actor->object) + 1);
}

core::Mat4 HumanPuppetFPS::matrix() const {
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    return m;
}

core::Vec3 HumanPuppetFPS::sight() const { return column(matrix(), 1); }
core::Vec3 HumanPuppetFPS::right() const { return column(matrix(), 0); }

void HumanPuppetFPS::setMatrix(const core::Mat4& m) {
    object->zd_MatrixSetM44(&m);
    const core::Vec3 pos{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    g_AIFunctionTable->OBJ_PosSetCut(object, &pos);  // placed, not moved: the DYN sweeps from here next time
    look_ = column(m, 1);
}

void HumanPuppetFPS::stopDyn() {
    const core::Vec3 zero{};
    g_AIFunctionTable->DYN_SpeedSet(dyn_, &zero);
}

core::Mat4 HumanPuppetFPS::headFrame() const {
    core::Mat4 m;
    g_AIFunctionTable->SKL_GlobalGet(skeleton_, headJoint_, &m);
    return m;
}

void HumanPuppetFPS::commandMove(core::Vec3 velocity) {
    // The behaviours' relative move (0x1025A360, type 2) and its speed (0x1025A590), resolved by
    // 0x1025B300 at the actor's position, which is the puppet's before this frame's DYN move
    // (0x1025A840 case 2: one second ahead; arrival radius +0x20 = 0); speed and cruise |v|
    SteeringTarget t;
    const f32 speed = core::length(velocity);
    t.pos = position() + velocity;
    t.dir = sight();  // (the turn command replaces it with the new sight, updateLook)
    t.speed = t.cruiseSpeed = speed;
    move_ = t;
}

void HumanPuppetFPS::commandStop() { move_.reset(); }

void HumanPuppetFPS::commandTurn(f32 yaw, f32 pitch) {
    yawCommand_ = yaw;
    pitchCommand_ = pitch;
}

void HumanPuppetFPS::setGait(int gait) {
    gait_ = gait;
    steering_.running = gait == 1;
}

void HumanPuppetFPS::updateLook(f32 dt) {
    // The behaviours' sight and look (0x100F5A50 / 0x100F6020). The look is rebuilt from the
    // clamped pitch (vt+0xFC, FUN_1007A630: up rotated by the pitch about X, crossed with X),
    // taken into the body's frame, the body turned by the yaw (cos/sin on the X and Y axes),
    // and the look pitched by the command about X, then back to the world.
    core::Mat4 m = matrix();  // the object's matrix (vt+0x3C), turned and set back (vt+0x40), 0x1027F1E0
    const core::Vec3 x = column(m, 0), y = column(m, 1), z = column(m, 2);
    const core::Vec3 upPitched = rotateCW(z, -pitch_, x);
    const core::Vec3 look = core::cross(upPitched, x);
    core::Vec3 local{core::dot(look, x), core::dot(look, y), core::dot(look, z)};
    const f32 c = std::cos(yawCommand_), s = std::sin(yawCommand_);
    const core::Vec3 x2 = y * s + x * c, y2 = y * c - x * s;
    local = rotateCW(local, -pitchCommand_, {1, 0, 0});
    look_ = core::normalize(x2 * local.x + y2 * local.y + z * local.z);
    // The sight steering (0x1027F1E0 -> 0x1027E6E0) turns the body to the commanded sight at once:
    // the walk and run behaviours set their sight's immediate byte (command +0x80, target +0x50),
    // which takes it past the accel and speed limits (+0x168 / +0x16C), with the yaw rate (+0x204,
    // then +0x268) the angle over dt. The up vector would slerp at 0.5 rad/s toward the target's;
    // the player's stays Z.
    setColumn(m, 0, x2);
    setColumn(m, 1, y2);
    object->zd_MatrixSetM44(&m);
    if (move_) move_->dir = y2;  // the target's sight
    yawSpeed_ = dt > 0 ? yawCommand_ / dt : 0.0f;
    yawCommand_ = pitchCommand_ = 0;
    // 0x1007AEC0: the view's pitch, clamped
    f32 p = std::asin(std::fmin(1.0f, std::fmax(-1.0f, look_.z)));
    if (p - lookDown_ < 0.0f) p = lookDown_;
    if (lookUp_ - p < 0.0f) p = lookUp_;
    pitch_ = p;
    // 0x1007AEC0's end: sound global 11 (id 0xA1) is the speed (vt+0xAC, +0x264, last frame's
    // measure), or −|the yaw rate| (vt+0xD0, +0x268) while it's at most 1e-7: the footstep MODEL
    // sets' volume and pitch (docs/player.md, Footsteps)
    f32 v = speed_;
    if (std::fabs(v) <= 1e-07f) v = -std::fabs(yawSpeed_);
    g_AIFunctionTable->SND_InstanceParamSet(-1, 0xA1, v);
}

void HumanPuppetFPS::zd_Update(f32 dt) {
    // The object's DYN (component 2) applied just before, with the speed the steering set last
    // frame. With collision it may put back the old transform's rotation (a contact's matrix is
    // the old transform moved, docs/formats/physics.md 2.4): the old transform is last frame's
    // end, which already has last frame's turn.
    // vt+0x160 (0x10272690): the ground timer, the DYN's ground report with a grace time: 0.1 s
    // while it reports ground, counting down to 0 otherwise. (It also keeps the report's normal
    // and speed, +0x238 / +0x244, which nothing here reads yet.)
    if (g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0)
        groundTimer_ = 0.1f;
    else
        groundTimer_ = std::fmax(0.0f, groundTimer_ - dt);
    // vt+0x6C (0x1007AEC0): the turn and the pitch; then vt+0x78 (0x1007A8A0) the animation's
    // action and its weights, for the action kit (component 9), which applies next, then its
    // callback.
    updateLook(dt);
    animationUpdate(dt);
}

void HumanPuppetFPS::animationUpdate(f32 dt) {
    // 0x1007A8A0: the variations' timer (0x100765B0: no variation is armed, not mirrored), the
    // per-frame request (0x102751A0 -> vt+0x134), then the current action's weights: the speed
    // (+0x264), the gait's maximum speed (vt+0xA4), the actor's stamina
    actions_.request(dt, object);
    PuppetAnimationInputs in;
    in.speed = speed_;
    in.maxSpeed = maxSpeed();
    in.stamina = actor_ ? actor_->stamina() : 1.0f;
    in.restCurve = restCurve_;
    in.runCurve = runCurve_;
    actions_.variablesSet(in);
}

void HumanPuppetFPS::playAction(i32 action, bool b1, bool b2, i32 flags) {
    // vt+0x128 (0x100762D0): 0x10072320 -> Puppet::PlayAction (0x10273710; no other puppet,
    // +0x2DC); then the action's idle variations are armed from m_GenericActionVariations
    // (+0x828 = 0, +0x82C = +0x830 = −1 and the list's delays: not mirrored, docs/deviations.md T15)
    actions_.play(action, b1, b2, flags);
}

void HumanPuppetFPS::callbackActionAfterApply(ai::Model* puppet) {
    // 0x10074AE0 takes the frame's dt from TIME
    static_cast<HumanPuppetFPS*>(puppet)->afterApply(g_AIFunctionTable->TIME_GetDT());
}

void HumanPuppetFPS::afterApply(f32 dt) {
    // 0x10074AE0. The steering (0x1027F580) measures what the DYN did this frame.
    steering_.measure(dyn_);
    if (move_)
        steering_.goTo(*move_, position(), dt);
    else
        steering_.noCommand(dt);
    // (FUN_1027F950 adds pushes such as the soft collision's, FUN_1027F6C0 corrects toward the
    // target's error: neither applies yet)
    if (steering_.mode != Steering::Mode::WallClimbing) steering_.clampToMaxSpeed();
    // 0x1027FAF0: root motion only with puppet flags 0xE000 (scripted moves), then the DYN's
    // values and speed, which it applies next frame
    steering_.applyToDyn(dyn_, dt, object, groundTimer_);
    // (0x10280C20 clears the steering's per-frame pushes.) +0x264, the speed the next frame's
    // animation weights use: the steering's measured speed (+0x500, 0x10074BF2)
    speed_ = steering_.measuredSpeed();
    footsteps(dt);  // 0x10075D60
    ik(dt);
    // CamProp1's world matrix cached at +0x6D8 (SKL_GlobalGet with m_HeadFrame_JointIndex), which
    // the torch reads at the end of the object pass
    if (skeleton_) g_AIFunctionTable->SKL_GlobalGet(skeleton_, headJoint_, &headCache_);
}

void HumanPuppetFPS::ik(f32 dt) {
    // 0x10079530, the first-person IK, on the pose the animation gave (the action kit's apply,
    // just before). Everything is in owner (object) space.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Mat4 spine, cam;
    ai.SKL_OwnerGet(skeleton_, kSpine2, &spine);
    ai.SKL_OwnerGet(skeleton_, headJoint_, &cam);

    // FUN_10077E10: the landing moves the hips, which carry the upper body (the crouch's hips
    // curves go here too; not implemented)
    const bool inAir = ai.DYN_HasGroundReport(dyn_) == 0;
    if (inAir) airTime_ += dt;
    if (landT_ < 0.0f) {
        if (!inAir) {
            // After more than 0.3 s in the air (actor +0xC70, landing reactions, is on)
            if (0.3f < airTime_ && 0.0f < landCoef_) {
                landT_ = 0;
                landCoef_ = evalCurve(landingCoef_, landCoef_, 0.0f);
            }
        } else {
            const f32 vz = steering_.measuredVelocity().z;
            landCoef_ = 0.0f <= vz ? 0.0f : -vz;
        }
    }
    core::Vec3 hips;
    if (0.0f <= landT_) hips.z += evalCurve(landingHips_, landT_, 0.0f) * landCoef_;
    if (!inAir) airTime_ = 0;
    if (std::fabs(hips.x) > 0.001f || std::fabs(hips.y) > 0.001f || std::fabs(hips.z) > 0.001f) {
        // SKL_OwnerTranslationSet(Hips): Spine2 and CamProp1 are under the hips
        spine.at(2, 3) += hips.z;
        cam.at(2, 3) += hips.z;
    }

    // FUN_10078E90: while running, the upper body rolls into turns, about Spine2's forward axis
    f32 target = 0;
    if (gait_ == 1) target = (yawSpeed_ < 0.0f ? -1.0f : 1.0f) * evalCurve(runRollCurve_, std::fabs(yawSpeed_), 0.0f) * -1.0f;
    const f32 maxY = runRollCurve_ ? ai.MTH_FloatCurveMaxYGet(runRollCurve_) : 0.0f;
    roll_ = moveToward(roll_, target, (maxY * dt) / runRollDelay_);
    if (roll_ != 0.0f) {
        const f32 c = std::cos(roll_), s = std::sin(roll_);
        const core::Vec3 sx = column(spine, 0), sz = column(spine, 2);
        core::Mat4 rolled = spine;
        setColumn(rolled, 0, sx * c - sz * s);
        setColumn(rolled, 2, sz * c + sx * s);
        cam = rolled * spine.inverse() * cam;  // CamProp1 rides on Spine2
        spine = rolled;
    }
    // (The rotation lag and strafe tilt that follow move only the arms: 0x10076760 restores
    // CamProp1. It also advances the landing time, below.)

    // The view's pitch: Spine2 turns so that CamProp1 turns about owner X through the camera
    // point (FUN_103000A0 on CamProp1, then Spine2 = Spine2 x CamProp1^-1 x the turned CamProp1),
    // then Spine2 slides forward and down; set into the skeleton (SKL_OwnerSet(Spine2)), it
    // carries the arms, the head and CamProp1 under it, where the camera reads it. [I] The
    // inverse is core::Mat4's (the DLL's FUN_1005F560 is an affine one by cofactors) and the
    // products' arithmetic order isn't the DLL's; the landing's hips and the run roll, which the
    // game sets into the skeleton before (SKL_OwnerTranslationSet(Hips) in 0x10077E10,
    // SKL_OwnerRotationSet(Spine2) in 0x10078E90), reach it only through this set, so the bones
    // below Spine2 don't take the hips' move (docs/deviations.md T20).
    const f32 p = pitch_;  // (× the crouch transition's blend, 1 outside it)
    const f32 c = std::cos(p), s = std::sin(p);
    const core::Mat4 spineInCam = cam.inverse() * spine;  // Spine2 in CamProp1's frame
    for (int axis = 0; axis < 3; axis++) {
        const core::Vec3 a = column(cam, axis);
        setColumn(cam, axis, {a.x, a.y * c - a.z * s, a.y * s + a.z * c});
    }
    spine = cam * spineInCam;
    spine.at(1, 3) -= p * 0.2f;
    spine.at(2, 3) -= (1.0f - c) * 0.2f;
    ai.SKL_OwnerSet(skeleton_, kSpine2, &spine);

    // 0x10076760: the landing curves' clock
    if (0.0f <= landT_) {
        landT_ += dt;
        if ((landingHips_ ? ai.MTH_FloatCurveMaxXGet(landingHips_) : 0.0f) < landT_) landT_ = landCoef_ = -1.0f;
    }
}

}  // namespace rabbids
