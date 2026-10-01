#pragma once

#include <memory>
#include <string>
#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "abi/lyn_user_manager.h"
#include "core/math.h"
#include "rabbids/behaviour_manager.h"
#include "rabbids/entity_command.h"
#include "rabbids/player_controller.h"
#include "rabbids/sound_kit_player.h"
#include "reflx/reflection.h"

// rabbids::PlayableActor (PC_Actor.obj's AI, size 0x1038, registration 0x100E88A0): the player.
// Each frame (0x10251910) its vt+0x48 resets its move command and starts the arms' behaviour, its
// vt+0x4C runs its controller (the machine that picks walk, run, idle or the crouch-in from the
// input) and then its behaviours, which command the first-person puppet, and its vt+0x50 resolves
// the command into the puppet's target. It also keeps the stamina, the torch and the running
// zoom. docs/player.md, Movement, Behaviours, Camera.
namespace rabbids {

class HumanPuppetFPS;
class CAM_PlayableActorCamera;
class PlayerManager;
class InteractiveTemplate;
class CrouchArea;
class Ladder;
struct zd_Player;

// rabbids::MoveTweakData, one per controller type (m_MoveTweaks; PC keyboard and mouse: 0).
struct MoveTweakData {
    f32 frictionCoefInAir = 0, frictionCoefStoppingOnGround = 0, speedFactorInAir = 0;
    f32 runMinPadInputToConsiderStrafing = 0, blendOnJoyForMove = 0, runYmaxValue = 0;
    zd_MTH_tt_Curve* speedCoefFromPad = nullptr;
    zd_MTH_tt_Curve* speedFactorFromStrafeAngle = nullptr;
    zd_MTH_tt_Curve* speedCoefFromTimerSinceMoved = nullptr;
    zd_MTH_tt_Curve* strafeAngleFromPadAngle = nullptr;
    zd_MTH_tt_Curve* runStrafeAngleFromPadAngle = nullptr;
    zd_MTH_tt_Curve* calibration = nullptr;
    zd_MTH_tt_Curve* axeConvertionFromPadAngle = nullptr;
    zd_MTH_tt_Curve* speedFactorInWater = nullptr;
};

// What the controller reads each frame.
struct ControlInput {
    core::Vec3 stick;           // the move stick; keys to stick (0x10004860): x right, y forward
    bool run = false;           // Run (action 2) held
    bool uturn = false;         // U-turn (action 32) pressed
    core::Vec2 mouse;           // IO_MouseMove after the invert and mouseMul (FUN_10196E70)
    f32 padSensitivity = 1;     // (pad sensitivity - 50) · 0.012 + 1
    core::Vec2 padLook;         // the right stick's yaw / pitch after its tweaks (no pad yet: 0)
};

class PlayableActor final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::PlayableActor";

    explicit PlayableActor(const reflx::View& actor);
    // vt+0xB4 (0x100E11A0) takes the torch's listener out of the user manager. [I] When the
    // engine calls vt+0xB4 isn't traced; here it's the instance's end.
    ~PlayableActor() override;

    // vt+0x14 (0x100E72C0): the torch (flashLightCreate); the behaviour manager's mask (vt+0x104,
    // 0x100E00A0: 0xBF); the rest of the init isn't mirrored.
    void zd_Init() override;
    // vt+0x18 (0x100E7280): the base's (rabbids::Entity 0x10256290 -> 0x1025CA20: AfterPhysics_CB
    // hooked on the world's event 1), then its listener (+0x378) registered with the user manager
    // for the end of the object pass (event 0x2000), where the torch updates.
    void zd_Start() override;
    // vt+0x1C (0x10251910, rank 10, before its puppet): vt+0x48, vt+0x4C, vt+0x50.
    void zd_Update(f32 dt) override;

