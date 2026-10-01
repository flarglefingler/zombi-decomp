#pragma once

#include <optional>
#include <vector>

#include "core/math.h"
#include "rabbids/human_puppet.h"
#include "rabbids/soft_col.h"
#include "rabbids/steering.h"
#include "reflx/reflection.h"

// rabbids::HumanPuppetFPS (size 0x838, registration 0x1007BC20; base rabbids::HumanPuppet, and so
// rabbids::Puppet, rabbids/puppet.h): the first-person body the
// player's actor drives, the AI of the puppet object (the survivor template's copy with the
// fixed part's modifiers, 0x102BC930). It keeps the steering, turns the body (yaw) and the view
// (pitch), pushes the steering into the object's DYN and runs the first-person IK that places the
// camera bone CamProp1 in the object's skeleton. docs/player.md: Objects and frame order,
// Movement, Camera, Collision shape.
namespace rabbids {

class GenericActionMap;
class PlayableActor;

class HumanPuppetFPS final : public HumanPuppet {
public:
    static constexpr const char* kClassName = "rabbids::HumanPuppetFPS";

    // The live puppet's values (Puppet_HM_First($38D)_1.reflx over rabbids_HumanPuppetFPS.rflxi).
    explicit HumanPuppetFPS(const reflx::View& puppet);

    // vt+0x14 (0x1007B560): the object's skeleton (component 6) and DYN (21), the after-apply
    // callback hooked onto its action kit, the sound helper on its object's sound kits (the base's
    // 0x10275DC0), the DYN's spheres (0x1007B780).
    void zd_Init() override;

    // vt+0x1C (0x10251910): vt+0x48 (0x10071BE0: the update's delegate), then vt+0x4C
    // (0x10271390): the ground timer, the turn and the pitch, then the animation's action and
    // weights (vt+0x78).
    void zd_Update(f32 dt) override;

    // --- Footsteps (human_puppet_fps_footsteps.cpp; docs/player.md, Footsteps) ---
    // 0x10075D60 (the after-apply callback, after the steering): the speed-timed steps and their
    // foley, the scuffs of turning in place.
    void footsteps(f32 dt);
    // The walk behaviour's first move (0x10100CC0 writes +0x7B8 = 10000 and +0x7BC = 1): a step
    // on the next frame, without its foley.
    void footstepForce() {
        stepTime_ = 10000.0f;
        foleyDone_ = true;
    }

    // The actor it's the puppet of (+0xBC, Puppet::setActor 0x10274B00): the player's
    PlayableActor* actor() const;

    // vt+0x128 (0x100762D0): plays a kit action (Puppet::PlayAction, rabbids/puppet_actions.h).
    void playAction(i32 action, bool b1, bool b2, i32 flags) override;
    // vt+0x144 (0x10074D10): the first-person puppets' generic-action map (global map 9), filled
    // once from the kit.
    static GenericActionMap* genericActionsGet(zd_MDF* kit);
    // vt+0x108 (0x1007A720): the look (+0x6A8) and its up (+0x6B4) set, and the pitch (+0x6A0), as
    // they are (the look isn't marked to be rebuilt)
    void lookSet(core::Vec3 look, core::Vec3 up, f32 pitch);
    // The steering's control bits (+0x1AC; bit 2 the ladder's: no DYN, the object moved by the
    // velocity), through the steering (vt+0xD4)
    void steeringControlSet(u32 set, u32 clear) { steering_.controlBits = (steering_.controlBits | set) & ~clear; }
    // vt+0xD8 (0x1007A850): placed by a target block: 0x10072BF0 -> 0x10275080 (the sight and
    // banking, object vt+0x30; the position as a move from the old one, OBJ_OldPosGet,
    // OBJ_PosSetCut and vt+0x1C, or placed with its +0x51; the object's MOTION bodies moved, not
    // mirrored; the target the block), the steering's reset (0x10282410), the head frame cached
    void place(const SteeringTarget& cmd) override;
    // vt+0x14C (0x1007B210): the first-person depth range (draw mask 0x100) set or cleared on the
    // visuals of the table's shape objects (VIS_DrawMaskSet), or on the object's own without a
    // table (0x10275430). The weapon's raising sets it, the lowering's end clears it: with the
    // weapon put away the body draws at its true depth (behind a ladder's rungs).
    void depthRangeSet(bool on);
    // vt+0xD4 -> the steering's +0x23D: this frame, no ground snap nor gravity
    void steeringNoGravityFrame() { steering_.noGravityFrame = true; }

