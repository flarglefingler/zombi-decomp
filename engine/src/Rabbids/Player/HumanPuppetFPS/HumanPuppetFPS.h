#pragma once

#include <optional>
#include <vector>

#include "Abi/UserManager.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Puppet/Steering.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::HumanPuppetFPS (size 0x838, registration 0x1007BC20; base rabbids::HumanPuppet, and so
// rabbids::Puppet, Rabbids/Puppet/Puppet.h): the first-person body the
// player's actor drives, the AI of the puppet object (the survivor template's copy with the
// fixed part's modifiers, 0x102BC930). It keeps the steering, turns the body (yaw) and the view
// (pitch), pushes the steering into the object's DYN and runs the first-person IK that places the
// camera bone CamProp1 in the object's skeleton. docs/player.md: Objects and frame order,
// Movement, Camera, Collision shape.
namespace Rabbids {

class GenericActionMap;
class PlayableActor;

class HumanPuppetFPS final : public HumanPuppet {
public:
    // vt+0x138 (0x10076000): the loot action supplies the approach distance.
    void interactionFrameAdjust(Gear::Mat4& frame, i32 action) const override {
        HumanPuppet::interactionFrameAdjust(frame, action, kLootAction);
    }

    // The kit action (0x151) whose approach distance the interaction frame takes (vt+0x138, 0x10076000)
    static constexpr i32 kLootAction = 0x151;

    static constexpr const char* kClassName = "rabbids::HumanPuppetFPS";

    // The live puppet's values (Puppet_HM_First($38D)_1.reflx over rabbids_HumanPuppetFPS.rflxi).
    explicit HumanPuppetFPS(const reflx::View& puppet);

    // vt+0x10 (0x10276570, the base Puppet's: the vtable's slot 0x10322B08 names it): the category
    // tree, the draw mask bit 0x1000000 cleared, the ground timer 0.1 s, the speeds 0
    void reset() override { puppetReset(); }

    // vt+0x14 (0x1007B560): the object's skeleton (component 6) and DYN (21), the after-apply
    // callback hooked onto its action kit, the sound helper on its object's sound kits (the base's
    // 0x10275DC0), the DYN's spheres (0x1007B780).
    void init() override;

    // vt+0x18 (0x1007B520): (0x101FFEF0: nothing) BeforeDestroy_CB on its AI modifier, the
    // listener (+0x300, vtable 0x10322D00) on event 0x2000 (the object pass's end). [I] The
    // BeforeDestroy_CB's body isn't mirrored: the destructor takes the listener out
    void start() override;
    ~HumanPuppetFPS();

    // vt+0x1C (0x10251910): vt+0x48 (0x10071BE0: the update's delegate), then vt+0x4C
    // (0x10271390): the ground timer, the turn and the pitch, then the animation's action and
    // weights (vt+0x78).
    void update(f32 dt) override;

    // --- Footsteps (HumanPuppetFPSMotion.cpp; docs/player.md, Footsteps) ---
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

    // vt+0x60 (0x100747E0): a list-7000 signal (the ladder's rungs) with id 0 queues the actor's
    // m_Rumble_Default; the first-person puppet's vt+0x5C is the Puppet's nothing (0x1019F8A0)
    void rumbleSignal(i32 id) override;

    // vt+0x58 (0x100746F0): a list-4000 signal's id 0x69 (the first-person grab's crunch)
    void effectSpawnSignal(i32 id) override;

    // vt+0x128 (0x100762D0): plays a kit action (Puppet::PlayAction, Rabbids/Puppet/PuppetActions.h).
    void playAction(i32 action, bool b1, bool b2, i32 flags) override;

    // vt+0x144 (0x10074D10): the first-person puppets' generic-action map (global map 9), filled
    // once from the kit.
    static GenericActionMap* genericActionsGet(MDF* kit);

    // vt+0x108 (0x1007A720): the look (+0x6A8) and its up (+0x6B4) set, and the pitch (+0x6A0), as
    // they are (the look isn't marked to be rebuilt)
    void lookSet(Gear::Vec3 look, Gear::Vec3 up, f32 pitch) override;

