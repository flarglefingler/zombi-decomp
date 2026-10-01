// rabbids::PlayableActor's controller input (the move 0x100EEBC0 and the look 0x100EFA70), the
// walk's and the run's commands (0x100F5A50, 0x100F6020) and the arrival tests the behaviours use.
// docs/player.md, Movement and Behaviours.

#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/playable_actor.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {
constexpr core::Vec3 kY{0, 1, 0}, kZ{0, 0, 1};  // DAT_1035C0DC / C0E8

// The walk's and the run's sight and look (0x100F5A50 / 0x100F6020): the body turned by the yaw
// input (cos / sin on its X and Y axes), the look taken into the body's frame (the matrix's
// transpose, 0x100246B0), pitched by the pitch input about X (FUN_10301500), and back through the
// turned axes, normalised. Both are exact.
void turnCommand(zd_EntityCommand& c, const core::Mat4& m, core::Vec3 look, f32 yaw, f32 pitch) {
    const f32* r = m.m;
    core::Vec3 l{r[1] * look.y + r[0] * look.x + r[2] * look.z, r[5] * look.y + r[4] * look.x + r[6] * look.z,
                 r[9] * look.y + r[8] * look.x + r[10] * look.z};
    const f32 cy = std::cos(yaw), sy = std::sin(yaw);
    const core::Vec3 x{r[4] * sy + r[0] * cy, r[5] * sy + r[1] * cy, r[6] * sy + r[2] * cy};
    const core::Vec3 y{r[4] * cy - r[0] * sy, r[5] * cy - r[1] * sy, r[6] * cy - r[2] * sy};
    const core::Vec3 z{r[8], r[9], r[10]};
    c.sight.direction(y);
    c.sight.exact = true;  // +0x80
    l = rotateCW(l, pitch * -1.0f, {1, 0, 0});
    const core::Vec3 w{y.x * l.y + x.x * l.x + z.x * l.z, y.y * l.y + x.y * l.x + z.y * l.z, y.z * l.y + x.z * l.x + z.z * l.z};
    const f32 n = 1.0f / std::sqrt((w.y * w.y + w.x * w.x) + w.z * w.z);
    c.look.direction({w.x * n, w.y * n, w.z * n});
    c.look.exact = true;  // +0xB4
}

// The move part: stay for a zero move (0x1025A5D0), else a relative move at its length
void moveCommand(zd_EntityCommand& c, core::Vec3 v) {
    if (v.x == 0.0f && v.y == 0.0f && v.z == 0.0f) {
        c.stay();
    } else {
        c.relativeMove(v);
        c.speed.value1(std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z));
    }
}
}  // namespace

void PlayableActor::walkCommand() {
    // 0x100F5A50. (The controller's modes 3 and 4, +0x1A0, take the yaw and pitch from a pad's
    // stick or from +0x198 / +0x19C: not the keyboard and mouse.)
    zd_EntityCommand c;
    core::Vec3 v = moveVelocity_;  // +0x864
    if (isRunning(0x46)) v = v * crouchSpeedFactor_;  // Crouched: × m_Crouch_SpeedFactor (+0x8E4)
    moveCommand(c, v);
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);  // vt+0x3C
    const core::Vec3 look = puppet_ ? puppet_->look() : core::Vec3{m.m[4], m.m[5], m.m[6]};
    turnCommand(c, m, look, yaw_, pitch_);
    c.f50 = 2;
    commandSubmit(c);
}

void PlayableActor::runCommand() {
    // 0x100F6020: the walk's, without the crouch's factor (the sight before the move)
    zd_EntityCommand c;
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    const core::Vec3 look = puppet_ ? puppet_->look() : core::Vec3{m.m[4], m.m[5], m.m[6]};
    turnCommand(c, m, look, yaw_, pitch_);
    moveCommand(c, moveVelocity_);
    c.f50 = 2;
    commandSubmit(c);
}

bool PlayableActor::reached(core::Vec3 pos, core::Vec3 up, f32 tolerance) const {
    // vt+0xE8 (0x10256320): the actor object's position, then the puppet's
    auto near = [&](core::Vec3 p) {
        const core::Vec3 d{pos.x - p.x, pos.y - p.y, pos.z - p.z};
        const f32 k = up.x * d.x + up.y * d.y + up.z * d.z;
        const f32 a = d.x - up.x * k, b = d.y - up.y * k, c = d.z - up.z * k;
        return !(tolerance * tolerance < std::fabs(b * b + a * a + c * c));
    };
    if (!near(object->zd_PosGet())) return false;
    if (puppet_ && !near(puppet_->position())) return false;
    return true;
}

