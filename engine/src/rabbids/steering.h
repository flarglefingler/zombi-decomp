#pragma once

#include "abi/handles.h"
#include "core/math.h"
#include "reflx/reflection.h"

// rabbids::Steering (the puppet's m_Steering, registration in 0x1007BC20; runtime fields from
// 0x102827D0): turns the puppet's move commands into a velocity with acceleration limits, and
// pushes it into the DYN every frame; and turns the body toward the commanded sight.
// docs/player.md, Movement; docs/formats/physics.md, 2.6.
namespace rabbids {

// A move target (the command block the steering points at, +0x1C4): where to go, how fast, which
// way to face. 0x1025B300 fills it from the actor's command each frame (0x100909D0 has the layout
// and its defaults); the puppet keeps it at +0x68 (vt+0x110, 0x10072770).
struct SteeringTarget {
    core::Vec3 pos;            // +0x00
    core::Vec3 dir{0, 1, 0};   // +0x0C: the commanded sight, which the sight steering (0x1027E6E0) faces
    core::Vec3 up{0, 0, 1};    // +0x18: the commanded up
    core::Vec3 look{0, 1, 0};  // +0x24: the commanded look (the view's pitch, 0x1007AEC0)
    core::Vec3 delta;          // +0x30: the actor's offset from where the puppet was, taken off pos
    f32 speed = 0;             // +0x3C: the speed to arrive at
    f32 cruiseSpeed = 0;       // +0x40: the speed on the way, further than the acceleration distance
    f32 blend = 0;             // +0x44: the command's +0xC0 (the root motion's share of the steering's own)
    f32 f48 = 0;               // +0x48: the command's +0xC4
    i32 i4C = -1;              // +0x4C: the actor's +0x14C
    bool sightExact = false;   // +0x50: face the sight at once (the command's +0x80)
    bool f51 = false;          // +0x51
};

class Steering {
public:
    // The puppet's movement states that change the maximum speed (FUN_102720B0 3, 4, 5).
    enum class Mode { Normal, WallClimbing, Crawling, Aiming };

    // Reads m_Steering (the instance over rabbids_HumanPuppetFPS.rflxi's defaults).
    void load(const reflx::View& steering);
    // 0x102827D0's draws (the steering's init, from the puppet's): each speed block's variation
    // (CruisingSpeedVariation) gets its sine's phase (+0x30, the random table's next x 2 pi) and its
    // current timer (+0x20, the next x its period, +0x2C: 10 from the constructor 0x10282C30), in
    // the blocks' order (normal, run, climbing, crawling, aiming): ten of the gamecode's table
    // (rabbids/random.h). [I] What they drive (0x102824B0's re-rolls) isn't mirrored yet: only the
    // table's cursor moves.
    void initVariations();
    // 0x1027F580's first part: the five variations' ticks (0x102824B0), with the generator's three
    // steps each time one's timer runs out (rabbids/random.h)
    void tickVariations(f32 dt);

    // --- The update (FUN_1027F580, from the puppet's update 0x10074AE0) ---
    // FUN_10280C60: the velocity is what the DYN measured after the last apply (walls included).
    void measure(zd_MDF* dyn);
    // FUN_10280FE0: accelerate toward the target (the object at `pos`).
    void goTo(const SteeringTarget& target, core::Vec3 pos, f32 dt);
    // FUN_102808F0: no command, the speed decays by DECEL·dt.
    void noCommand(f32 dt);
    // FUN_10280A50: the speed clamped to maxSpeed().
    void clampToMaxSpeed();
    // FUN_10280320 (from 0x1027FAF0, after the clamp): the root motion. With the puppet's custom
    // flags (`bits`, its vt+0x118) 0x2000 the magic box's move (`mbMove()`, its vt+0x11C: this
    // frame's, in the world's axes) gives the horizontal direction, with 0x4000 the horizontal
    // speed, with 0x8000 the vertical speed, as velocities over dt. `blend`: the command's +0x44
    // (0x10272BF0 with a command; 0 without), which keeps that share of the steering's own.
    template <typename MbMove>
    void rootMotion(f32 dt, u32 bits, f32 blend, MbMove mbMove) {
        if ((bits & 0xE000u) == 0) return;
        rootMotionApply(dt, bits, blend, mbMove());
    }
    // FUN_1027FB50: the values pushed into the DYN every frame, for its next apply. `object`: the
    // puppet's object (the ground snap's ray starts at its feet); `groundTimer`: the puppet's +0x234;
    // `bits`: the puppet's custom flags (vt+0x118).
    void applyToDyn(zd_MDF* dyn, f32 dt, zd_OBJ* object, f32 groundTimer, u32 bits);
    // FUN_10280C20, after the apply: the per-frame states cleared (+0x23D).
    void frameEnd() { noGravityFrame = false; }
    // FUN_10282410 (the puppet's placement, vt+0xD8): the speeds (+0x1F8, +0x1FC, +0x200) the
    // target's +0x3C, the directions (+0x1C8, +0x1D4) its sight, the correction (+0x1E0) zero,
    // then the DYN pushed (0x1027FB50) with +0x1B4 and +0x23D set for that push.
    void reset(const SteeringTarget& target, zd_MDF* dyn, f32 dt, zd_OBJ* object, f32 groundTimer, u32 bits);