    // vt+0xD8 (0x1007A850): placed by a target block: 0x10072BF0 -> 0x10275080 (the sight and
    // banking, object vt+0x30; the position as a move from the old one, OBJ_OldPosGet,
    // OBJ_PosSetCut and vt+0x1C, or placed with its +0x51; the object's MOTION bodies each put on
    // their targets; the target the block), the steering's reset (0x10282410), the head frame cached
    void place(const SteeringTarget& command) override;

    // vt+0x14C (0x1007B210): the first-person depth range (draw mask 0x100) set or cleared on the
    // visuals of the table's shape objects (VIS_DrawMaskSet), or on the object's own without a
    // table (0x10275430, with `shapes`). The weapon's raising sets it, the lowering's end clears
    // it: with the weapon put away the body draws at its true depth (behind a ladder's rungs).
    void depthRangeSet(bool on, bool shapes) override;

    // HumanPuppet::setMatrix's, then the look rebuilt from the pitch
    void setMatrix(const Gear::Mat4& newMatrix) override;

    // vt+0xFC (0x10076670): the look direction (+0x6A8), rebuilt from the pitch when it changed
    // (0x1007A630: up pitched about the body's X, crossed with X).
    Gear::Vec3 look() override;

    // vt+0x1A0 (0x1007A5F0): the gait (HumanPuppet +0x2B0), 1 running; the steering's maximum speed
    // follows it.
    void setGait(int gait) override;

    // vt+0xA4: the steering's maximum speed.
    f32 maxSpeed() const override { return steering_.maxSpeed(); }

    // vt+0xB0: the velocity the DYN measured.
    Gear::Vec3 steeringVelocity() const override { return steering_.measuredVelocity(); }

    // vt+0xC0 / +0xBC: the steering's acceleration scale.
    f32 accelScale() const override { return steering_.accelScale; }
    void accelScaleSet(f32 scale) override { steering_.accelScale = scale; }

    // --- The crouch (HumanPuppetFPSMotion.cpp; docs/player.md, Crouch) ---
    // vt+0x168 (0x10075CD0): crouch (+0x6D0), the headroom flags cleared (+0x6D2, +0x6D3).
    void requestCrouch() override {
        crouchRequested_ = true;
        canStand_ = false;
        standTest_ = false;
    }

    // vt+0x16C (0x10075D50): stand up (+0x6D0 = 0), which the IK applies when there's headroom.
    void requestStand() override { crouchRequested_ = false; }

    // vt+0x170 (0x10075D40): the IK tests the headroom every frame while crouched (+0x6D3).
    void standTestRequest() override { standTest_ = true; }

    // vt+0x174 (0x10075CF0): the last headroom test passed (+0x6D2).
    bool canStand() const override { return canStand_; }

    // vt+0x1C8 (0x1007A5C0) / vt+0x1CC: the view mode (+0x6C4; 2 while an interaction's action has
    // signal list 1009), whose change blends the IK's pitch over `time` s (+0x6C8, +0x6CC).
    void viewModeSet(i32 mode, f32 time) override;
    i32 viewMode() const override { return viewMode_; }
    bool crouchRequested() const { return crouchRequested_; }  // +0x6D0
    bool crouchApplied() const { return crouchApplied_; }      // +0x6D1
    f32 crouchTime() const { return crouchT_; }                // +0x72C
    // Ours (co-op, docs/after-finishing/coop.md 12.24): the crouch's hips offset along Z this frame (the Down or Up hips curve at the
    // clock, 0 standing: what crouchUpdate added), which the other players' copy of this body crouches by
    f32 crouchHipsZ() const { return crouchHipsZ_; }

    // SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex): CamProp1's world matrix (vt+0x15C,
    // 0x10074C50), after the IK. Columns: X right, Y the view direction, Z up; translation: the eye.
    Gear::Mat4 headFrame() const override;

