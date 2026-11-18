#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::Steering (the puppet's m_Steering, registration in 0x1007BC20; runtime fields from
// 0x102827D0): turns the puppet's move commands into a velocity with acceleration limits, and
// pushes it into the DYN every frame; and turns the body toward the commanded sight.
// docs/player.md, Movement; docs/formats/physics.md, 2.6.
namespace Rabbids {

// A move target (the command block the steering points at, +0x1C4): where to go, how fast, which
// way to face. 0x1025B300 fills it from the actor's command each frame (0x100909D0 has the layout
// and its defaults); the puppet keeps it at +0x68 (vt+0x110, 0x10072770).
struct SteeringTarget {
    Gear::Vec3 pos;            // +0x00
    Gear::Vec3 dir{0, 1, 0};   // +0x0C: the commanded sight, which the sight steering (0x1027E6E0) faces
    Gear::Vec3 up{0, 0, 1};    // +0x18: the commanded up
    Gear::Vec3 look{0, 1, 0};  // +0x24: the commanded look (the view's pitch, 0x1007AEC0)
    Gear::Vec3 delta;          // +0x30: the actor's offset from where the puppet was, taken off pos
    f32 speed = 0;             // +0x3C: the speed to arrive at
    f32 cruiseSpeed = 0;       // +0x40: the speed on the way, further than the acceleration distance

    // +0x44: the command's +0xC0 (the steering's share of the move against the root motion's)
    f32 blend = 0;
    f32 f48 = 0;               // +0x48: the command's +0xC4
    i32 i4C = -1;              // +0x4C: the actor's +0x14C, its command's look type (the look-at runs for 1 to 3)
    bool sightExact = false;   // +0x50: face the sight at once (the command's +0x80)
    bool f51 = false;          // +0x51
};

class Puppet;

class Steering {
public:
    // The puppet's custom flags (vt+0x118, `bits` below) the steering reads:
    // 0x800: no soft-collision push (FUN_1027F950) and, unless the puppet's signal list 1008 is live,
    // gravity and the feet sphere off (FUN_1027FB50). [I] its meaning isn't traced, named by what the steering does
    static constexpr u32 kCustomFlagNoPushNoGravity = 0x800;

    // 0x1000: the magic box's turn gives the sight (FUN_1027E6E0)
    static constexpr u32 kCustomFlagMagicBoxTurn = 0x1000;

    // 0x2000 / 0x4000 / 0x8000: the magic box's move gives the horizontal direction, the horizontal
    // speed and the vertical speed (FUN_10280320); 0x8000 also rebuilds the body from the magic box's sight
    static constexpr u32 kCustomFlagMagicBoxDirection = 0x2000;
    static constexpr u32 kCustomFlagMagicBoxSpeed = 0x4000;
    static constexpr u32 kCustomFlagMagicBoxVertical = 0x8000;

    // 0xE000: the three move flags together; the root motion runs when any is set
    static constexpr u32 kCustomFlagMagicBoxMove = 0xE000;

    // 0x10000: kept at the last root motion (+0x20D)
    static constexpr u32 kCustomFlagBit16 = 0x10000;

    // +0x160 SightSpeedMaxCurve (the spitter's take clears it, 0x100994A0: its turn rate isn't
    // slowed by its speed)
    void sightSpeedCurveSet(MathCurve* curve) { sightSpeedCurve_ = curve; }

    // Reads m_Steering (the instance over rabbids_HumanPuppetFPS.rflxi's defaults).
    void load(const reflx::View& steering);

    // 0x102827D0's links: the puppet (+0x1B0, whose object, categories, command test, custom flags
    // and target the update reads; its +0xC0 the error correction writes) and its DYN (+0x1BC);
    // `bunny`: the puppet is a rabbids::BunnyPuppet (+0x23E, the class test of hash 0xC69212B6),
    // whose DYN's sphere 1 the push into the DYN switches too
    void bind(Puppet* puppet, MDF* dynModifier, bool bunny = false) {
        puppet_ = puppet;
        dyn_ = dynModifier;
        bunny_ = bunny;
    }