    // rabbids::Entity's AfterPhysics_CB (0x1025AD50 -> 0x1025B8B0 -> vt+0xC0 = 0x1025B140, the
    // world's event 1 with TIME's dt): the actor's object follows its puppet (its move, its sight
    // and banking), then the puppet's vt+0x80 (its animation's sound signals).
    void afterPhysics(f32 dt);
    // 0x10255A20's part (vt+0xB0, the placement the Entity's start and a spawn make): the puppet's
    // position kept (+0x188, what the next AfterPhysics_CB moves the actor by) and the fall's
    // reference height (+0x304) at the actor's.
    void placed();
    // 0x1025C8C0 (rabbids::Entity's, through this actor's virtuals): the actor placed at `position`,
    // its sight and banking set (object vt+0x1C, vt+0x30); with a puppet, vt+0xB0 (0x10255A20) with
    // `full`, `still` and `cut`: the puppet at the actor (0x1025C910) and, with `full`, its
    // behaviours of channel 2 killed (0x1025DB70), then placed(); then vt+0x60 (0x100E1670) with
    // `look`. A door places an actor stuck in it this way (docs/gpe/doors.md 8.2).
    void placeAt(core::Vec3 position, core::Vec3 sight, core::Vec3 banking, bool full, bool still, bool look, bool cut);

    // The first-person puppet (+0xBC), the camera (+0xBC4) and the manager whose bindings the
    // controller reads, set when the player is made (PlayerManager).
    void setPuppet(HumanPuppetFPS* puppet) { puppet_ = puppet; }
    HumanPuppetFPS* puppet() const { return puppet_; }
    void setCamera(CAM_PlayableActorCamera* camera) { camera_ = camera; }
    void setManager(PlayerManager* manager) { manager_ = manager; }
    // +0x328: its player (the PlayerManager's slot), which the interactions pass around
    void setPlayer(zd_Player* player) { player_ = player; }
    zd_Player* player() const { return player_; }

    // --- The behaviours (playable_actor_behaviours.cpp; docs/player.md, Behaviours) ---
    const zd_BehaviourManager& behaviours() const { return behaviours_; }  // +0x320
    bool canDo(i32 id, bool force) const { return behaviours_.canDo(id, force); }  // 0x10255190
    bool isRunning(i32 id) const { return behaviours_.isRunning(id); }             // 0x1025DA10
    // 0x10253F60: `b` started, not resumable (its actor set, vt+0x30); deleted, `h` null, without a
    // table slot
    void startDirect(zd_BehaviourHandle& h, std::unique_ptr<zd_Behaviour> b);
    // 0x10253DA0: a behaviour of `id` started resumable. The caller's object goes through its
    // serialize into a fresh one from the table's factory (none of the player's carry data that
    // way), so it's made from the table here.
    void startResumable(zd_BehaviourHandle& h, i32 id);
    // 0x1025B880: a behaviour's command merged into the actor's (+0xC0)
    void commandSubmit(const zd_EntityCommand& c) { command_.merge(c); }
    // The controller's leaf state (tools)
    i32 controllerState() const { return controller_.machine().leaf(); }

    // --- The controller's input and the locomotion behaviours' work (playable_actor_explore.cpp) ---
    // 0x100EEBC0: the move input (+0x864), the run key and the U-turn
    void moveInput(f32 dt, const ControlInput& in);
    // 0x100EFA70: the look input (+0x880 yaw, +0x894 pitch)
    void lookInput(const ControlInput& in);
    // 0x100F5A50: the walk's command (the move ×0.5 while Crouched 0x46 runs, the turn and the look)
    void walkCommand();
    // 0x100F6020: the run's command
    void runCommand();
    // 0x100E0780: the gait (the running zoom's curve follows it)
    void setGait(int gait);
    // 0x100E0870: 0 running, 1 hand-to-hand bash, 2 push-back, 3 refill
    void updateStamina(int kind, f32 dt);
    // vt+0xE8 (0x10256320): the actor's and the puppet's positions within `tolerance` of `pos`,
    // what's along `up` left out
    bool reached(core::Vec3 pos, core::Vec3 up, f32 tolerance) const;
    // 0x102564B0: reached `cur` (vt+0xE8), on a path from `prev` to `next`: also when there's no
    // way in, or the actor is already past `cur`
    bool reachedOnPath(core::Vec3 prev, core::Vec3 cur, core::Vec3 next, core::Vec3 up, f32 tolerance) const;
    // vt+0xEC (0x102566B0): the actor's and the puppet's sights within `angle` of `dir`
    bool facing(core::Vec3 dir, f32 angle) const;
    // vt+0x5C (0x100534E0): the eye, the puppet's cached CamProp1 position (vt+0xF0)
    core::Vec3 eye() const;
    // vt+0x64: the puppet's maximum speed (vt+0xA4); vt+0x6C: its speed (+0x264)
    f32 maxSpeed() const;
    f32 speed() const;