    // vt+0xF4 (0x10076690): the same matrix as the end of the after-apply callback cached it
    // (+0x6D8), which the torch follows.
    const Gear::Mat4& headFrameCached() const override { return headCache_; }

    // vt+0x184 (0x1007A840): a shot was fired (+0x75C), which the IK's recoil reads
    void shotFeedbackSet() override { shotFeedback_ = true; }

    // vt+0x188 (0x1007B350): SetWeapon, then the weapon's recoil curves (HumanPuppetFPSMotion.cpp)
    void weaponSet(Weapon_Entity* weapon) override;

    // The recoil's gauge at the last shot (+0x768, decaying) and now (+0x764), which the weapon
    // controller's press makes the weapon's automatic precision (0x100F1A90: +0x768, else half
    // +0x764)
    f32 recoilGaugeAtShot() const { return recoilGaugeAtShot_; }
    f32 recoilGaugeNow() const { return recoilGaugeNow_; }

    // The kick the last IK added to CamProp1's pitch (the vertical offset × the level's factor,
    // +0x7B0, with the vertical animation's) and yaw, for the tools
    f32 recoilPitch() const { return recoilPitch_; }
    f32 recoilYaw() const { return recoilYaw_; }

    // vt+0x190 (0x10074960): the kit merge (Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.cpp)
    void kitMerge() override;

    f32 airTime() const { return airTime_; }  // +0x734

    // vt+0x180 (0x1007A570): in the air. The DYN's newest ground report (kind 2, n 0) without a COB (field
    // 206) is the air, and clears the jump flag (+0x6D4); with one it answers that flag, which only the
    // jump sets (vt+0x17C, 0x1007A500, called by the player's jump 0x100DD520, the behaviour 0x1C that
    // nothing starts, player.md Movement). [I] A ground report always has its COB (the report is made with
    // it, DYN_HasGroundReport is the test here: the engine's field 206 is the COB's modifier, which a
    // level's COB may lack)
    bool inAir();

    // vt+0x17C (0x1007A500): the jump flag set and the DYN's vertical speed set to `z`
    void jumpSpeedSet(f32 z);
    u32 handIkRuns() const { return handIkRuns_; }
    f32 handIkGap() const { return handIkGap_; }
    f32 landingTime() const { return landT_; }  // +0x728: the landing curves' time, −1 when none
    f32 pitch() const override { return pitch_; }  // +0x6A0 (vt+0x104)

    // 0x100F68A0 (called with this puppet by the interaction behaviour's wait, 0x101049C0): the
    // pitch eased toward 0 by 5 per second (at most all of it), the look marked to be rebuilt
    void pitchEase(f32 dt);

    // vt+0x100 (0x10076660): the look's up (+0x6B4), the body's up pitched about its X (as look())
    Gear::Vec3 lookUp() override;
    f32 roll() const { return roll_; }  // +0x738
    const Steering& steering() const { return steering_; }
    Steering& steeringMutable() override { return steering_; }  // vt+0xD4

    // vt+0xCC (0x1007A7F0): the steering's yaw and pitch rates (+0x204, +0x208) set
    void steeringRatesSet(f32 yawRate, f32 pitchRate) override { steering_.ratesSet(yawRate, pitchRate); }

    // vt+0xE0: the soft collision (the interactions' enters and exits exclude bits 2 and 4 with
    // 0x100130C0)
    sharedLib::SoftCol& softCol() { return m_SoftCol; }
    sharedLib::SoftCol* softColGet() override { return &m_SoftCol; }

private:
    // The listener (+0x300): its vt+0x40 (0x1007B6D0) at the object pass's end: while the object
    // applies (its vt+0x68), the other puppet (+0x2DC) placed at this one's object's position
    // (vt+0x1B4, 0x10072810), then the water ray (0x102754D0; docs/gameplay/water.md 3)
    struct User final : LyNUser {
        HumanPuppetFPS* puppet = nullptr;
        void objectPassEnd() override { puppet->objectPassEnd(); }
    };