    // Places the object (feet; X right, Y the sight, Z up), placed rather than moved
    // (OBJ_PosSetCut): the spawn's transform.
    void setMatrix(const core::Mat4& m);
    void stopDyn();  // (the viewer's teleport)
    // vt+0xFC (0x10076670): the look direction (+0x6A8), rebuilt from the pitch when it changed
    // (0x1007A630: up pitched about the body's X, crossed with X).
    core::Vec3 look() override;

    // vt+0x64 (0x10071CC0): the current action's animations crossed signals of `list` this frame
    // (ACT_CurNumSignalsGet > 0).
    bool signalNow(i64 list) const override;
    // vt+0x1A0 (0x1007A5F0): the gait (HumanPuppet +0x2B0), 1 running; the steering's maximum speed
    // follows it.
    void setGait(int gait);
    // vt+0xA4: the steering's maximum speed.
    f32 maxSpeed() const { return steering_.maxSpeed(); }
    // vt+0xB0: the velocity the DYN measured.
    core::Vec3 velocity() const { return steering_.measuredVelocity(); }
    // vt+0xC0 / +0xBC: the steering's acceleration scale.
    f32 accelScale() const { return steering_.accelScale; }
    void setAccelScale(f32 s) { steering_.accelScale = s; }

    // --- The crouch (human_puppet_fps_crouch.cpp; docs/player.md, Crouch) ---
    // vt+0x168 (0x10075CD0): crouch (+0x6D0), the headroom flags cleared (+0x6D2, +0x6D3).
    void requestCrouch() {
        crouchRequested_ = true;
        canStand_ = false;
        standTest_ = false;
    }
    // vt+0x16C (0x10075D50): stand up (+0x6D0 = 0), which the IK applies when there's headroom.
    void requestStand() { crouchRequested_ = false; }
    // vt+0x170 (0x10075D40): the IK tests the headroom every frame while crouched (+0x6D3).
    void standTestRequest() { standTest_ = true; }
    // vt+0x174 (0x10075CF0): the last headroom test passed (+0x6D2).
    bool canStand() const { return canStand_; }
    // vt+0x1C8 (0x1007A5C0) / vt+0x1CC: the view mode (+0x6C4; 2 while an interaction's action has
    // signal list 1009), whose change blends the IK's pitch over `time` s (+0x6C8, +0x6CC).
    void viewModeSet(i32 mode, f32 time);
    i32 viewMode() const { return viewMode_; }
    bool crouchRequested() const { return crouchRequested_; }  // +0x6D0
    bool crouchApplied() const { return crouchApplied_; }      // +0x6D1
    f32 crouchTime() const { return crouchT_; }                // +0x72C

    // SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex): CamProp1's world matrix (vt+0x15C,
    // 0x10074C50), after the IK. Columns: X right, Y the view direction, Z up; translation: the eye.
    core::Mat4 headFrame() const;
    // vt+0xF4 (0x10076690): the same matrix as the end of the after-apply callback cached it
    // (+0x6D8), which the torch follows.
    const core::Mat4& headFrameCached() const { return headCache_; }
    // vt+0x94 (0x10072400): the puppet of a kind (0: this one; 1 first person, 2 third person):
    // this one when it's its kind (+0x288), else its other puppet's (+0x2DC), none without one.
    // [I] This puppet is the first-person one (+0x288 = 1, from SetupPuppets' camera mode,
    // 0x100E47B0, not traced) and has no other.
    const HumanPuppetFPS* puppetOfType(int type) const { return type == 0 || type == kind_ ? this : nullptr; }
    Puppet* puppetOfKind(int kind) override { return kind == 0 || kind == kind_ ? this : nullptr; }
    // vt+0x184 (0x1007A840): a shot was fired (+0x75C; [I] its reader, the recoil's, isn't mirrored)
    void shotFeedbackSet() { shotFeedback_ = true; }
    // vt+0x190 (0x10074960): the kit merge (rabbids/human_puppet_fps.cpp)
    void kitMerge();