    // --- The update (FUN_1027F580: the player's after-apply 0x10074AE0, a zombie body's movement
    // step 0x1008DA80) ---
    // The speed variations' ticks (0x102824B0), the measure (0x10280C60), with a command (0x10272BF0)
    // the wobble (0x10282610) and the GoTo (0x10280FE0; climbing's 0x10281FF0 is climbingGoTo),
    // else the slowing down (0x102808F0); the push (0x1027F950: the soft collision's,
    // `push`, already times the maximum speed); the clamp unless climbing (0x10280A50); the error
    // correction (0x1027F6C0). `avoid`: the obstacle avoidance's yaw, which reaches the steering only
    // through the wobble. The target is the puppet's (+0x1C4 -> its +0x68): the wobble and the Bezier
    // write its position and sight.
    void update(f32 dt, Gear::Vec3 push, f32 avoid);

    // FUN_1027FAF0 (the puppet's after-anim callback for a zombie, its after-apply for the player):
    // the root motion unless +0x21C, then the ragdoll's follow (0x102806F0), then the push into the
    // DYN (0x1027FB50). (Its +0x1A4 == 1 debug display, 0x1027F250, isn't mirrored)
    void afterAnim(f32 dt);

    // FUN_102806F0: with the puppet fully ragdolled (+0x282), the object follows its ragdoll: a
    // ray 1 m down from the ragdoll's (MOTION 1) body 0 (mask 2, world 0, one hit, nothing
    // ignored), the velocity to its hit (or to the body without one) over dt as the speed and
    // direction (0x10282190), the target's sight the way body 5 lies (the puppet's 0x10276160(5,
    // 0.707, −0.707, 0.707)) at once (+0x50)
    void ragdollFollow(f32 dt);

    // FUN_10282190: the speed (+0x1F8) the velocity's length (√((x² + y²) + z²)), and above 1e−4
    // the direction (+0x1C8) the velocity made unit
    void velocitySet(Gear::Vec3 newVelocity);

    // FUN_1027E570: the current mode's STEERING_SPEED_MAX_* set (the compass rose's track-list speed):
    // climbing, crawling, aiming by the category, else RUN when running, else NORMAL
    void maxSpeedSet(f32 maximum);

    // +0x230: the disturbance timer (0.5 s whenever pushed, off the commanded speed or against a
    // wall), which drops the Bezier's start tangent
    f32 disturbance() const { return disturbance_; }

    // +0x1EC: the push the last update added
    Gear::Vec3 push() const { return push_; }

    // 0x102827D0's draws (the steering's init, from the puppet's): each speed block's variation
    // (CruisingSpeedVariation) gets its sine's phase (+0x30, the random table's next x 2 pi) and its
    // current timer (+0x20, the next x its period, +0x2C: 10 from the constructor 0x10282C30), in
    // the blocks' order (normal, run, climbing, crawling, aiming): ten of the gamecode's table
    // (Rabbids/Library/MsvcRuntime.h). 0x102824B0's ticks and re-rolls are tickVariations.
    void initVariations();

    // 0x1027F580's first part: the five variations' ticks (0x102824B0), with the generator's three
    // steps each time one's timer runs out (Rabbids/Library/MsvcRuntime.h)
    void tickVariations(f32 dt);

    // --- The update's parts (FUN_1027F580, update() above) ---
    // FUN_10280C60: the velocity is what the DYN measured after the last apply (walls included), the
    // disturbance timer, the last error correction taken off.
    void measure(f32 dt);

    // FUN_10280FE0: accelerate toward the target (the object at `pos`); with m_bSteering_UseBezier
    // along a cubic curve, the target's sight set to its tangent.
    void goTo(SteeringTarget& target, Gear::Vec3 pos, f32 dt);
    void climbingGoTo(SteeringTarget& target, Gear::Vec3 pos, f32 dt);  // 0x10281FF0

    // FUN_102808F0: no command, the speed decays by DECEL·dt.
    void noCommand(f32 dt);

    // FUN_10280A50: the speed clamped to maxSpeed() (× m_StrafeSpeedCurve of the direction's dot with
    // the body's sight, when there's one).
    void clampToMaxSpeed();
    void rootMotionVerticalScaleSet(f32 verticalScale) { mbVerticalScale_ = verticalScale; }