    void objectPassEnd();
    User user_;  // +0x300

    // Callback_Action_AfterApply (0x10073C00 -> 0x10074AE0): after the action kit's apply, the
    // steering, what it pushes into the DYN for the next frame (0x1027F580, 0x1027FB50), then the
    // IK (0x10079530), the head's cache and the repulsive zone's switch (0x10276F90).
    static void callbackActionAfterApply(ai::Model* puppet);
    void afterApply(f32 dt);
    void updateLook(f32 dt);  // the AI update's turn and pitch (vt+0x6C, 0x1007AEC0)
    void animationUpdate(f32 dt);  // vt+0x78 (0x1007A8A0)

    // The idle variations (HumanPuppetFPSMotion.cpp, docs/formats/animation.md 5.2):
    // m_GenericActionVariations (+0x694): per action, the variations that may replace it after a
    // delay. 0x100762D0's end arms one (the timer +0x828, the variation +0x82C in the actions);
    // 0x100765B0 counts it down and plays the action again, which the vt+0x148 turns into it
    void idleVariationsRead(const reflx::View& puppet);
    void idleVariationsArm(i32 previousAction, i32 action);  // 0x100762D0's end
    void idleVariationsUpdate(f32 dt);  // 0x100765B0
    void ik(f32 dt);

    // The steps of ik() (0x10079530, HumanPuppetFPS.cpp), run in this order. `spine` is Spine2's owner matrix, `cam`
    // CamProp1's; the steps hand them on, and write them into the skeleton where the DLL does.
    void ikViewBlend(f32 dt);  // the view mode's blend (+0x6CC)
    void ikHips(f32 dt);  // 0x10077E10: crouch and landing move the hips
    void ikRunRoll(f32 dt, Gear::Mat4& spine, Gear::Mat4& cam);  // 0x10078E90: the roll into turns
    void ikArmsOffsets(f32 dt, Gear::Mat4& spine, Gear::Mat4& cam);  // 0x10076760: the arms' offsets, the free look
    void ikViewPitch(f32 dt, Gear::Mat4& spine, Gear::Mat4& cam);  // the view's pitch and the recoil's kick
    void ikDeepWaterShoulders(const Gear::Mat4 (&shouldersBefore)[2]);  // 0x1007A222..0x1007A4A9

    // 0x10077BB0 (HumanPuppetFPSArms.cpp): the holding arm onto the weapon's attachment bone,
    // the IK's first step
    void handIk();
    u32 handIkRuns_ = 0;  // (tools) the frames the hand IK ran
    f32 handIkGap_ = 0;  // (tools) the hand's distance from the target bone after the last run

    // HumanPuppetFPSMotion.cpp: the puppet's default recoil curves (the constructor), and the
    // IK's recoil (0x10079530's part): the kick's pitch added to `pitch`, its yaw into `yaw`
    void recoilDefaultsRead(const reflx::View& values);
    void recoil(f32 dt, f32& pitch, f32& yaw);

    // HumanPuppetFPSArms.cpp: the arms' fields (the constructor); the strafe's tilt of Spine2
    // (0x10078E90's part); 0x10076760's offsets into `arms` (world; true when the strafe applies
    // them whatever their size); the weapon in hand's IK coefficient on a value
    void armsFieldsRead(const reflx::View& values);
    void strafeTilt(f32 dt, Gear::Mat4& spine);
    bool armsOffset(f32 dt, Gear::Vec3& arms);
    f32 weaponIkCoef(bool strafe, f32 value) const;

    // HumanPuppetFPSMotion.cpp: 0x10077E10's crouch part (the switch and the headroom test,
    // the ZDMs, the hips curves), added to `hips`
    void crouchUpdate(Gear::Vec3& hips);

    // 0x10076760's crouch part: the arms' (Spine2's) offset by the camera curves, then the clock
    void crouchClock(f32 dt, Gear::Vec3& armsOffset);

