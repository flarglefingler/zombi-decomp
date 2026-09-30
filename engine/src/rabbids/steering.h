#pragma once

#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::Steering (the puppet's m_Steering, registration in 0x1007BC20; runtime fields from
// 0x102827D0): turns the puppet's move commands into a velocity with acceleration limits, and
// pushes it into the DYN every frame. docs/player.md, Movement; docs/formats/physics.md, 2.6.
namespace rabbids {

// A move target (the command block the steering points at, +0x1C4): where to go and how fast.
// 0x1025B300 fills it from the actor's command (0x100909D0 has the layout); the puppet keeps it at
// +0x68 (vt+0x110, 0x10072770).
struct SteeringTarget {
    core::Vec3 pos;       // +0x00
    core::Vec3 dir;       // +0x0C: the commanded sight, which the sight steering (0x1027E6E0) faces
    f32 speed = 0;        // +0x3C: the speed to arrive at
    f32 cruiseSpeed = 0;  // +0x40: the speed on the way, further than the acceleration distance
};

class Steering {
public:
    // The puppet's movement states that change the maximum speed (FUN_102720B0 3, 4, 5).
    enum class Mode { Normal, WallClimbing, Crawling, Aiming };

    // Reads m_Steering (the instance over rabbids_HumanPuppetFPS.rflxi's defaults).
    void load(const reflx::View& steering);

    // --- The update (FUN_1027F580, from the puppet's update 0x10074AE0) ---
    // FUN_10280C60: the velocity is what the DYN measured after the last apply (walls included).
    void measure(zd_MDF* dyn);
    // FUN_10280FE0: accelerate toward the target (the object at `pos`).
    void goTo(const SteeringTarget& target, core::Vec3 pos, f32 dt);
    // FUN_102808F0: no command, the speed decays by DECEL·dt.
    void noCommand(f32 dt);
    // FUN_10280A50: the speed clamped to maxSpeed().
    void clampToMaxSpeed();
    // FUN_1027FB50: the values pushed into the DYN every frame, for its next apply. `object`: the
    // puppet's object (the ground snap's ray starts at its feet); `groundTimer`: the puppet's +0x234.
    void applyToDyn(zd_MDF* dyn, f32 dt, zd_OBJ* object, f32 groundTimer);

    // FUN_1027E370: the maximum speed of the current mode.
    f32 maxSpeed() const;

    core::Vec3 velocity() const { return dir_ * speed_; }  // +0x1C8 · +0x1F8
    f32 speed() const { return speed_; }
    // The DYN's velocity as measured at the start of the update (+0x1D4 · +0x1FC): what the
    // puppet reports as its velocity (vt+0xB0).
    core::Vec3 measuredVelocity() const { return measuredDir_ * measuredSpeed_; }
    // +0x1FC, that velocity's length (the puppet's +0x264 copies it, puppet +0x500).
    f32 measuredSpeed() const { return measuredSpeed_; }

    // Set by the puppet's gait (vt+0x1A0; 1 = run): the maximum speed is RUN's.
    bool running = false;   // +0x20E
    f32 accelScale = 1;     // +0x210: the move input slews it to 0.3 in the air (puppet vt+0xBC)
    f32 scale = 1;          // +0x214
    Mode mode = Mode::Normal;
    f32 aimingFactor = 1;   // the weapon's factor while aiming (+0xDE0 +0x2EC), no weapon yet
    bool snapToGround = false;  // +0x23C: the ground snap (0x10282250); the first-person puppet sets it

private:
    struct SpeedBlock {  // STEERING_SPEED_MAX_* and its SpeedVariation_* (CruisingSpeedVariation)
        f32 max = 0;
        f32 coeff = 1;   // the variation's current coefficient (+0x24); CoeffMin..CoeffMax
    };
    SpeedBlock normal_, run_, climbing_, crawling_, aiming_;
    f32 accel_ = 0, decel_ = 0;             // STEERING_ACCEL_MAX / DECEL_MAX
    bool onZ_ = false;                      // STEERING_ON_Z
    f32 speedZero_ = 0;                     // STEERING_SPEED_ZERO
    core::Vec3 frictionGround_;             // Cv_DYNAMIC_FrictionGround
    f32 minSpeed_ = 0, minTraction_ = 0;    // Cf_DYNAMIC_MinSpeed / MinTraction
    f32 maxStep_ = 0, maxFloorAngleDeg_ = 0;
    zd_MTH_tt_Curve* slopeGravity_ = nullptr;
    core::Vec3 gravity_;                    // DYN_GRAVITY
    bool forceNoDyn_ = false;               // m_bSteering_ForceNoDYN

    // FUN_10282250: the ground snap
    void snapToGroundApply(zd_OBJ* object);

    core::Vec3 dir_{0, 1, 0};  // +0x1C8, unit
    f32 speed_ = 0;            // +0x1F8
    core::Vec3 measuredDir_{0, 1, 0};  // +0x1D4
    f32 measuredSpeed_ = 0;            // +0x1FC
};

}  // namespace rabbids
