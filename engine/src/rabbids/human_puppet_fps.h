#pragma once

#include <optional>

#include "reflx/reflection.h"
#include "core/math.h"
#include "dyn/dyn.h"
#include "rabbids/curves.h"
#include "rabbids/steering.h"
#include "skl/skeleton.h"

namespace cob {
class World;
}

// rabbids::HumanPuppetFPS (size 0x838, registration 0x1007BC20): the first-person body the
// player's actor drives. It owns the steering and the DYN, turns the body (yaw) and the view
// (pitch), and runs the first-person IK that places the camera bone CamProp1.
// docs/player.md: Objects and frame order, Movement, Camera, Collision shape.
namespace rabbids {

class HumanPuppetFPS {
public:
    // puppet: the live puppet's values (Puppet_HM_First($38D)_1.reflx over
    // rabbids_HumanPuppetFPS.rflxi); dyn: its DYN (the fixed part's DYN 0); skeleton: the
    // survivor's (H_M_reg_Skelet.skn).
    HumanPuppetFPS(const reflx::View& puppet, Curves& curves, dyn::Dyn dyn, skl::Skeleton skeleton);

    // Places the object (feet; X right, Y the sight, Z up) and resets the DYN's spheres
    // (0x1007B780).
    void setMatrix(const core::Mat4& m);
    void stopDyn() { dyn_.speedSet({0, 0, 0}); }  // (the viewer's teleport)
    const core::Mat4& matrix() const { return matrix_; }
    core::Vec3 position() const { return {matrix_.at(0, 3), matrix_.at(1, 3), matrix_.at(2, 3)}; }
    core::Vec3 sight() const { return {matrix_.at(0, 1), matrix_.at(1, 1), matrix_.at(2, 1)}; }
    core::Vec3 right() const { return {matrix_.at(0, 0), matrix_.at(1, 0), matrix_.at(2, 0)}; }

    // --- What the actor's behaviours command (the move command, FUN_1025A360 / 1025A590 /
    // 1025A4C0 / 1025B880; the walk and run behaviours 0x100F5A50 / 0x100F6020) ---
    // Walk toward `velocity` (a target one second ahead at its speed).
    void commandMove(core::Vec3 velocity);
    // No move (FUN_1025A5D0, or no behaviour command): the steering slows down.
    void commandStop();
    // Turn the body by `yaw` (rad, counter-clockwise) and the view by `pitch` (rad, up) this frame.
    void commandTurn(f32 yaw, f32 pitch);

    // vt+0x1A0 / +0x1A4: the gait, 1 running (+0x2B0); the steering's maximum speed follows it.
    void setGait(int gait);
    int gait() const { return gait_; }
    // vt+0xA4: the steering's maximum speed.
    f32 maxSpeed() const { return steering_.maxSpeed(); }
    // vt+0xB0: the velocity the DYN measured.
    core::Vec3 velocity() const { return steering_.measuredVelocity(); }
    // vt+0x164 (what the actor's vt+0xCC asks): on the ground, or off it for less than the grace
    // time: the ground timer +0x234 is positive (0x10274000).
    bool onGround() const { return groundTimer_ > 0.0f; }
    // vt+0xC0 / +0xBC: the steering's acceleration scale.
    f32 accelScale() const { return steering_.accelScale; }
    void setAccelScale(f32 s) { steering_.accelScale = s; }
    // Hooks, for the crouch and water (not implemented): +0x6D0 crouch requested, +0x294 depth.
    bool crouched() const { return false; }
    f32 waterDepth() const { return 0.0f; }

    // --- The frame ---
    // The puppet object's turn in the object pass (0x601010 -> 0x63D530: its components apply in
    // list order, and 0x102BC930 puts the DYN at 2, the AI at 3 and the action kit at 9):
    // 1. the DYN moves the body with the speed the steering set last frame (0x74DA20 -> 0x7BEC80);
    // 2. the AI update (vt+0x1C -> vt+0x4C, 0x10271390): the body turns to the commanded sight at
    //    once and the view's pitch follows the look (0x1007AEC0);
    // 3. the action kit's Callback_Action_AfterApply (0x10074AE0): the steering, what it pushes
    //    into the DYN for the next frame (0x1027F580, 0x1027FB50), then the IK (0x10079530).
    // docs/player.md, Objects and frame order.
    void update(f32 dt, const cob::World* world);
    // The end of the frame, after the camera: the world's old := current (0x610BE0), which the
    // next DYN apply sweeps from. It has the turn, which came after the DYN.
    void frameEnd() { dyn_.frameEnd(matrix_); }

    // SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex): CamProp1's world matrix (0x10074C50),
    // after the IK. Columns: X right, Y the view direction, Z up; translation: the eye.
    core::Mat4 headFrame() const { return matrix_ * headOwner_; }

    f32 groundTimer() const { return groundTimer_; }  // +0x234
    f32 airTime() const { return airTime_; }  // +0x734
    f32 landingTime() const { return landT_; }  // +0x728: the landing curves' time, −1 when none
    f32 pitch() const { return pitch_; }   // +0x6A0
    f32 roll() const { return roll_; }     // +0x738
    f32 yawSpeed() const { return yawSpeed_; }  // +0x268
    const Steering& steering() const { return steering_; }
    const dyn::Dyn& dyn() const { return dyn_; }

private:
    void updateLook(f32 dt);   // the AI update's turn and pitch (0x1007AEC0)
    void afterApply(f32 dt, const cob::World* world);  // 0x10074AE0
    void ik(f32 dt);

    Steering steering_;
    dyn::Dyn dyn_;
    skl::Skeleton skeleton_;
    core::Mat4 matrix_;

    // Tuning
    f32 lookUp_ = 0, lookDown_ = 0;           // m_View_VerticalLookAtMax_Up / _Down (rad)
    const k3d::Curve* runRollCurve_ = nullptr;  // m_IK_RunRollEffect_AngleFromRotationSpeed
    f32 runRollDelay_ = 0;                    // m_IK_RunRollEffect_DelayToReachMaxAngleFromZero
    const k3d::Curve* landingCoef_ = nullptr;  // m_IK_Landing_CoefCurve
    const k3d::Curve* landingHips_ = nullptr;  // m_IK_Landing_HipsCurve

    // The bind pose (the animation's pose until animations exist), in owner space
    int camBone_ = -1, spineBone_ = -1;
    core::Mat4 camBind_, spineBind_;
    core::Mat4 headOwner_;  // CamProp1 after the IK

    // Commands
    std::optional<SteeringTarget> move_;
    core::Vec3 look_;       // the commanded look direction (+0x8C), world space
    f32 yawCommand_ = 0, pitchCommand_ = 0;

    // State
    int gait_ = 0;          // +0x2B0
    f32 groundTimer_ = 0;   // +0x234: 0.1 s while the DYN reports ground, then counts down (0x10272690)
    f32 pitch_ = 0;         // +0x6A0
    f32 yawSpeed_ = 0;      // +0x268
    f32 roll_ = 0;          // +0x738
    f32 landT_ = -1;        // +0x728: the landing curves' time, -1 when not landing
    f32 landCoef_ = -1;     // +0x730: the fall speed, then Landing_Coef of it
    f32 airTime_ = 0;       // +0x734
};

}  // namespace rabbids