    // The headroom test (0x10077E10, 0x10062230 / 0x10064DA0): a 0.35 m sphere swept from 0.4 m to
    // the head's centre over the feet, against what query mask 2 sees: blocked when it hits before
    // 0.9 of the way
    bool headroomBlocked();

    // FUN_10075D00: the procedural crouch's hips and arms apply (no signal list 6009, no custom
    // flag 0x40, not action 267 GRAB_CROUCH_ESCAPE)
    bool crouchAllowed() const;

    // vt+0x54 (0x10074860 -> 0x10071D10 -> Puppet 0x10271420: the animation's sound signals,
    // PuppetRagdoll.cpp), then the lower body's
    void signals() override {
        humanSignals();
        lowerBodyUpdate();
    }

    // vt+0x54's own part (0x10074860, after the base's signals; HumanPuppetFPS.cpp):
    // the outfit's lower body shown or hidden by the animation (signal list 6000) or the action's
    // custom flag 0x10
    void lowerBodyUpdate();
    bool lowerBodyShown_ = false;  // +0x824

    Steering steering_;  // +0x304
    sharedLib::SoftCol m_SoftCol;  // +0x548 m_SoftCol (vt+0xE0 hands it to the behaviours)

    // Tuning
    i64 m_HeadFrame_JointIndex = 0;  // m_HeadFrame_JointIndex (+0x56C): CamProp1's hash
    f32 m_View_VerticalLookAtMax_Up = 0, lookDown_ = 0;  // m_View_VerticalLookAtMax_Up / _Down (rad)
    MathCurve* m_IK_RunRollEffect_AngleFromRotationSpeed = nullptr;  // m_IK_RunRollEffect_AngleFromRotationSpeed
    f32 m_IK_RunRollEffect_DelayToReachMaxAngleFromZero = 0;  // m_IK_RunRollEffect_DelayToReachMaxAngleFromZero
    f32 m_IK_Rotation_MaxSpeed = 0;  // +0x650 m_IK_Rotation_MaxSpeed
    f32 m_IK_Rotation_Blend = 0;  // +0x654 m_IK_Rotation_Blend
    f32 m_IK_Rotation_MaxOffset = 0;  // +0x658 m_IK_Rotation_MaxOffset
    f32 m_IK_Straff_MaxSpeed = 0;  // +0x65C m_IK_Straff_MaxSpeed
    f32 m_IK_Straff_Blend = 0;  // +0x660 m_IK_Straff_Blend
    f32 m_IK_Straff_MaxAngle = 0;  // +0x664 m_IK_Straff_MaxAngle
    f32 m_IK_Straff_MaxOffset = 0;  // +0x668 m_IK_Straff_MaxOffset
    MathCurve* m_IK_Landing_CameraCurve = nullptr;  // +0x5A0 m_IK_Landing_CameraCurve
    MathCurve* m_IK_Jumping_CameraCurve = nullptr;  // +0x588 m_IK_Jumping_CameraCurve
    f32 jumpT_ = -1;  // +0x724: the jump's camera curve's time, −1 before
    f32 lagYaw_ = 0, lagPitch_ = 0;  // +0x718, +0x71C: the turns' lag
    f32 strafe_ = 0;  // +0x720: the strafe (the velocity's X, eased)
    f32 freeLookYawIk_ = 0, freeLookPitchIk_ = 0;  // +0x73C / +0x740: the free look's yaw and pitch, blended
    MathCurve* m_IK_Landing_CoefCurve = nullptr;  // m_IK_Landing_CoefCurve
    MathCurve* m_IK_Landing_HipsCurve = nullptr;  // m_IK_Landing_HipsCurve
    MathCurve* m_IK_DeepWater_VerticalRotationCurve = nullptr;  // +0x640 m_IK_DeepWater_VerticalRotationCurve
    MathCurve* m_IK_DeepWater_VerticalPositionCurve = nullptr;  // +0x648 m_IK_DeepWater_VerticalPositionCurve
    MathCurve* m_Animation_StaminaBlendFilter_Resting = nullptr;  // m_Animation_StaminaBlendFilter_Resting (+0x688)
    MathCurve* m_Animation_StaminaBlendFilter_Running = nullptr;  // m_Animation_StaminaBlendFilter_Running (+0x680)
    MathCurve* m_Footsteps_DelayToPlayFSFromSpeed = nullptr;  // m_Footsteps_DelayToPlayFSFromSpeed (+0x570)
    f32 m_Footsteps_FolleyDelay = 0;  // m_Footsteps_FolleyDelay (+0x578)
    u8 m_SpinningTopFootsteps_ScuffFrequency = 0;  // m_SpinningTopFootsteps_ScuffFrequency (+0x57C)
    MathCurve* m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed =
        nullptr;  // m_SpinningTopFootsteps_DelayToPlayFSFromRotationSpeed (+0x580)