    // FUN_10280320 (from 0x1027FAF0, after the clamp): the root motion. With the puppet's custom
    // flags (`bits`, its vt+0x118) 0x2000 the magic box's move (`mbMove()`, its vt+0x11C: this
    // frame's, in the world's axes) gives the horizontal direction, with 0x4000 the horizontal
    // speed, with 0x8000 the vertical speed, as velocities over dt. `blend`: the command's +0x44
    // (0x10272BF0 with a command; 0 without), which keeps that share of the steering's own.
    template <typename MbMove>
    void rootMotion(f32 dt, u32 bits, f32 blend, MbMove mbMove) {
        speedBeforeRootMotion_ = speed_;  // +0x200
        rootMotionBit16_ = (bits & kCustomFlagBit16) != 0;  // +0x20D
        if ((bits & kCustomFlagMagicBoxMove) == 0) return;
        rootMotionApply(dt, bits, blend, mbMove());
    }

    // FUN_1027FB50: the values pushed into the DYN every frame, for its next apply. `object`: the
    // puppet's object (the ground snap's ray starts at its feet); `groundTimer`: the puppet's +0x234;
    // `bits`: the puppet's custom flags (vt+0x118).
    void applyToDyn(MDF* dynModifier, f32 dt, OBJ* object, f32 groundTimer, u32 bits);

    // FUN_10280C20, after the apply: the per-frame states cleared (+0x23D, +0x240).
    void frameEnd() {
        noGravityFrame = false;
        maxOverride_ = -1.0f;
    }

    // +0x240: the maximum speed for this frame (cleared by frameEnd; −1 none, the constructor's)
    void maxSpeedOverrideSet(f32 maximum) { maxOverride_ = maximum; }

    // FUN_10282410 (the puppet's placement, vt+0xD8): the speeds (+0x1F8, +0x1FC, +0x200) the
    // target's +0x3C, the directions (+0x1C8, +0x1D4) its sight, the correction (+0x1E0) zero,
    // then the DYN pushed (0x1027FB50) with +0x1B4 and +0x23D set for that push.
    void reset(const SteeringTarget& target, MDF* dynModifier, f32 dt, OBJ* object, f32 groundTimer, u32 bits);

    // 0x1027E610 (the survivors' puppets' takeover): another's directions, correction, speeds, turn
    // rates, running, acceleration scale, scale and sight scale (+0x1C8..+0x218)
    void copyFrom(const Steering& other) {
        dir_ = other.dir_;
        measuredDir_ = other.measuredDir_;
        correction_ = other.correction_;
        speed_ = other.speed_;
        measuredSpeed_ = other.measuredSpeed_;
        rates_[0] = other.rates_[0];
        rates_[1] = other.rates_[1];
        running = other.running;
        accelScale = other.accelScale;
        scale = other.scale;
        sightScale_ = other.sightScale_;
    }

    // FUN_1027E6E0 (from 0x1027F1E0, the puppet's vt+0x6C): the object's `matrix` turned toward
    // the target's sight: at once with its exact byte (or m_bSight_ForceImmediate), else at most
    // SIGHT_ACCEL_MAX / SIGHT_DECEL_MAX / SIGHT_SPEED_MAX in yaw and pitch (radians); its up slerped
    // toward the target's at 0.5 rad/s. With the custom flag 0x1000 (`bits`) the magic box's turn
    // (ACT_CurMBRotGet on `actionKit`) gives the sight instead, and with 0x8000 too the body is rebuilt
    // from it alone. Keeps the turn rates (+0x204 yaw, +0x208 pitch).
    void sight(Gear::Mat4& matrix, const SteeringTarget& target, f32 dt, u32 bits, MDF* actionKit) {
        sight(matrix, target, dt, bits, actionKit, rates_);
    }

    // The same with the turn rates kept elsewhere (the third-person puppet's body frame keeps its
    // own, +0xB24, 0x1007F490)
    void sight(Gear::Mat4& matrix, const SteeringTarget& target, f32 dt, u32 bits, MDF* actionKit, f32 rates[2]);

    // +0x204: the yaw rate the sight steering turned at (rad/s; the puppet's +0x268 copies it)
    f32 yawRate() const { return rates_[0]; }

    // The steering's vt+0 (0x1027E550): both rates set (+0x204, +0x208)
    void ratesSet(f32 yaw, f32 pitch) {
        rates_[0] = yaw;
        rates_[1] = pitch;
    }

    // FUN_1027E370: the maximum speed by the puppet's category (climbing 3, crawling 4, aiming 5),
    // else RUN's or NORMAL's, times the block's variation coefficient and the scale.
    f32 maxSpeed() const;

    Gear::Vec3 velocity() const { return dir_ * speed_; }  // +0x1C8 · +0x1F8
    f32 speed() const { return speed_; }