    // FUN_1027E6E0 (from 0x1027F1E0, the puppet's vt+0x6C): the object's matrix `m` turned toward
    // the target's sight: at once with its exact byte (or m_bSight_ForceImmediate), else at most
    // SIGHT_ACCEL_MAX / SIGHT_DECEL_MAX / SIGHT_SPEED_MAX in yaw and pitch (radians); its up slerped
    // toward the target's at 0.5 rad/s. With the custom flag 0x1000 (`bits`) the magic box's turn
    // (ACT_CurMBRotGet on `kit`) gives the sight instead, and with 0x8000 too the body is rebuilt
    // from it alone. Keeps the turn rates (+0x204 yaw, +0x208 pitch).
    void sight(core::Mat4& m, const SteeringTarget& target, f32 dt, u32 bits, zd_MDF* kit);
    // +0x204: the yaw rate the sight steering turned at (rad/s; the puppet's +0x268 copies it)
    f32 yawRate() const { return rates_[0]; }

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
    // +0x23D: this frame, no ground snap, no gravity and no vertical speed kept (the vault's walk-in
    // to a 0x100001D obstacle); cleared after the apply (frameEnd)
    bool noGravityFrame = false;
    // +0x1AC: control bits; bit 2 (the ladder's behaviour 0x44) switches the DYN's apply off and
    // moves the object by the velocity itself (0x1027FB50's other branch)
    u32 controlBits = 0;

private:
    struct SpeedBlock {  // STEERING_SPEED_MAX_* and its SpeedVariation_* (CruisingSpeedVariation, 0x34 bytes)
        f32 max = 0;
        f32 timerMin = 0, timerMax = 0;    // +0x00 / +0x04 TimerMin / TimerMax
        f32 coeffMin = 1, coeffMax = 1;    // +0x08 / +0x0C CoeffMin / CoeffMax
        f32 periodMin = 0, periodMax = 0;  // +0x18 / +0x1C RotationPeriodMin / RotationPeriodMax
        f32 coeff = 1;   // the variation's current coefficient (+0x24); CoeffMin..CoeffMax
        f32 timer = 0;   // +0x20 CurrentTimer
        f32 sine = 0;    // +0x28: the sine of its phase (the wobble's)
        f32 period = 10; // +0x2C (the constructor 0x10282C30)
        f32 phase = 0;   // +0x30
    };
    SpeedBlock normal_, run_, climbing_, crawling_, aiming_;
    f32 accel_ = 0, decel_ = 0;             // STEERING_ACCEL_MAX / DECEL_MAX
    bool onZ_ = false;                      // STEERING_ON_Z (+0x14C)
    f32 speedZero_ = 0;                     // STEERING_SPEED_ZERO
    zd_MTH_tt_Curve* sightSpeedCurve_ = nullptr;  // SightSpeedMaxCurve (+0x160)
    f32 sightAccel_ = 0;                    // SIGHT_ACCEL_MAX (+0x168)
    f32 sightDecel_ = 0;                    // SIGHT_DECEL_MAX (+0x16C)
    f32 sightSpeedMax_ = 0;                 // SIGHT_SPEED_MAX (+0x170)
    core::Vec3 frictionGround_;             // Cv_DYNAMIC_FrictionGround
    f32 minSpeed_ = 0, minTraction_ = 0;    // Cf_DYNAMIC_MinSpeed / MinTraction
    f32 maxStep_ = 0, maxFloorAngleDeg_ = 0;
    zd_MTH_tt_Curve* slopeGravity_ = nullptr;
    core::Vec3 gravity_;                    // DYN_GRAVITY
    bool forceNoDyn_ = false;               // m_bSteering_ForceNoDYN (+0x1A9)
    bool noGravityHold_ = false;            // +0x1B4: gravity and the feet sphere off (the reset's push)
    bool sightImmediate_ = false;           // m_bSight_ForceImmediate (+0x1AA)

    // FUN_10282250: the ground snap
    void snapToGroundApply(zd_OBJ* object);
    void rootMotionApply(f32 dt, u32 bits, f32 blend, core::Vec3 mb);
    // FUN_1027E180: the sight's maximum turn rate
    f32 sightSpeedMaxGet(const SteeringTarget& target) const;

    core::Vec3 dir_{0, 1, 0};  // +0x1C8, unit
    f32 speed_ = 0;            // +0x1F8
    core::Vec3 measuredDir_{0, 1, 0};  // +0x1D4
    f32 measuredSpeed_ = 0;            // +0x1FC
    f32 rates_[2] = {0, 0};    // +0x204 / +0x208: the sight's yaw and pitch rates
    f32 sightScale_ = 1;       // +0x218 (1 from the constructor; [I] no writer for the player)
    f32 mbTurnBlend_ = 1;      // +0x234: the magic box's turn's share (1 each frame)
};

}  // namespace rabbids