    // The crouch's curves, X / Y / Z each (+0x5A8, +0x5C0, +0x5D8, +0x5F0)
    MathCurve* m_IK_CrouchingUp_CameraCurve[3] = {};  // m_IK_CrouchingUp_CameraCurve
    MathCurve* m_IK_CrouchingDown_CameraCurve[3] = {};  // m_IK_CrouchingDown_CameraCurve
    MathCurve* m_IK_CrouchingUp_HipsCurve[3] = {};  // m_IK_CrouchingUp_HipsCurve
    MathCurve* m_IK_CrouchingDown_HipsCurve[3] = {};  // m_IK_CrouchingDown_HipsCurve


    // The look (+0x6A8, dirty +0x6A4)
    Gear::Vec3 look_{0, 1, 0};
    bool lookDirty_ = true;

    // The DYN's spheres (0x1007B780): head +0x7E8.., torso +0x7FC.., feet +0x810..
    struct Zdm {
        i64 index = 0;
        f32 radius = 0;
        Gear::Vec3 centre;
    };

    Zdm head_{1, 0.35f, {0, 0, 1.4f}}, torso_{2, 0.35f, {0, 0, 0.9f}}, feet_{0, 0.4f, {0, 0, 0.4f}};

    // The crouch (+0x6D0..+0x6D3, +0x72C; the constructor 0x10073C30: applied 0, can stand 1)
    bool crouchRequested_ = false;  // +0x6D0
    bool crouchApplied_ = false;  // +0x6D1
    bool canStand_ = true;  // +0x6D2
    bool standTest_ = false;  // +0x6D3
    f32 crouchT_ = 0;  // +0x72C
    f32 crouchHipsZ_ = 0;  // ours (co-op): crouchUpdate's Z this frame


    // Footsteps (the init 0x1007B560)
    f32 stepTime_ = 0;  // +0x7B8

    // The idle variations (rabbids::GenericActionVariation, 0x24 bytes at +0x694)
    struct IdleVariation {  // rabbids::GenericActionVariationAnimation (0x10 bytes)
        i32 action = -1;  // animVariation
        i32 weight = 0;  // appearanceProbability: how many times it is put in the draw
        f32 delayMin = 0;  // DelayToReplace_Min
        f32 delayMax = 0;  // DelayToReplace_Max
    };

    struct IdleForcedLaunch {  // rabbids::GenericActionForcedLaunchs: coming from `from`, after `delay`
        i32 from = -1;  // anim
        f32 delay = 0;
    };

    struct IdleVariations {
        i32 replaced = -1;  // AnimToReplace
        std::vector<IdleVariation> variations;  // AnimVariation
        std::vector<IdleForcedLaunch> forced;  // ForcedLaunchAnims
    };

    std::vector<IdleVariations> idleVariations_;
    f32 variationTimer_ = 0;  // +0x828: the seconds until the armed variation plays
    bool foleyDone_ = true;  // +0x7BC
    bool stepRight_ = false;  // +0x7BD: the next step's side
    f32 spinTime_ = 0;  // +0x7C0
    u8 scuffCount_ = 0;  // +0x7C4: steps left before the next scuff (the frequency at the init)