    // --- The weapon (playable_actor_weapon.cpp; no weapon yet: only the actions) ---
    // 0x100E5A40: lowered (49 Weapon_TakeIn, 52 Weapon_StandToCrouch in a crouch area) at `speed`
    void lowerWeapon(f32 speed);
    // 0x100E5870: raised (30 Weapon_TakeOut); with `wait`, behaviour 0x48 started
    void raiseWeapon(bool wait);
    // 0x100E62B0, the lowering's end: +0xE0C = 4 and the body's depth range off
    void weaponLowered();
    // 0x100E6DC0 / 0x100E6D90 / 0x100E6D30: the lowering asked for and not set yet, being lowered,
    // lowered (or never)
    bool lowerPending() const;
    bool lowering() const;
    bool loweredOrNone() const;

    // --- The interactions (playable_actor_interaction.cpp; docs/player.md, Interactions) ---
    // 0x100E0190: the use of a template starts the actor's interaction behaviour for its type (2 the
    // crouch area's 0x34, 4 the obstacle's 0x4B), and the template is the current one (+0xE40)
    void startInteraction(InteractiveTemplate* t);
    // 0x100E00D0: the current template (+0xE40) while its behaviour (+0xE44) hasn't ended, else none
    // (the handle forgotten)
    InteractiveTemplate* currentInteraction();
    // 0x100DD070: the interaction manager may select for the actor: no DRC app 7 up, behaviours 0x3D
    // and 0x43 not running, interactions allowed (+0xF60), no current interaction
    bool canSelectInteraction();
    // vt+0x134 (0x100E0680): in a crouch area's interaction (+0xC90)
    bool inCrouchArea() const { return crouchArea_ != nullptr; }
    // 0x100DD6C0 / 0x100DD6E0: +0xC90 and +0xC98 set to the area / cleared
    void crouchAreaSet(CrouchArea* area) { crouchArea_ = crouchAreaIn_ = area; }
    void crouchAreaClear() { crouchArea_ = crouchAreaIn_ = nullptr; }
    void crouchAreaInSet(CrouchArea* area) { crouchAreaIn_ = area; }
    CrouchArea* crouchArea() const { return crouchArea_; }      // +0xC90
    CrouchArea* crouchAreaIn() const { return crouchAreaIn_; }  // +0xC98: the area whose volume the player is in
    const InteractiveTemplate* currentTemplate() const { return currentTemplate_; }  // +0xE40 as it is
    void interactionsAllow(bool on) { interactionsAllowed_ = on; }  // +0xF60
    // +0xC70: the landing's reactions (shake, sound, the puppet's landing IK); the vault and the
    // ladder turn them off, the next landing turns them back on
    bool landingReactions() const { return landingReactions_; }
    void landingReactionsSet(bool on) { landingReactions_ = on; }
    // +0xDE8: the reasons the weapon can't be used (4 crouched)
    u32& weaponDisabled() { return weaponDisabled_; }
    // 0x10105E50: the pad's rumble m_Rumble_ClimbObstacle (no pad: nothing)
    void rumbleClimbObstacle() {}
    // 0x1019A350: alive (+0x1B4 > 0; [I] the health isn't mirrored: alive)
    bool alive() const { return true; }

    // --- The ladders (docs/player.md, Vault and ladders) ---
    // +0x1A4, the follow mode: 0 the actor follows the puppet's move and the command steers it; 2
    // (on a ladder) the actor takes the puppet's position and axes (0x1025B140) and the command
    // isn't pushed into it (0x1025B300): the behaviour places the puppet itself
    i32 followMode() const { return followMode_; }
    void followModeSet(i32 m) { followMode_ = m; }
    // +0xC8C: the ladder the player is on (0x100E0750 / 0x100E0760); vt+0x138 (0x100E0670): on one
    Ladder* ladder() const { return ladder_; }
    void ladderSet(Ladder* l) { ladder_ = l; }
    // +0xC74: the move stick on a ladder after its dead zone; +0xC80: the look offsets (yaw, pitch
    // in rad, through the view tweaks' ladder curves); both from the controller's state 7
    core::Vec3 ladderMove() const { return ladderMove_; }
    core::Vec3 ladderLook() const { return ladderLook_; }
    void ladderInputSet(core::Vec3 move, core::Vec3 look) {
        ladderMove_ = move;
        ladderLook_ = look;
    }
    // The view tweaks' ladder curves (m_ViewTweaks[0]: ladder_Climb{Up,Down}_Input_Offset_{Hor,Ver})
    zd_MTH_tt_Curve* ladderCurve(bool down, bool vertical) const { return ladderCurves_[down ? 1 : 0][vertical ? 1 : 0]; }

