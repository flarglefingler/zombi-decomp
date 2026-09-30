#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "abi/lyn_user_manager.h"
#include "core/math.h"
#include "rabbids/sound_kit_player.h"
#include "reflx/reflection.h"

// rabbids::PlayableActor (PC_Actor.obj's AI, size 0x1038, registration 0x100E88A0): the player.
// Its controller's explore state reads the move and look input and picks a behaviour (walk, run,
// idle) that commands the first-person puppet; it also keeps the stamina and drives the camera's
// running zoom. docs/player.md, Movement and Camera.
namespace rabbids {

class HumanPuppetFPS;
class CAM_PlayableActorCamera;
class PlayerManager;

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

    // The behaviours the explore state picks (FUN_100144F0).
    enum Behaviour { Walk = 6, Run = 7, Idle = 8, Interaction = 9 };

    explicit PlayableActor(const reflx::View& actor);
    // vt+0xB4 (0x100E11A0) takes the torch's listener out of the user manager. [I] When the
    // engine calls vt+0xB4 isn't traced; here it's the instance's end.
    ~PlayableActor() override;

    // vt+0x14 (0x100E72C0): the torch (flashLightCreate); the rest of the init isn't mirrored.
    void zd_Init() override;
    // vt+0x18 (0x100E7280): the base's (rabbids::Entity 0x10256290 -> 0x1025CA20: AfterPhysics_CB
    // hooked on the world's event 1), then its listener (+0x378) registered with the user manager
    // for the end of the object pass (event 0x2000), where the torch updates.
    void zd_Start() override;
    // vt+0x1C (rank 10, before its puppet): vt+0x48 (0x100DB340: the landing, then the base's
    // update 0x10253210 with the fall's reference height), then the controller reads the input
    // through the PlayerManager's key table and the explore state runs.
    void zd_Update(f32 dt) override;

    // rabbids::Entity's AfterPhysics_CB (0x1025AD50 -> 0x1025B8B0 -> vt+0xC0 = 0x1025B140, the
    // world's event 1 with TIME's dt): the actor's object follows its puppet (its move, its sight
    // and banking), then the puppet's vt+0x80 (its animation's sound signals).
    void afterPhysics(f32 dt);
    // 0x10255A20's part (vt+0xB0, the placement the Entity's start and a spawn make): the puppet's
    // position kept (+0x188, what the next AfterPhysics_CB moves the actor by) and the fall's
    // reference height (+0x304) at the actor's.
    void placed();

    // The first-person puppet (+0xBC), the camera (+0xBC4) and the manager whose bindings the
    // controller reads, set when the player is made (PlayerManager).
    void setPuppet(HumanPuppetFPS* puppet) { puppet_ = puppet; }
    HumanPuppetFPS* puppet() const { return puppet_; }
    void setCamera(CAM_PlayableActorCamera* camera) { camera_ = camera; }
    void setManager(PlayerManager* manager) { manager_ = manager; }

    // One frame of the explore state (0x100ED280) and its behaviour, then the running zoom
    // (0x100DCE10). `easy`: the Easy difficulty's stamina values.
    void update(f32 dt, const ControlInput& in, HumanPuppetFPS& puppet, CAM_PlayableActorCamera& camera);

    bool easy = false;

    // State, for logging and checks
    core::Vec3 moveVelocity() const { return moveVelocity_; }  // +0x864
    f32 yawInput() const { return yaw_; }                        // +0x880
    f32 pitchInput() const { return pitch_; }                    // +0x894
    bool runRequested() const { return run_; }
    f32 stamina() const { return stamina_; }                     // +0xC34
    bool staminaLow() const { return staminaLow_; }              // +0xC30
    // The breath's instance list (+0xC38: the run or recovery breath) and the wall bump's latch
    // (+0xC50), for the tools
    const zd_SoundInstanceList& breathSounds() const { return breath_; }
    bool wallBumped() const { return wallBumped_; }
    f32 fallReference() const { return fallReference_; }         // +0x304
    bool inAir() const { return inAir_; }                        // +0xC68
    f32 landingAirTime() const { return airTime_; }              // +0xC6C
    int behaviour() const { return behaviour_; }
    f32 timerSinceMoved() const { return timerSinceMoved_; }     // controller +0x44
    // Hooks for the interactions (E: crouch areas, obstacles), not implemented
    bool uturnRequested() const { return uturn_; }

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

    void moveInput(f32 dt, const ControlInput& in, bool canRun, HumanPuppetFPS& puppet);  // 0x100EEBC0
    void lookInput(const ControlInput& in);                                           // 0x100EFA70
    void setGait(int gait, HumanPuppetFPS& puppet);                                    // 0x100E0780
    void rushActionPlay(HumanPuppetFPS& puppet);          // the run behaviour's start's request (0x100F7FD0)
    void locomotionActionStandIn(HumanPuppetFPS& puppet); // [I] 38 walking, 39 otherwise (deviations.md T15)
    void updateStamina(int kind, f32 dt);                                               // 0x100E0870
    void applyStamina(f32 delta);                                                       // 0x100E09F0
    // playable_actor_breath.cpp: 0x100E0D60, from vt+0x48 after the Entity's update: the run and
    // recovery breaths with the stamina as their instance parameter 5, and the voice of running
    // into a wall
    void breathe();
    void runCollision();
    void updateRunningZoom(f32 dt, CAM_PlayableActorCamera& camera);                   // 0x100DCE10
    // The walk behaviour: its start (0x100F7DF0) arms the first-move foley,
    // its update (0x10100CC0, after the move) plays it, its stop (0x100F9930) stops the crouched
    // breath
    void walkStart();
    void walkFirstMove(f32 dt, HumanPuppetFPS& puppet);
    void walkStop();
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
    HumanPuppetFPS* puppet_ = nullptr;
    CAM_PlayableActorCamera* camera_ = nullptr;
    PlayerManager* manager_ = nullptr;

    // Controller state
    core::Vec3 rawStick_;           // +0x174
    f32 blendX_ = 0, blendY_ = 0;   // +0xAC, +0xB0: the stick blended toward the input
    f32 timerSinceMoved_ = 0;       // +0x44
    std::vector<f32> speedModifiers_;  // +0x78: per-frame factors (the melee bash's), cleared each frame
    // Actor state
    core::Vec3 moveVelocity_;       // +0x864
    f32 yaw_ = 0, pitch_ = 0;       // +0x880, +0x894
    bool run_ = false, uturn_ = false;
    int behaviour_ = Idle;
    f32 stamina_ = 1;               // +0xC34
    bool staminaLow_ = false;       // +0xC30
    f32 refillDelay_ = 0;           // +0xC54: time left before the refill
    // The breath (0x100E0D60): its list (+0xC38, empty with item −1 from the constructor 0x100D92A0)
    // and the wall bump's latch (+0xC50: bumped, until the DYN has no wall report)
    zd_SoundInstanceList breath_;
    bool wallBumped_ = false;
    // The first-move foley (the walk behaviour's +8 and +0xC; m_FoleyWalkFirstMoveSpeed +0x8A4,
    // m_FoleyWalkFirstMoveTime +0x8A8)
    f32 firstMoveSpeed_ = 0, firstMoveTime_ = 0;
    f32 walkFirstMoveTimer_ = -1;   // −1: armed
    zd_SoundInstanceList crouchBreath_{{-1}, -1};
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
