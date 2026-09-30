#include "rabbids/human_puppet_fps.h"

#include <cmath>

#include "core/log.h"
#include "rabbids/tuning.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {

constexpr u32 kSpine2 = 0x1630ABF4;  // the bone the IK turns (0x10079530, 0x10078E90)

core::Vec3 column(const core::Mat4& m, int c) { return {m.at(0, c), m.at(1, c), m.at(2, c)}; }
void setColumn(core::Mat4& m, int c, core::Vec3 v) {
    m.at(0, c) = v.x;
    m.at(1, c) = v.y;
    m.at(2, c) = v.z;
}

}  // namespace

HumanPuppetFPS::HumanPuppetFPS(const ai::View& puppet, Curves& curves, dyn::Dyn dyn, skl::Skeleton skeleton)
    : dyn_(std::move(dyn)), skeleton_(std::move(skeleton)) {
    Tuning t(puppet, "rabbids::HumanPuppetFPS");
    steering_.load(puppet.structField("m_Steering"), curves);
    lookUp_ = t.f("m_View_VerticalLookAtMax_Up");
    lookDown_ = t.f("m_View_VerticalLookAtMax_Down");
    runRollCurve_ = curves.get(t.key("m_IK_RunRollEffect_AngleFromRotationSpeed"));
    runRollDelay_ = t.f("m_IK_RunRollEffect_DelayToReachMaxAngleFromZero");
    landingCoef_ = curves.get(t.key("m_IK_Landing_CoefCurve"));
    landingHips_ = curves.get(t.key("m_IK_Landing_HipsCurve"));
    // The camera bone: m_HeadFrame_JointIndex, a bone name hash (CamProp1)
    const u32 head = t.u("m_HeadFrame_JointIndex");
    camBone_ = skeleton_.find(head);
    spineBone_ = skeleton_.find(kSpine2);
    if (camBone_ < 0 || spineBone_ < 0)
        throw core::LoadError(core::format("HumanPuppetFPS: the skeleton has no bone %08X or Spine2", head));
    camBind_ = skeleton_.ownerBind(camBone_);
    spineBind_ = skeleton_.ownerBind(spineBone_);
    headOwner_ = camBind_;
    if (dyn_.zdmCount() < 3) throw core::LoadError("HumanPuppetFPS: the DYN has fewer than three spheres");
}

void HumanPuppetFPS::setMatrix(const core::Mat4& m) {
    matrix_ = m;
    dyn_.cut();  // placed, not moved: the DYN sweeps from here next time (OBJ_PosSetCut)
    look_ = sight();
    // 0x1007B780: the feet, head and torso spheres' centres, and ten iterations
    dyn_.zdmLocalPosSet(0, {0, 0, 0.4f});
    dyn_.zdmLocalPosSet(1, {0, 0, 1.4f});
    dyn_.zdmLocalPosSet(2, {0, 0, 0.9f});
    dyn_.maxRecSet(10);
}

void HumanPuppetFPS::commandMove(core::Vec3 velocity) {
    // A relative move (FUN_1025A840 case 2): the target is the velocity one second ahead
    SteeringTarget t;
    const f32 speed = core::length(velocity);
    t.pos = position() + velocity;
    t.dir = speed > 0 ? velocity * (1.0f / speed) : sight();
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
    const core::Vec3 x = right(), y = sight(), z = column(matrix_, 2);
    const core::Vec3 upPitched = rotateCW(z, -pitch_, x);
    const core::Vec3 look = core::cross(upPitched, x);
    core::Vec3 local{core::dot(look, x), core::dot(look, y), core::dot(look, z)};
    const f32 c = std::cos(yawCommand_), s = std::sin(yawCommand_);
    const core::Vec3 x2 = y * s + x * c, y2 = y * c - x * s;
    local = rotateCW(local, -pitchCommand_, {1, 0, 0});
    look_ = core::normalize(x2 * local.x + y2 * local.y + z * local.z);
    // The body faces the new sight at once (the sight steering, FUN_1027E6E0) [I: immediate]
    setColumn(matrix_, 0, x2);
    setColumn(matrix_, 1, y2);
    yawSpeed_ = dt > 0 ? yawCommand_ / dt : 0.0f;
    yawCommand_ = pitchCommand_ = 0;
    // 0x1007AEC0: the view's pitch, clamped
    f32 p = std::asin(std::fmin(1.0f, std::fmax(-1.0f, look_.z)));
    if (p - lookDown_ < 0.0f) p = lookDown_;
    if (lookUp_ - p < 0.0f) p = lookUp_;
    pitch_ = p;
}

void HumanPuppetFPS::update(f32 dt) {
    updateLook(dt);
    // The steering (0x1027F580)
    steering_.measure(dyn_);
    if (move_)
        steering_.goTo(*move_, position(), dt);
    else
        steering_.noCommand(dt);
    // (FUN_1027F950 adds pushes such as the soft collision's, FUN_1027F6C0 corrects toward the
    // target's error: neither applies yet)
    if (steering_.mode != Steering::Mode::WallClimbing) steering_.clampToMaxSpeed();
    // 0x1027FAF0: root motion only with puppet flags 0xE000 (scripted moves), then the DYN
    steering_.applyToDyn(dyn_, dt);
    ik(dt);
}

void HumanPuppetFPS::applyDyn(f32 dt, const cob::World* world) {
    // The DYN moves the body and, in several paths (a tiny move, a contact's matrix, exhausted
    // iterations), puts back the rotation of its old transform, which would undo this frame's turn.
    // In the game the controlled actor (no DYN) holds the heading and the puppet follows it after
    // the apply pass; here they share one matrix (deviations.md T6), so the heading is put back
    // after the apply. The player's spheres all sit on the vertical axis, so the rotation doesn't
    // change what they collide with.
    const core::Mat4 before = matrix_;
    dyn_.apply(dt, matrix_, world);
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) matrix_.at(r, c) = before.at(r, c);
}

void HumanPuppetFPS::ik(f32 dt) {
    // 0x10079530, the first-person IK, on the pose the animation gave (the bind pose until
    // animations are decoded). Everything is in owner (object) space.
    core::Mat4 spine = spineBind_, cam = camBind_;

    // FUN_10077E10: the landing moves the hips, which carry the upper body (the crouch's hips
    // curves go here too; not implemented)
    const bool inAir = !dyn_.hasGroundReport();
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
    const f32 maxY = runRollCurve_ ? runRollCurve_->maxY : 0.0f;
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
    // point (FUN_103000A0), then Spine2 slides forward and down, carrying the camera
    const f32 p = pitch_;  // (× the crouch transition's blend, 1 outside it)
    const f32 c = std::cos(p), s = std::sin(p);
    for (int axis = 0; axis < 3; axis++) {
        const core::Vec3 a = column(cam, axis);
        setColumn(cam, axis, {a.x, a.y * c - a.z * s, a.y * s + a.z * c});
    }
    cam.at(1, 3) -= p * 0.2f;
    cam.at(2, 3) -= (1.0f - c) * 0.2f;
    headOwner_ = cam;

    // 0x10076760: the landing curves' clock
    if (0.0f <= landT_) {
        landT_ += dt;
        if ((landingHips_ ? landingHips_->maxX : 0.0f) < landT_) landT_ = landCoef_ = -1.0f;
    }
}

}  // namespace rabbids