    // The DYN's velocity as measured at the start of the update (+0x1D4 · +0x1FC): what the
    // puppet reports as its velocity (vt+0xB0).
    Gear::Vec3 measuredVelocity() const { return measuredDir_ * measuredSpeed_; }

    // +0x1FC, that velocity's length (the puppet's +0x264 copies it, puppet +0x500).
    f32 measuredSpeed() const { return measuredSpeed_; }

    // +0x234: the magic box's turn's share for the next sight steering (1 after it); the path
    // following's turn on the spot (0x100A8A60) sets it
    void mbTurnBlendSet(f32 share) { mbTurnBlend_ = share; }

    // +0x218: the sight's turn speed scale (the prepares' m_PrepareGrab_RotationSpeedCoeffCurve, 1
    // again at their exit)
    void sightScaleSet(f32 turnScale) { sightScale_ = turnScale; }

    // +0x21C: no root motion at the next after-animation step (the punch while its soft collision
    // meets the player, 0x100A0F20)
    void rootMotionOffSet() { rootMotionOff_ = true; }

    // +0x238: the magic box's move's time scale for the next root motion (1 after it); the path
    // following's turn on the spot sets it to its distance share (0x100A8A60)
    void mbTimeScaleSet(f32 timeScale) { mbTimeScale_ = timeScale; }

    // +0x1B4: gravity and the feet sphere off (the scripted move's exit clears it, 0x100ADC50)
    void noGravityHoldSet(bool on) { noGravityHold_ = on; }

    // 0x10072530 (the puppet's vt+0xDC) on the steering: when +0x22C differs from `on`, +0x22C, +0x1A9
    // (m_bSteering_ForceNoDYN) and +0x14C (STEERING_ON_Z) all become `on`: the steering moves the object by
    // its velocity in 3D without the DYN (no collision, no gravity, no ground snap). The Fly cheat's
    // (0x100EC380) and the slave puppet's (0x100725C0)
    void unboundSet(bool on) {
        if (unbound_ == on) return;
        unbound_ = m_bSteering_ForceNoDYN = onZ_ = on;
    }

    bool unbound() const { return unbound_; }

    // Set by the puppet's gait (vt+0x1A0; 1 = run; the path following's +0x19C for the zombies):
    // the maximum speed is RUN's.
    bool running = false;  // +0x20E
    f32 accelScale = 1;  // +0x210: the move input slews it to 0.3 in the air (puppet vt+0xBC)
    f32 scale = 1;  // +0x214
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
        f32 timerMin = 0, timerMax = 0;  // +0x00 / +0x04 TimerMin / TimerMax
        f32 coeffMin = 1, coeffMax = 1;  // +0x08 / +0x0C CoeffMin / CoeffMax
        MathCurve* angleCurve = nullptr;  // +0x10 RotationAngleMaxCurve: the wobble's (0x10282610)
        f32 periodMin = 0, periodMax = 0;  // +0x18 / +0x1C RotationPeriodMin / RotationPeriodMax
        f32 coeff = 1;  // the variation's current coefficient (+0x24); CoeffMin..CoeffMax
        f32 timer = 0;  // +0x20 CurrentTimer
        f32 sine = 0;  // +0x28: the sine of its phase (the wobble's)
        f32 period = 10;  // +0x2C (the constructor 0x10282C30)
        f32 phase = 0;  // +0x30
    };