    bool shotFeedback_ = false;  // +0x75C

    // The recoil (HumanPuppetFPSMotion.cpp; the constructor 0x10073C30 zeroes them, +0x744 −1)
    // +0x608 m_IK_ShootRecoil_VerticalOffsetCurve_Default
    MathCurve* m_IK_ShootRecoil_VerticalOffsetCurve_Default = nullptr;

    // +0x610 m_IK_ShootRecoil_HorizontalOffsetCurve_Default
    MathCurve* m_IK_ShootRecoil_HorizontalOffsetCurve_Default = nullptr;
    MathCurve* m_IK_ShootRecoil_GaugeCurve_Default = nullptr;  // +0x618 m_IK_ShootRecoil_GaugeCurve_Default
    MathCurve* m_IK_ShootRecoil_GaugeFactor_Default = nullptr;  // +0x620 m_IK_ShootRecoil_GaugeFactor_Default

    // +0x628 m_IK_ShootRecoil_VerticalAnimCurve_Default
    MathCurve* m_IK_ShootRecoil_VerticalAnimCurve_Default = nullptr;

    // +0x630 m_IK_ShootRecoil_VerticalAnimGaugeFactor_Default
    MathCurve* m_IK_ShootRecoil_VerticalAnimGaugeFactor_Default = nullptr;

    // +0x638 m_IK_ShootRecoil_VerticalRestoreSpeedCurve_Default
    MathCurve* m_IK_ShootRecoil_VerticalRestoreSpeedCurve_Default = nullptr;
    f32 recoilTime_ = -1;  // +0x744: since the last shot, −1 before any
    f32 recoilSide_ = 0;  // +0x74C
    f32 recoilOffset_ = 0;  // +0x750
    f32 recoilSideEased_ = 0;  // +0x754
    f32 recoilOffsetKept_ = 0;  // +0x758
    f32 recoilGaugeValue_ = 0;  // +0x760
    f32 recoilGaugeNow_ = 0;  // +0x764
    f32 recoilGaugeAtShot_ = 0;  // +0x768
    f32 recoilDuration_ = 0;  // +0x76C
    f32 recoilRate_ = 0;  // +0x770
    f32 recoilAnimFactor_ = 0;  // +0x774
    MathCurve* recoilVerticalOffset_ = nullptr;  // +0x778 (VO)
    MathCurve* recoilGauge_ = nullptr;  // +0x788 (GA)
    MathCurve* recoilGaugeFactor_ = nullptr;  // +0x790 (GF, always the default)
    MathCurve* recoilVerticalAnim_ = nullptr;  // +0x798 (VA)
    MathCurve* recoilVerticalAnimGaugeFactor_ = nullptr;  // +0x7A0 (VAG)
    MathCurve* recoilVerticalRestoreSpeed_ = nullptr;  // +0x7A8 (RS)
    f32 recoilVertical_ = 0;  // +0x7B0
    bool recoilEnded_ = false;  // +0x7B4
    f32 recoilPitch_ = 0, recoilYaw_ = 0;  // (tools: the last kick)

    // State (the puppet's kind, +0x288, is 1: first person)
    Gear::Mat4 headCache_;  // +0x6D8
    f32 pitch_ = 0;  // +0x6A0
    i32 viewMode_ = 0;  // +0x6C4
    f32 freeLookYaw_ = 0;  // +0x6C0: in view mode 1, the angle from the horizontal look to the sight (0x1007AEC0)
    f32 viewModeTime_ = 0;  // +0x6C8
    f32 viewBlend_ = 0;  // +0x6CC
    f32 roll_ = 0;  // +0x738
    f32 landT_ = -1;  // +0x728: the landing curves' time, -1 when not landing
    f32 landCoef_ = -1;  // +0x730: the fall speed, then Landing_Coef of it
    f32 airTime_ = 0;  // +0x734
    bool jumped_ = false;  // +0x6D4: set by vt+0x17C, cleared by vt+0x180 in the air
};

}  // namespace Rabbids
