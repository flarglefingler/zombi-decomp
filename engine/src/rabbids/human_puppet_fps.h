#pragma once

#include <optional>

#include "abi/ai_model.h"
#include "core/math.h"
#include "rabbids/puppet_actions.h"
#include "rabbids/sound_kit_player.h"
#include "rabbids/steering.h"
#include "reflx/reflection.h"

// rabbids::HumanPuppetFPS (size 0x838, registration 0x1007BC20): the first-person body the
// player's actor drives, the AI of the puppet object (the survivor template's copy with the
// fixed part's modifiers, 0x102BC930). It keeps the steering, turns the body (yaw) and the view
// (pitch), pushes the steering into the object's DYN and runs the first-person IK that places the
// camera bone CamProp1 in the object's skeleton. docs/player.md: Objects and frame order,
// Movement, Camera, Collision shape.
namespace rabbids {

class PlayableActor;

class HumanPuppetFPS final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::HumanPuppetFPS";

    // The live puppet's values (Puppet_HM_First($38D)_1.reflx over rabbids_HumanPuppetFPS.rflxi).
    explicit HumanPuppetFPS(const reflx::View& puppet);

    // vt+0x14 (0x1007B560): the object's skeleton (component 6) and DYN (21), the after-apply
    // callback hooked onto its action kit, the sound helper on its object's sound kits (the base's
    // 0x10275DC0), the DYN's spheres (0x1007B780).
    void zd_Init() override;

    // 0x10274DE0 (what the actor's vt+0x98 reaches): plays bank item `item` of the kit of rank
    // `kitRank` (0 the effects, PC_Gen_Sfx; 1 the voice) into `list` with the sound helper
    // (+0x148), following this object, then sets instance parameter 10 (id 0x78) on the list from
    // +0x270. docs/player.md, How the player plays a sound.
    i32 playSound(i32 item, zd_SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank);
    // vt+0x1C -> vt+0x4C (0x10271390): the ground timer, the turn and the pitch, then the
    // animation's action and weights (vt+0x78).
    void zd_Update(f32 dt) override;

    // 0x10274B00: the actor it's the puppet of (+0xBC); the object runs right after the actor's
    // (its apply rank is the actor's + 1).
    void setActor(PlayableActor* actor);

    // vt+0x128 (0x100762D0): plays a kit action (Puppet::PlayAction, rabbids/puppet_actions.h).
    void playAction(i32 action, bool b1, bool b2, i32 flags);
    // The actions (+0xE4..+0x21C): the requested action (+0xE8) and its end callback.
    PuppetActions& actions() { return actions_; }
    const PuppetActions& actions() const { return actions_; }

    // Places the object (feet; X right, Y the sight, Z up), placed rather than moved
    // (OBJ_PosSetCut): the spawn's transform.
    void setMatrix(const core::Mat4& m);
    void stopDyn();  // (the viewer's teleport)
    core::Mat4 matrix() const;
    core::Vec3 position() const { return object->zd_PosGet(); }
    core::Vec3 sight() const;
    core::Vec3 right() const;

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

    f32 groundTimer() const { return groundTimer_; }  // +0x234
    f32 airTime() const { return airTime_; }  // +0x734
    f32 landingTime() const { return landT_; }  // +0x728: the landing curves' time, −1 when none
    f32 pitch() const { return pitch_; }   // +0x6A0
    f32 roll() const { return roll_; }     // +0x738
    f32 yawSpeed() const { return yawSpeed_; }  // +0x268
    f32 animationSpeed() const { return speed_; }  // +0x264
    const Steering& steering() const { return steering_; }

private:
    // Callback_Action_AfterApply (0x10073C00 -> 0x10074AE0): after the action kit's apply, the
    // steering, what it pushes into the DYN for the next frame (0x1027F580, 0x1027FB50), then the
    // IK (0x10079530).
    static void callbackActionAfterApply(ai::Model* puppet);
    void afterApply(f32 dt);
    void updateLook(f32 dt);   // the AI update's turn and pitch (0x1007AEC0)
    void animationUpdate(f32 dt);  // vt+0x78 (0x1007A8A0)
    void ik(f32 dt);

    Steering steering_;
    zd_MDF* dyn_ = nullptr;        // +0x1F8
    zd_MDF* skeleton_ = nullptr;   // +0x1FC
    PuppetActions actions_;        // +0xE4 (the action kit)..+0x21C
    PlayableActor* actor_ = nullptr;  // +0xBC

    // Tuning
    i64 headJoint_ = 0;                        // m_HeadFrame_JointIndex (+0x56C): CamProp1's hash
    f32 lookUp_ = 0, lookDown_ = 0;           // m_View_VerticalLookAtMax_Up / _Down (rad)
    zd_MTH_tt_Curve* runRollCurve_ = nullptr;  // m_IK_RunRollEffect_AngleFromRotationSpeed
    f32 runRollDelay_ = 0;                    // m_IK_RunRollEffect_DelayToReachMaxAngleFromZero
    zd_MTH_tt_Curve* landingCoef_ = nullptr;   // m_IK_Landing_CoefCurve
    zd_MTH_tt_Curve* landingHips_ = nullptr;   // m_IK_Landing_HipsCurve
    zd_MTH_tt_Curve* restCurve_ = nullptr;     // m_Animation_StaminaBlendFilter_Resting (+0x688)
    zd_MTH_tt_Curve* runCurve_ = nullptr;      // m_Animation_StaminaBlendFilter_Running (+0x680)

    // Commands
    std::optional<SteeringTarget> move_;
    core::Vec3 look_;       // the commanded look direction (+0x8C), world space
    f32 yawCommand_ = 0, pitchCommand_ = 0;

    // Sounds (the base's constructor 0x102708B0 and init 0x10275DC0)
    zd_SoundKitPlayer sounds_;          // +0x148
    zd_SoundInstanceList ownSounds_{{0}, 0};  // +0x1B4 (one slot, 0)
    bool soundsAlways_ = true;          // +0x1C8: plays into its own list too
    i32 followMode_ = 0;                // +0x1CC: nonzero, each play follows the object with it
    bool soundParam10_ = false;         // +0x270: instance parameter 10 after each play (1 or 0)
    i32 recordedItem_ = -1;             // +0x1E4: the item whose instance +0x1EC keeps
    i32 recordedInstance_ = -1;         // +0x1EC

    // State
    int kind_ = 1;          // +0x288: first person
    core::Mat4 headCache_;  // +0x6D8
    int gait_ = 0;          // +0x2B0
    f32 groundTimer_ = 0;   // +0x234: 0.1 s while the DYN reports ground, then counts down (0x10272690)
    f32 speed_ = 0;         // +0x264: the steering's measured speed, for the animation weights
    f32 pitch_ = 0;         // +0x6A0
    f32 yawSpeed_ = 0;      // +0x268
    f32 roll_ = 0;          // +0x738
    f32 landT_ = -1;        // +0x728: the landing curves' time, -1 when not landing
    f32 landCoef_ = -1;     // +0x730: the fall speed, then Landing_Coef of it
    f32 airTime_ = 0;       // +0x734
};

}  // namespace rabbids