bool PlayableActor::reachedOnPath(core::Vec3 prev, core::Vec3 cur, core::Vec3 next, core::Vec3 up, f32 tolerance) const {
    // 0x102564B0
    const core::Vec3 a{cur.x - prev.x, cur.y - prev.y, cur.z - prev.z};
    const core::Vec3 b{next.x - cur.x, next.y - cur.y, next.z - cur.z};
    if (std::fabs(a.x) <= 0.0001f && std::fabs(a.y) <= 0.0001f && std::fabs(a.z) <= 0.0001f) return true;
    bool r = reached(cur, up, tolerance);
    if (!r && (0.0001f < std::fabs(b.x) || 0.0001f < std::fabs(b.y) || 0.0001f < std::fabs(b.z))) {
        // Past `cur`: the actor's side of the plane through it, normal to the path's mean direction
        const f32 ia = 1.0f / std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
        const f32 ib = 1.0f / std::sqrt(b.y * b.y + b.x * b.x + b.z * b.z);
        const core::Vec3 p = object->zd_PosGet();
        r = 0.0f <= (p.y - cur.y) * (ib * b.y + ia * a.y) + (p.x - cur.x) * (ib * b.x + ia * a.x) +
                        (p.z - cur.z) * (ib * b.z + ia * a.z);
    }
    return r;
}

bool PlayableActor::facing(core::Vec3 dir, f32 angle) const {
    // vt+0xEC (0x102566B0): the actor object's sight, then the puppet's
    const f32 c = std::cos(angle);
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    const core::Vec3 s{m.m[4], m.m[5], m.m[6]};
    if (1.0f - c < std::fabs(1.0f - (s.y * dir.y + s.x * dir.x + s.z * dir.z))) return false;
    if (puppet_) {
        const core::Vec3 ps = puppet_->sight();
        if (1.0f - c < std::fabs(1.0f - (ps.y * dir.y + dir.x * ps.x + ps.z * dir.z))) return false;
    }
    return true;
}

core::Vec3 PlayableActor::eye() const {
    // vt+0x5C (0x100534E0): the puppet's vt+0xF0, its cached CamProp1 position (+0x708); the
    // object's position without one
    if (!puppet_) return object->zd_PosGet();
    const core::Mat4& h = puppet_->headFrameCached();
    return {h.m[12], h.m[13], h.m[14]};
}

f32 PlayableActor::maxSpeed() const { return puppet_ ? puppet_->maxSpeed() : 0.0f; }
f32 PlayableActor::speed() const { return puppet_ ? puppet_->animationSpeed() : 0.0f; }