    bool easy = false;

    // State, for logging and checks
    core::Vec3 moveVelocity() const { return moveVelocity_; }  // +0x864
    f32 yawInput() const { return yaw_; }                        // +0x880
    f32 pitchInput() const { return pitch_; }                    // +0x894
    bool runRequested() const { return run_; }                   // the run key this frame
    bool uturnRequested() const { return uturn_; }
    f32 stamina() const { return stamina_; }                     // +0xC34
    bool staminaLow() const { return staminaLow_; }              // +0xC30
    f32 crouchSpeedFactor() const { return crouchSpeedFactor_; }  // +0x8E4 m_Crouch_SpeedFactor
    f32 firstMoveSpeed() const { return firstMoveSpeed_; }       // +0x8A4 m_FoleyWalkFirstMoveSpeed
    f32 firstMoveTime() const { return firstMoveTime_; }         // +0x8A8 m_FoleyWalkFirstMoveTime
    // The breath's instance list (+0xC38: the run or recovery breath) and the wall bump's latch
    // (+0xC50), for the tools
    const zd_SoundInstanceList& breathSounds() const { return breath_; }
    bool wallBumped() const { return wallBumped_; }
    f32 fallReference() const { return fallReference_; }         // +0x304
    bool inAir() const { return inAir_; }                        // +0xC68
    f32 landingAirTime() const { return airTime_; }              // +0xC6C
    f32 timerSinceMoved() const { return timerSinceMoved_; }     // controller +0x44

    // --- The torch (playable_actor_flash_light.cpp; docs/player.md, Flashlight) ---
    bool flashLightOn() const { return displayFlashLight_; }  // +0x950 m_displayFlashLight
    bool flashLightHighBeam() const { return highBeam_; }     // +0xEA0
    f32 flashLightBattery() const { return battery_; }        // +0xEC0, 0..99
    f32 flashLightFactor() const { return flashLightFactor_; }  // the last update's intensity factor
    // vt+0x98 (0x1025C000, rabbids::Entity's): a sound of the actor, played by its first-person
    // puppet (HumanPuppetFPS::playSound); none without one.
    i32 playSound(i32 item, zd_SoundInstanceList& list, i32 switchVariable, i32 switchValue, i32 kitRank);

    // Exec_SwitchPlayerFlashLightMode (0x10022F90), the scripts' way to drive the torch: 0 clears
    // the curve modes, 1 fades in, 2 fades out, 3..12 blink curve 0..9, 13..22 cinematic curve
    // 0..9, 23 switches it off.
    void switchFlashLightMode(int mode);

private:
    // The listener the actor registers with the user manager (+0x378, vtable 0x10329508): its
    // event 0x2000 (vt+0x40, 0x100E7C30) runs the torch's update with TIME's dt.
    struct FlashLightUser final : zd_LyNUser {
        PlayableActor* actor = nullptr;
        void zd_ObjectPassEnd() override;
    };

    void flashLightCreate();                                // 0x100E72C0's torch part
    void flashLightUpdate(f32 dt);                          // 0x100E36F0
    void flashLightSetOn(bool on, bool drain);              // 0x100E2470
    void flashLightSetBeam(bool high);                      // 0x100E2550
    bool thirdPerson() const;                               // 0x100E0700
    core::Mat4 flashLightFrame() const;                     // the frame the torch follows

    void applyStamina(f32 delta);                           // 0x100E09F0
    // playable_actor_breath.cpp: 0x100E0D60, from vt+0x48 after the Entity's update: the run and
    // recovery breaths with the stamina as their instance parameter 5, and the voice of running
    // into a wall
    void breathe();
    void runCollision();
    void updateRunningZoom(f32 dt);                         // vt+0x204 (0x100DCE10)
    // playable_actor_behaviours.cpp: vt+0x48's end, the arms' behaviour (0x12) started when it may
    void armsStart();
    // vt+0x50's 0x102531D0 -> 0x1025B300: the command resolved into the puppet's target
    void commandResolve();
    // playable_actor_landing.cpp: 0x100DB340's landing (the air time, the ground ray, the fall's
    // height as sound global 10, the Land_SWITCH item) and 0x10253210's fall reference
    void landing(f32 dt);
    void fallReferenceUpdate();
    static void callbackAfterPhysics(ai::Model* actor);