    f32 airTime() const { return airTime_; }  // +0x734
    f32 landingTime() const { return landT_; }  // +0x728: the landing curves' time, −1 when none
    f32 pitch() const { return pitch_; }   // +0x6A0
    f32 roll() const { return roll_; }     // +0x738
    const Steering& steering() const { return steering_; }
    // vt+0xE0: the soft collision (the interactions' enters and exits exclude bits 2 and 4 with
    // 0x100130C0)
    sharedLib::SoftCol& softCol() { return softCol_; }
    sharedLib::SoftCol* softColGet() override { return &softCol_; }

private:
    // Callback_Action_AfterApply (0x10073C00 -> 0x10074AE0): after the action kit's apply, the
    // steering, what it pushes into the DYN for the next frame (0x1027F580, 0x1027FB50), then the
    // IK (0x10079530).
    static void callbackActionAfterApply(ai::Model* puppet);
    void afterApply(f32 dt);
    void updateLook(f32 dt);   // the AI update's turn and pitch (vt+0x6C, 0x1007AEC0)
    void animationUpdate(f32 dt);  // vt+0x78 (0x1007A8A0)
    void ik(f32 dt);
    // human_puppet_fps_crouch.cpp: 0x10077E10's crouch part (the switch and the headroom test,
    // the ZDMs, the hips curves), added to `hips`
    void crouchUpdate(core::Vec3& hips);
    // 0x10076760's crouch part: the arms' (Spine2's) offset by the camera curves, then the clock
    void crouchClock(f32 dt, core::Vec3& armsOffset);
    // The headroom test (0x10077E10, 0x10062230 / 0x10064DA0): a 0.35 m sphere swept from 0.4 m to
    // the head's centre over the feet, against what query mask 2 sees: blocked when it hits before
    // 0.9 of the way
    bool headroomBlocked();
    // FUN_10075D00: the procedural crouch's hips and arms apply (no signal list 6009, no custom
    // flag 0x40, not action 267 GRAB_CROUCH_ESCAPE)
    bool crouchAllowed() const;
    // vt+0x54 (0x10074860 -> 0x10071D10 -> Puppet 0x10271420: the animation's sound signals,
    // puppet_signals.cpp), then the lower body's
    void signals() override {
        signalsPlay();
        cameraSignals();
        lowerBodyUpdate();
    }
    // 0x10071D10's list 4001, after the base's signals: each of its signals that begins (flag 1)
    // sets the player's camera's death flag to its id being non-zero (0x10191E10). [I] The list's
    // neighbours there (0x1772, 0x3F5, 0x177D, 0x3F4, 0x177B, 0x1774) aren't mirrored
    void cameraSignals();
    // vt+0x54's own part (0x10074860, after the base's signals; human_puppet_fps_lower_body.cpp):
    // the outfit's lower body shown or hidden by the animation (signal list 6000) or the action's
    // custom flag 0x10
    void lowerBodyUpdate();
    bool lowerBodyShown_ = false;  // +0x824

    Steering steering_;            // +0x304
    sharedLib::SoftCol softCol_;   // +0x548 m_SoftCol (vt+0xE0 hands it to the behaviours)