void PlayableActor::moveInput(f32 dt, const ControlInput& in) {
    // 0x100EEBC0 (its first argument, 1 from the explore state and state 8: may run). The stick is in
    // the body's frame: x right, y forward.
    HumanPuppetFPS& puppet = *puppet_;
    const bool canRun = true;
    const MoveTweakData& tw = tweak_;
    const bool canMove = true;   // FUN_100F38C0
    const bool blocked = false;  // FUN_100EC380: no running (and no U-turn) while set
    const bool runAllowed = canRun && !blocked;
    rawStick_ = {};
    core::Vec3 v = in.stick;  // (the calibration curve's factor, FUN_100E3290: 1 without one)
    if (!canMove) {
        v = {};
    } else {
        rawStick_ = v;
        if (std::fabs(v.x) < 0.2f) v.x = 0;
        if (std::fabs(v.y) < 0.2f) v.y = 0;
    }
    // The stick's angle from the X axis, folded into 0..90°, through the axis conversion curve
    // (it pulls the stick toward the nearest axis), unfolded
    const f32 len0 = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const core::Vec3 ref{len0, 0, 0};
    const f32 angle = vecAngle(ref, v, kZ) * 57.295776f;
    const f32 absAngle = std::fabs(angle);
    f32 a = absAngle;
    if (90.0f < absAngle) a = 180.0f - absAngle;
    a = evalCurve(tw.axeConvertionFromPadAngle, a, 0.0f);
    if (90.0f < absAngle) a = 180.0f - a;
    v = rotateCW(ref, (0.0f <= angle ? 1.0f : -1.0f) * a * -0.017453292f, kZ);
    // Each axis blends toward the input at BlendOnJoyForMove per second (a zero blend snaps)
    const f32 blend = std::fmin(1.0f, tw.blendOnJoyForMove * dt);
    blendX_ = blendX_ == 0.0f ? v.x : (v.x - blendX_) * blend + blendX_;
    blendY_ = blendY_ == 0.0f ? v.y : (v.y - blendY_) * blend + blendY_;
    v.x = blendX_;
    v.y = blendY_;
    f32 mag = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const f32 maxSpeed = puppet.maxSpeed();
    uturn_ = false;
    const f32 fromForward = vecAngle(v, kY, kZ);  // positive when the stick is right of forward
    // Running: a full stick, pushed forward, with the run action held
    run_ = false;
    if (0.8f <= mag && tw.runYmaxValue < blendY_) run_ = in.run;
    // (U-turn: FUN_10273F60 and the U-turn action, unless blocked; not implemented)
    f32 strafe = 0;
    if (!runAllowed || !run_) {
        run_ = false;
        strafe = evalCurve(tw.strafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
    } else {
        f32 minPad = tw.runMinPadInputToConsiderStrafing;
        if (minPad == 0.0f) minPad = 0.1f;
        if (minPad < mag) {
            strafe = evalCurve(tw.runStrafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
            if (strafe < -0.3f) {
                strafe = 0;
                uturn_ = true;
            }
        }
        mag = 1.0f;
    }
    f32 k = evalCurve(tw.speedCoefFromPad, mag, mag) * maxSpeed;
    const core::Vec3 local = rotateCW(kY, (fromForward < 0.0f ? -1.0f : 1.0f) * strafe, kZ) * mag;
    f32 mods = 1.0f;
    for (f32 m : speedModifiers_) mods *= m;
    mods *= k;
    // The body's velocity (vt+0x70) and whether it's on the ground (vt+0xCC)
    core::Vec3 vel = puppet.velocity();
    vel.z = 0;
    const f32 hSpeed = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    const bool inAir = !puppet.onGround();
    core::Vec3 dir;
    if (1e-7f < std::fabs(local.x) || 1e-7f < std::fabs(local.y) || 1e-7f < std::fabs(local.z)) {
        const core::Vec3 x = puppet.right(), y = puppet.sight();
        const core::Vec3 w = x * local.x + y * local.y;
        dir = w * (1.0f / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z));
    }
    // The time since the body started moving this way, up to 1 s
    if (inAir || std::fabs(hSpeed) <= 1e-7f || core::dot(vel, dir) < 0.0f) {
        timerSinceMoved_ = 0;
    } else {
        timerSinceMoved_ += dt;
        if (1.0f - timerSinceMoved_ < 0.0f) timerSinceMoved_ = 1.0f;
    }
    // The angle between the sight (horizontal) and the direction
    core::Vec3 sight = puppet.sight();
    sight.z = 0;
    if (std::fabs(sight.x) <= 1e-7f && std::fabs(sight.y) <= 1e-7f) sight = dir;
    const f32 lengths = core::dot(sight, sight) * core::dot(dir, dir);
    f32 strafeAngle;
    if (-lengths < 0.0f) {
        const f32 c = core::dot(sight, dir) / std::sqrt(lengths);
        strafeAngle = c < 1.0f ? (-1.0f < c ? std::acos(c) : 3.1415927f) : 0.0f;
    } else {
        strafeAngle = std::acos(0.0f);
    }
    f32 f = evalCurve(tw.speedFactorFromStrafeAngle, strafeAngle, 1.0f) * mods;
    const f32 depth = puppet.waterDepth();
    if (depth <= 0.0f) {
        if (inAir)
            f *= tw.speedFactorInAir != 0.0f ? tw.speedFactorInAir : 1.0f;
        else
            f *= evalCurve(tw.speedCoefFromTimerSinceMoved, timerSinceMoved_, 1.0f);
    } else {
        f *= evalCurve(tw.speedFactorInWater, depth, 1.0f);
    }
    // The steering's acceleration scale slews at 4/s toward 0.3 in the air
    f32 target = 1.0f;
    if (inAir) {
        target = tw.frictionCoefInAir != 0.0f ? tw.frictionCoefInAir : 1.0f;
    } else if (f < 0.01f) {
        target = tw.frictionCoefStoppingOnGround != 0.0f ? tw.frictionCoefStoppingOnGround : 1.0f;
    }
    const f32 current = puppet.accelScale();
    const f32 diff = target - current;
    if (1e-7f < std::fabs(diff)) {
        f32 step = std::fabs(diff);
        if (dt * 4.0f - step < 0.0f) step = dt * 4.0f;
        puppet.setAccelScale(step * (diff < 0.0f ? -1.0f : 1.0f) + current);
    }
    moveVelocity_ = dir * f;
}

void PlayableActor::lookInput(const ControlInput& in) {
    // 0x100EFA70, the mouse part (the pad's part, with its tweak curves, blends and
    // rotationRunningCoef, isn't implemented: no pad). Radians per frame, no smoothing, no dt.
    const f32 padS = in.padSensitivity;
    yaw_ = (in.padLook.x - in.mouse.x * 3.3333334e-05f) * padS;
    pitch_ = (in.mouse.y * 3.3333334e-05f + in.padLook.y) * padS;
}


}  // namespace rabbids