    MoveTweakData tweak_;
    f32 crouchSpeedFactor_ = 0;  // m_Crouch_SpeedFactor
    // Stamina (normal, easy)
    f32 staminaLowThreshold_[2]{}, staminaNormalThreshold_[2]{}, staminaDrainRunning_[2]{};
    f32 staminaRefill_[2]{}, staminaRefillLow_[2]{}, staminaDelay_[2]{}, staminaDelayLow_[2]{};
    zd_MTH_tt_Curve* zoomIn_ = nullptr;   // m_ViewTweaks_RunningStartZoomCurve
    zd_MTH_tt_Curve* zoomOut_ = nullptr;  // m_ViewTweaks_RunningEndZoomCurve
    zd_MTH_tt_Curve* ladderCurves_[2][2]{};  // m_ViewTweaks[0]: [up, down][hor, ver] (+0x10..+0x28)
    i32 followMode_ = 0;                  // +0x1A4
    Ladder* ladder_ = nullptr;            // +0xC8C
    core::Vec3 ladderMove_, ladderLook_;  // +0xC74, +0xC80
    HumanPuppetFPS* puppet_ = nullptr;
    CAM_PlayableActorCamera* camera_ = nullptr;
    PlayerManager* manager_ = nullptr;
    zd_Player* player_ = nullptr;   // +0x328
    // The behaviours, the controller, the command
    zd_EntityCommand command_;              // +0xC0
    zd_BehaviourManager behaviours_;        // +0x320
    zd_PlayerController controller_{*this};  // +0x2F0
    ControlInput input_;                    // this frame's (the controller's reads)
    // The interactions
    InteractiveTemplate* currentTemplate_ = nullptr;  // +0xE40
    zd_BehaviourHandle interaction_;       // +0xE44: its behaviour
    CrouchArea* crouchArea_ = nullptr;     // +0xC90
    CrouchArea* crouchAreaIn_ = nullptr;   // +0xC98
    bool interactionsAllowed_ = true;      // +0xF60
    u32 weaponDisabled_ = 0;               // +0xDE8
    i32 weaponState_ = 0;                  // +0xE0C: 4 once lowered (0x100E62B0)

    // Controller state
    core::Vec3 rawStick_;           // +0x174
    f32 blendX_ = 0, blendY_ = 0;   // +0xAC, +0xB0: the stick blended toward the input
    f32 timerSinceMoved_ = 0;       // +0x44
    std::vector<f32> speedModifiers_;  // +0x78: per-frame factors (the melee bash's), cleared each frame
    // Actor state
    core::Vec3 moveVelocity_;       // +0x864
    f32 yaw_ = 0, pitch_ = 0;       // +0x880, +0x894
    bool run_ = false, uturn_ = false;
    f32 stamina_ = 1;               // +0xC34
    bool staminaLow_ = false;       // +0xC30
    f32 refillDelay_ = 0;           // +0xC54: time left before the refill
    // The breath (0x100E0D60): its list (+0xC38, empty with item −1 from the constructor 0x100D92A0)
    // and the wall bump's latch (+0xC50: bumped, until the DYN has no wall report)
    zd_SoundInstanceList breath_;
    bool wallBumped_ = false;
    // The walk's first-move foley's tuning (m_FoleyWalkFirstMoveSpeed +0x8A4,
    // m_FoleyWalkFirstMoveTime +0x8A8; the walk behaviour keeps its clock)
    f32 firstMoveSpeed_ = 0, firstMoveTime_ = 0;
    // The landing (0x100DB340) and the Entity's fall reference (0x10253210) and follow (0x1025B140)
    f32 fallReference_ = 0;          // +0x304: the object's height when last on the ground or rising
    bool inAir_ = false;             // +0xC68
    f32 airTime_ = 0;                // +0xC6C
    bool landingReactions_ = true;   // +0xC70: some states clear it, which silences the next landing
    i32 landingMaterial_ = -1;       // +0xC5C: the landing ray's surface, −1 on other frames
    core::Vec3 lastPuppetPos_;       // +0x188: the puppet's position at the last follow
    // The running zoom's curve and clock (+0xBB4, +0xBB8, +0xBBC)
    zd_MTH_tt_Curve* zoomCurve_ = nullptr;
    f32 zoomT_ = 0;
    f32 zoomRate_ = 1;

