#pragma once

#include <vector>

#include "reflx/reflection.h"
#include "core/math.h"
#include "rabbids/curves.h"

// rabbids::PlayableActor (PC_Actor.obj's AI, size 0x1038, registration 0x100E88A0): the player.
// Its controller's explore state reads the move and look input and picks a behaviour (walk, run,
// idle) that commands the first-person puppet; it also keeps the stamina and drives the camera's
// running zoom. docs/player.md, Movement and Camera.
namespace rabbids {

class HumanPuppetFPS;
class CAM_PlayableActorCamera;

// rabbids::MoveTweakData, one per controller type (m_MoveTweaks; PC keyboard and mouse: 0).
struct MoveTweakData {
    f32 frictionCoefInAir = 0, frictionCoefStoppingOnGround = 0, speedFactorInAir = 0;
    f32 runMinPadInputToConsiderStrafing = 0, blendOnJoyForMove = 0, runYmaxValue = 0;
    const k3d::Curve* speedCoefFromPad = nullptr;
    const k3d::Curve* speedFactorFromStrafeAngle = nullptr;
    const k3d::Curve* speedCoefFromTimerSinceMoved = nullptr;
    const k3d::Curve* strafeAngleFromPadAngle = nullptr;
    const k3d::Curve* runStrafeAngleFromPadAngle = nullptr;
    const k3d::Curve* calibration = nullptr;
    const k3d::Curve* axeConvertionFromPadAngle = nullptr;
    const k3d::Curve* speedFactorInWater = nullptr;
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

class PlayableActor {
public:
    // The behaviours the explore state picks (FUN_100144F0).
    enum Behaviour { Walk = 6, Run = 7, Idle = 8, Interaction = 9 };

    PlayableActor(const reflx::View& actor, Curves& curves);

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
    int behaviour() const { return behaviour_; }
    f32 timerSinceMoved() const { return timerSinceMoved_; }     // controller +0x44
    // Hooks for the interactions (E: crouch areas, obstacles), not implemented
    bool uturnRequested() const { return uturn_; }

private:
    void moveInput(f32 dt, const ControlInput& in, bool canRun, HumanPuppetFPS& puppet);  // 0x100EEBC0
    void lookInput(const ControlInput& in);                                           // 0x100EFA70
    void setGait(int gait, HumanPuppetFPS& puppet);                                    // 0x100E0780
    void updateStamina(int kind, f32 dt);                                               // 0x100E0870
    void applyStamina(f32 delta);                                                       // 0x100E09F0
    void updateRunningZoom(f32 dt, CAM_PlayableActorCamera& camera);                   // 0x100DCE10

    MoveTweakData tweak_;
    f32 crouchSpeedFactor_ = 0;  // m_Crouch_SpeedFactor
    // Stamina (normal, easy)
    f32 staminaLowThreshold_[2]{}, staminaNormalThreshold_[2]{}, staminaDrainRunning_[2]{};
    f32 staminaRefill_[2]{}, staminaRefillLow_[2]{}, staminaDelay_[2]{}, staminaDelayLow_[2]{};
    const k3d::Curve* zoomIn_ = nullptr;   // m_ViewTweaks_RunningStartZoomCurve
    const k3d::Curve* zoomOut_ = nullptr;  // m_ViewTweaks_RunningEndZoomCurve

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
    // The running zoom's curve and clock (+0xBB4, +0xBB8, +0xBBC)
    const k3d::Curve* zoomCurve_ = nullptr;
    f32 zoomT_ = 0;
    f32 zoomRate_ = 1;
};

}  // namespace rabbids
