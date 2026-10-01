#pragma once

#include <optional>
#include <vector>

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

class GenericActionMap;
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
    // vt+0x1C (0x10251910): vt+0x48 (0x10071BE0: the update's delegate), then vt+0x4C
    // (0x10271390): the ground timer, the turn and the pitch, then the animation's action and
    // weights (vt+0x78).
    void zd_Update(f32 dt) override;
    // vt+0x80 (0x10275160, from the actor's AfterPhysics_CB, 0x1025B140): vt+0x54 (0x10074860 ->
    // 0x10071D10 -> Puppet 0x10271420: the animation's sound signals played; puppet_signals.cpp),
    // then 0x10275000 (the signal sounds that ended forgotten), then vt+0x7C (nothing for this
    // class).
    void afterPhysics(f32 dt);

    // --- Footsteps (human_puppet_fps_footsteps.cpp; docs/player.md, Footsteps) ---
    // 0x10075D60 (the after-apply callback, after the steering): the speed-timed steps and their
    // foley, the scuffs of turning in place.
    void footsteps(f32 dt);
    // Puppet 0x102745D0: a footstep of that type (0, 1 walk left / right, 4 / 5 scuff, 6 / 7 walk
    // foley, 8 / 9 run, 10 / 11 run foley) as a PC_Gen_Sfx item on the surface under the object.
    void footstepPlay(i32 type);
    // Puppet 0x10274760: the surface under `position` (GMatManager's ground ray from 0.3 m up, or
    // the water's), kept (+0x1F4) and set as the Material switch of the item's play; the rain's
    // wet add. `position` becomes the hit's.
    void surfaceSoundPlay(i32 item, core::Vec3& position, i32 kitRank);
    // The walk behaviour's first move (0x10100CC0 writes +0x7B8 = 10000 and +0x7BC = 1): a step
    // on the next frame, without its foley.
    void footstepForce() {
        stepTime_ = 10000.0f;
        foleyDone_ = true;
    }

    // 0x10274B00: the actor it's the puppet of (+0xBC); the object runs right after the actor's
    // (its apply rank is the actor's + 1).
    void setActor(PlayableActor* actor);
    PlayableActor* actor() const { return actor_; }  // +0xBC

    // vt+0x128 (0x100762D0): plays a kit action (Puppet::PlayAction, rabbids/puppet_actions.h).
    void playAction(i32 action, bool b1, bool b2, i32 flags);
    // vt+0x12C (0x10072350 -> Puppet::StopAction 0x10273800).
    void stopAction(i32 action) { actions_.stop(action); }
    // vt+0x140 (Puppet 0x10273790): plays the kit action its generic-action map gives `generic`
    // (human_puppet_fps_generic_actions.cpp).
    void playGenericAction(i32 generic, bool b1, bool b2, i32 flags);
    // vt+0x144 (0x10074D10): the first-person puppets' generic-action map (global map 9), filled
    // once from the kit.
    static GenericActionMap* genericActionsGet(zd_MDF* kit);
    // FUN_102720B0: the puppet's category (+0x130) is `c`, or inherits it through +0x138. [I] The
    // player's category is 0 (no SetState, vt+0x120, on the player's path) and inherits nothing.
    bool category(i32 c) const { return category_ == c; }
    // vt+0x120 (0x10272100): the category (+0x130) set; vt+0x124 (0x1005E910): 0, the one a placement
    // gives back
    void categorySet(i32 c) { category_ = c; }
    i32 categoryDefault() const { return 0; }
    // vt+0x108 (0x1007A720): the look (+0x6A8) and its up (+0x6B4) set, and the pitch (+0x6A0), as
    // they are (the look isn't marked to be rebuilt)
    void lookSet(core::Vec3 look, core::Vec3 up, f32 pitch);
    // 0x1025BCF0's lookup (0x100D14C0 with the category, no pick kept): the kit action `generic`
    // maps to, −1 without a map
    i32 genericLookup(i32 generic) const;

    // --- What the interactions change (0x10272350, 0x102724B0, 0x102723F0, 0x10272520) ---
    // An object the DYN doesn't collide with (DYN_UnColAdd, kept in +0x254) / again
    void unColAdd(zd_OBJ* o);
    void unColRemove(zd_OBJ* o);
    // A DYN sphere off (flag 2 set) / on; −1: every sphere (while DYN_ZDMTypeGet gives one)
    void zdmOff(i64 index);
    void zdmOn(i64 index);
    // The steering's control bits (+0x1AC; bit 2 the ladder's: no DYN, the object moved by the
    // velocity), through the steering (vt+0xD4)
    void steeringControlSet(u32 set, u32 clear) { steering_.controlBits = (steering_.controlBits | set) & ~clear; }
    // vt+0xD8 (0x1007A850): placed by a target block: 0x10072BF0 -> 0x10275080 (the sight and
    // banking, object vt+0x30; the position as a move from the old one, OBJ_OldPosGet,
    // OBJ_PosSetCut and vt+0x1C, or placed with its +0x51; the object's MOTION bodies moved, not
    // mirrored; the target the block), the steering's reset (0x10282410), the head frame cached
    void place(const SteeringTarget& cmd);
    // 0x10273E90: a bone's owner matrix when the skeleton has it, else identity (the ladder's
    // SnapBox1, 0x9BD6CFAB)
    core::Mat4 boneOrIdentity(u32 hash) const;
    // 0x10090BA0: the update's delegate (+0x220 its object, +0x228 its function, +0x22C the
    // object's this-adjustment), which vt+0x48 (0x10071BE0 -> 0x10272E20) calls first in each update
    // while it has a function: the commode's follow of behaviour 0x4C (0x10106CB0), whose exit clears
    // it (+0x220 = +0x228 = 0)
    using UpdateDelegate = void (*)(void* object);
    void updateDelegateSet(void* o, UpdateDelegate fn) {
        delegateObject_ = o;
        delegateFn_ = fn;
    }
    // vt+0x14C (0x1007B210): the first-person depth range (draw mask 0x100) set or cleared on the
    // visuals of the table's shape objects (VIS_DrawMaskSet), or on the object's own without a
    // table (0x10275430). The weapon's raising sets it, the lowering's end clears it: with the
    // weapon put away the body draws at its true depth (behind a ladder's rungs).
    void depthRangeSet(bool on);
    // vt+0xD4 -> the steering's +0x23D: this frame, no ground snap nor gravity
    void steeringNoGravityFrame() { steering_.noGravityFrame = true; }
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
    core::Vec3 up() const;

    // vt+0x110 (0x10072770): the target the actor resolved from its command this frame
    // (0x1025B300, rabbids/entity_command.h): where the steering goes (with a command, 0x10272BF0),
    // which way the sight steering turns the body, the look the view's pitch follows.
    void targetSet(const SteeringTarget& t) { target_ = t; }
    const SteeringTarget& target() const { return target_; }
    // vt+0xFC (0x10076670): the look direction (+0x6A8), rebuilt from the pitch when it changed
    // (0x1007A630: up pitched about the body's X, crossed with X).
    core::Vec3 look();
    // FUN_10272BF0: the steering follows the target (else it slows down, 0x102808F0): category
    // 0, 4, 5 or 3, and with an actor, an action asked for with b1 (+0xF5), or not playing yet and
    // not kept (+0xF6), or one whose animation has signal list 6005 now (the vault's last part).
    bool hasCommand();
    // vt+0x64 (0x10071CC0): the current action's animations crossed signals of `list` this frame
    // (ACT_CurNumSignalsGet > 0).
    bool signalNow(i64 list) const;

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
    // Hook for the water (not implemented): +0x294 the depth.
    f32 waterDepth() const { return 0.0f; }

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

    f32 groundTimer() const { return groundTimer_; }  // +0x234
    zd_MDF* dyn() const { return dyn_; }  // +0x1F8: the object's DYN (the breath reads its wall reports)
    f32 airTime() const { return airTime_; }  // +0x734
    f32 landingTime() const { return landT_; }  // +0x728: the landing curves' time, −1 when none
    f32 pitch() const { return pitch_; }   // +0x6A0
    f32 roll() const { return roll_; }     // +0x738
    f32 yawSpeed() const { return yawSpeed_; }  // +0x268
    f32 pitchSpeed() const { return pitchSpeed_; }  // +0x26C
    f32 animationSpeed() const { return speed_; }  // +0x264
    const Steering& steering() const { return steering_; }
    i32 lastMaterial() const { return lastMaterial_; }  // +0x1F4: the footsteps' last surface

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
    // Puppet 0x10271420's sound lists (puppet_signals.cpp): 2000, the sounds, and 1002, the
    // footsteps
    void signalsPlay();
    // 0x10275000: the recorded item's replay (0x10274D00) and the signal sounds' lists that ended
    // (+0x1D4) stopped and forgotten
    void signalSoundsForget();
    // vt+0x54's own part (0x10074860, after the base's signals; human_puppet_fps_lower_body.cpp):
    // the outfit's lower body shown or hidden by the animation (signal list 6000) or the action's
    // custom flag 0x10
    void lowerBodyUpdate();
    bool lowerBodyShown_ = false;  // +0x824

    Steering steering_;
    zd_MDF* dyn_ = nullptr;        // +0x1F8
    zd_MDF* table_ = nullptr;  // +0x200: the object's table (OBJ_MDFGet class 7, the base's init 0x10275DC0)
    zd_MDF* skeleton_ = nullptr;   // +0x1FC
    PuppetActions actions_;        // +0xE4 (the action kit)..+0x21C
    PlayableActor* actor_ = nullptr;  // +0xBC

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

    // The target (+0x68, vt+0x110) and the look (+0x6A8, dirty +0x6A4)
    SteeringTarget target_;
    core::Vec3 look_{0, 1, 0};
    bool lookDirty_ = true;
    // The category (+0x130) and its parents (+0x134), for the generic actions
    i32 category_ = 0;
    std::vector<i32> categoryParents_;
    std::vector<zd_OBJ*> unCol_;  // +0x254: the objects the DYN doesn't collide with
    void* delegateObject_ = nullptr;        // +0x220
    UpdateDelegate delegateFn_ = nullptr;   // +0x228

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

    // Sounds (the base's constructor 0x102708B0 and init 0x10275DC0)
    zd_SoundKitPlayer sounds_;          // +0x148
    zd_SoundInstanceList ownSounds_{{0}, 0};  // +0x1B4 (one slot, 0)
    bool soundsAlways_ = true;          // +0x1C8: plays into its own list too
    i32 followMode_ = 0;                // +0x1CC: nonzero, each play follows the object with it
    bool soundParam10_ = false;         // +0x270: instance parameter 10 after each play (1 or 0)
    i32 recordedItem_ = -1;             // +0x1E4: the item whose instance +0x1EC keeps
    i32 recordedInstance_ = -1;         // +0x1EC
    zd_SoundInstanceList wetSounds_{{-1}, -1};   // +0x18C: untracked (0x10039B10 in the init)
    zd_SoundInstanceList stepSounds_{{-1}, -1};  // +0x1A0: untracked, the footsteps' and landing's
    std::vector<zd_SoundInstanceList> signalSounds_;  // +0x1D0: the stop-on-out signals' sounds
    i32 lastMaterial_ = -1;             // +0x1F4: the surface the footsteps last read

    // Footsteps (the init 0x1007B560)
    f32 stepTime_ = 0;       // +0x7B8
    bool foleyDone_ = true;  // +0x7BC
    bool stepRight_ = false; // +0x7BD: the next step's side
    f32 spinTime_ = 0;       // +0x7C0
    u8 scuffCount_ = 0;      // +0x7C4: steps left before the next scuff (the frequency at the init)

    // State
    int kind_ = 1;          // +0x288: first person
    core::Mat4 headCache_;  // +0x6D8
    int gait_ = 0;          // +0x2B0
    f32 groundTimer_ = 0;   // +0x234: 0.1 s while the DYN reports ground, then counts down (0x10272690)
    f32 speed_ = 0;         // +0x264: the steering's measured speed, for the animation weights
    f32 pitch_ = 0;         // +0x6A0
    f32 yawSpeed_ = 0;      // +0x268
    f32 pitchSpeed_ = 0;    // +0x26C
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