    // --- The torch ---
    // Tuning (PC_Actor.reflx over rabbids_PlayableActor.rflxi; the registration 0x100E88A0)
    bool displayFlashLight_ = false;             // +0x950 m_displayFlashLight: the torch is on
    u32 flashLightTemplate_ = 0;                 // +0x954 m_flashLightTemplate: PC_SpotLight.obj
    core::Vec3 offsetPos_[2], offsetRotations_[2];  // +0x95C / +0x968, _Third +0x978 / +0x984
    f32 blendCoef_[2] = {};                      // +0x974, _Third +0x990
    zd_MTH_tt_Curve* blinkCurves_[10] = {};      // +0x994 m_flashLight_BlinkCurve
    zd_MTH_tt_Curve* cinematicCurves_[10] = {};  // +0x9E4 m_flashLight_CinematicCurve
    zd_MTH_tt_Curve* jammerCurves_[3] = {};      // +0xA34 m_flashLight_JammerCurve
    zd_MTH_tt_Curve* fadeInCurve_ = nullptr;     // +0xA4C
    zd_MTH_tt_Curve* fadeOutCurve_ = nullptr;    // +0xA54
    f32 consumeSpeed_ = 0;                       // +0xA5C m_flashLight_BatterieConsumeSpeed (high beam)
    f32 consumeSpeedLowBeam_ = 0;                // +0xA60
    f32 highBeamToggleHoldTime_ = 0;             // +0xA64
    f32 fillinSpeed_ = 0;                        // +0xA68 m_flashLight_BatterieFillinSpeed
    f32 batteryTimeout_ = 0;                     // +0xA6C m_flashLight_BatterieTimeout
    f32 minToBlink_ = 0;                         // +0xA70 m_flashLight_BatterieMinToBlink
    zd_MTH_tt_Curve* batteryBlinkCurve_ = nullptr;  // +0xA78 m_flashLight_BatterieBlink
    // State (the constructor 0x100D92A0 and the spawn 0x100E72C0)
    zd_OBJ* flashLight_ = nullptr;               // +0xE68: the torch, a copy of the template
    // The lights of the two beams and their base intensities (MDF_Getf param 1 at the spawn): the
    // spot, the third-person fill and the first-person fill. High: components 0, 1, 2 (+0xE88..,
    // bases +0xE70..); low: 4, 5, 6 (+0xE94.., bases +0xE7C..). Component 3, the specular-only
    // light, is never fetched.
    zd_MDF* highLights_[3] = {};
    zd_MDF* lowLights_[3] = {};
    f32 highBase_[3] = {}, lowBase_[3] = {};
    bool highBeam_ = false;                      // +0xEA0
    bool togglePending_ = false;                 // +0xEA1: F held while on, waiting for release or the hold
    f32 pressTime_ = 0;                          // +0xEA4: TIME_Get at that press
    bool fadeIn_ = false, fadeOut_ = false;      // +0xEAD, +0xEAE
    i32 blinkMode_ = -1, cinematicMode_ = -1, jammerMode_ = -1;  // +0xEB0, +0xEB4, +0xEB8: curve index, -1 none
    f32 curveTime_ = 0;                          // +0xEBC
    f32 battery_ = 99;                           // +0xEC0
    f32 blinkTime_ = 0;                          // +0xEC4: the low-battery flicker's clock
    f32 timeSinceOff_ = 0;                       // +0xEC8
    bool glitchSound_ = false;                   // +0xECC: only ever written 0, so the Glitch sound never plays
    bool drainWhileOff_ = false;                 // +0xECD: SetOn's third argument (0 in every caller)
    bool overrideMatrix_ = false;                // +0xECE: place it at +0xED0 once (set with it by 0x10263490,
    core::Mat4 savedMatrix_;                     // +0xED0   whose callers aren't traced)
    f32 glitchLast_ = 0;                         // +0xF54: the factor the last Glitch check saw
    f32 flashLightFactor_ = 0;                   // (the update's local, kept for the tools)
    FlashLightUser flashLightUser_;              // +0x378
};

}  // namespace rabbids