    SpeedBlock normal_, run_, climbing_, crawling_, aiming_;
    f32 accel_ = 0, decel_ = 0;  // STEERING_ACCEL_MAX / DECEL_MAX
    bool onZ_ = false;  // STEERING_ON_Z (+0x14C)
    f32 speedZero_ = 0;  // STEERING_SPEED_ZERO
    MathCurve* sightSpeedCurve_ = nullptr;  // SightSpeedMaxCurve (+0x160)
    f32 maxOverride_ = -1.0f;  // +0x240 (0x1027DFF9, 0x10280C20: −1)
    f32 sightAccel_ = 0;  // SIGHT_ACCEL_MAX (+0x168)
    f32 sightDecel_ = 0;  // SIGHT_DECEL_MAX (+0x16C)
    f32 sightSpeedMax_ = 0;  // SIGHT_SPEED_MAX (+0x170)
    Gear::Vec3 frictionGround_;  // Cv_DYNAMIC_FrictionGround
    f32 minSpeed_ = 0, minTraction_ = 0;  // Cf_DYNAMIC_MinSpeed / MinTraction
    f32 maxStep_ = 0, maxFloorAngleDeg_ = 0;
    MathCurve* slopeGravity_ = nullptr;
    Gear::Vec3 gravity_;  // DYN_GRAVITY
    bool m_bSteering_ForceNoDYN = false;  // m_bSteering_ForceNoDYN (+0x1A9)
    bool unbound_ = false;  // +0x22C: unboundSet's
    bool noGravityHold_ = false;  // +0x1B4: gravity and the feet sphere off (the reset's push)
    bool m_bSight_ForceImmediate = false;  // m_bSight_ForceImmediate (+0x1AA)
    bool m_bSteering_UseBezier = false;  // m_bSteering_UseBezier (+0x1AB)
    MathCurve* m_BezierTangentCurrentPointCurve = nullptr;  // m_BezierTangentCurrentPointCurve (+0x12C)
    MathCurve* m_BezierTangentDestinationPointCurve = nullptr;  // m_BezierTangentDestinationPointCurve (+0x134)
    MathCurve* m_ForwardSpeedCurve = nullptr;  // m_ForwardSpeedCurve (+0x13C)
    MathCurve* m_StrafeSpeedCurve = nullptr;  // m_StrafeSpeedCurve (+0x144)
    f32 successDistance_ = 0;  // STEERING_SUCCESS_DISTANCE (+0x154)
    f32 correctionCoeff_ = 0;  // ERROR_CORRECTION_COEFF (+0x158)
    f32 correctionSpeedMin_ = 0;  // ERROR_CORRECTION_SPEED_MIN (+0x15C)

    // FUN_10282250: the ground snap
    void snapToGroundApply(OBJ* object);
    void rootMotionApply(f32 dt, u32 bits, f32 blend, Gear::Vec3 mb);

    // FUN_1027E180: the sight's maximum turn rate
    f32 sightSpeedMaxGet(const SteeringTarget& target) const;

    // FUN_1027E010: the current mode's speed block (climbing, crawling, aiming by the puppet's
    // category, else run or normal by +0x20E)
    const SpeedBlock& block() const;

    // FUN_1027E070: the puppet object's sight, its z dropped (unless STEERING_ON_Z) and normalised
    // ((0, 1, 0) when too small); the raw sight while climbing
    Gear::Vec3 facing() const;

    // FUN_10282610: the target's position and sight turned about Z
    void wobble(f32 avoid);

    // FUN_10280FE0's Bezier branch: the direction the GoTo takes (`dirTo`, its distance `dist`
    // unchanged), the target's sight set to it
    void bezier(SteeringTarget& target, Gear::Vec3 pos, f32 dt, f32 dist, Gear::Vec3& dirTo);

    // FUN_1027F950
    void pushAdd(Gear::Vec3 push);

    // FUN_1027F6C0
    void errorCorrection(f32 dt);

    Puppet* puppet_ = nullptr;  // +0x1B0
    MDF* dyn_ = nullptr;  // +0x1BC
    bool bunny_ = false;  // +0x23E: the puppet is a rabbids::BunnyPuppet
    f32 disturbance_ = 0;  // +0x230
    Gear::Vec3 push_;  // +0x1EC
    Gear::Vec3 correction_;  // +0x1E0: the error correction's velocity
    f32 speedBeforeRootMotion_ = 0;  // +0x200
    bool rootMotionBit16_ = false;  // +0x20D: the custom flags' bit 0x10000 at the last root motion
    // (+0x20C, the GoTo's "SUCCESS", has no reader: not kept)

    Gear::Vec3 dir_{0, 1, 0};  // +0x1C8, unit
    f32 speed_ = 0;  // +0x1F8
    Gear::Vec3 measuredDir_{0, 1, 0};  // +0x1D4
    f32 measuredSpeed_ = 0;  // +0x1FC
    f32 rates_[2] = {0, 0};  // +0x204 / +0x208: the sight's yaw and pitch rates
    f32 sightScale_ = 1;  // +0x218 (1 from the constructor; the zombies' prepares write it)
    bool rootMotionOff_ = false;  // +0x21C
    f32 mbTurnBlend_ = 1;  // +0x234: the magic box's turn's share (1 each frame)
    f32 mbVerticalScale_ = 1.0f;
    f32 mbTimeScale_ = 1;  // +0x238: the magic box's move's time scale (1 each frame)
};

}  // namespace Rabbids