    // Tuning
    i64 headJoint_ = 0;                        // m_HeadFrame_JointIndex (+0x56C): CamProp1's hash
    f32 lookUp_ = 0, lookDown_ = 0;           // m_View_VerticalLookAtMax_Up / _Down (rad)
    zd_MTH_tt_Curve* runRollCurve_ = nullptr;  // m_IK_RunRollEffect_AngleFromRotationSpeed
    f32 runRollDelay_ = 0;                    // m_IK_RunRollEffect_DelayToReachMaxAngleFromZero
    f32 rotationBlend_ = 0;                   // +0x654 m_IK_Rotation_Blend
    f32 freeLookYawIk_ = 0, freeLookPitchIk_ = 0;  // +0x73C / +0x740: the free look's yaw and pitch, blended
    zd_MTH_tt_Curve* landingCoef_ = nullptr;   // m_IK_Landing_CoefCurve
    zd_MTH_tt_Curve* landingHips_ = nullptr;   // m_IK_Landing_HipsCurve
    zd_MTH_tt_Curve* restCurve_ = nullptr;     // m_Animation_StaminaBlendFilter_Resting (+0x688)
    zd_MTH_tt_Curve* runCurve_ = nullptr;      // m_Animation_StaminaBlendFilter_Running (+0x680)
    zd_MTH_tt_Curve* stepDelayCurve_ = nullptr;  // m_Footsteps_DelayToPlayFSFromSpeed (+0x570)
    f32 foleyDelay_ = 0;                       // m_Footsteps_FolleyDelay (+0x578)
    u8 scuffFrequency_ = 0;                    // m_SpinningTopFootsteps_ScuffFrequency (+0x57C)
    zd_MTH_tt_Curve* spinDelayCurve_ = nullptr;  // m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed (+0x580)
    // The crouch's curves, X / Y / Z each (+0x5A8, +0x5C0, +0x5D8, +0x5F0)
    zd_MTH_tt_Curve* upCamera_[3] = {};    // m_IK_CrouchingUp_CameraCurve
    zd_MTH_tt_Curve* downCamera_[3] = {};  // m_IK_CrouchingDown_CameraCurve
    zd_MTH_tt_Curve* upHips_[3] = {};      // m_IK_CrouchingUp_HipsCurve
    zd_MTH_tt_Curve* downHips_[3] = {};    // m_IK_CrouchingDown_HipsCurve


    // The look (+0x6A8, dirty +0x6A4)
    core::Vec3 look_{0, 1, 0};
    bool lookDirty_ = true;

    // The DYN's spheres (0x1007B780): head +0x7E8.., torso +0x7FC.., feet +0x810..
    struct Zdm {
        i64 index = 0;
        f32 radius = 0;
        core::Vec3 centre;
    };
    Zdm head_{1, 0.35f, {0, 0, 1.4f}}, torso_{2, 0.35f, {0, 0, 0.9f}}, feet_{0, 0.4f, {0, 0, 0.4f}};
    // The crouch (+0x6D0..+0x6D3, +0x72C; the constructor 0x10073C30: applied 0, can stand 1)
    bool crouchRequested_ = false;  // +0x6D0
    bool crouchApplied_ = false;    // +0x6D1
    bool canStand_ = true;          // +0x6D2
    bool standTest_ = false;        // +0x6D3
    f32 crouchT_ = 0;               // +0x72C


    // Footsteps (the init 0x1007B560)
    f32 stepTime_ = 0;       // +0x7B8
    bool foleyDone_ = true;  // +0x7BC
    bool stepRight_ = false; // +0x7BD: the next step's side
    f32 spinTime_ = 0;       // +0x7C0
    u8 scuffCount_ = 0;      // +0x7C4: steps left before the next scuff (the frequency at the init)

    bool shotFeedback_ = false;  // +0x75C
    // State (the puppet's kind, +0x288, is 1: first person)
    core::Mat4 headCache_;  // +0x6D8
    f32 pitch_ = 0;         // +0x6A0
    i32 viewMode_ = 0;      // +0x6C4
    f32 freeLookYaw_ = 0;   // +0x6C0: in view mode 1, the angle from the horizontal look to the sight (0x1007AEC0)
    f32 viewModeTime_ = 0;  // +0x6C8
    f32 viewBlend_ = 0;     // +0x6CC
    f32 roll_ = 0;          // +0x738
    f32 landT_ = -1;        // +0x728: the landing curves' time, -1 when not landing
    f32 landCoef_ = -1;     // +0x730: the fall speed, then Landing_Coef of it
    f32 airTime_ = 0;       // +0x734
};

}  // namespace rabbids
