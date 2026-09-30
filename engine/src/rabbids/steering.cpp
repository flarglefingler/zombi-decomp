#include "rabbids/steering.h"

#include <cmath>

#include "cob/cob.h"
#include "core/log.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
f32 len(core::Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

void Steering::load(const reflx::View& s, Curves& curves) {
    Tuning t(s, "m_Steering");
    auto block = [&](const char* max, const char* variation) {
        SpeedBlock b;
        b.max = t.f(max);
        // CruisingSpeedVariation: the coefficient is re-rolled between CoeffMin and CoeffMax
        // every TimerMin..TimerMax s (FUN_102824B0). Every player block has 1 and 1.
        Tuning v(s.structField(variation), variation);
        b.coeff = v.f("CoeffMin");
        if (v.f("CoeffMax") != b.coeff)
            LOG_WARN("steering: %s varies (%g..%g); the random variation isn't implemented", variation, b.coeff,
                     v.f("CoeffMax"));
        return b;
    };
    normal_ = block("STEERING_SPEED_MAX_NORMAL", "SpeedVariation_Normal");
    run_ = block("STEERING_SPEED_MAX_RUN", "SpeedVariation_Run");
    climbing_ = block("STEERING_SPEED_MAX_WALL_CLIMBING", "SpeedVariation_Climbing");
    crawling_ = block("STEERING_SPEED_MAX_CRAWLING", "SpeedVariation_Crawling");
    aiming_ = block("STEERING_SPEED_MAX_AIMING", "SpeedVariation_Aiming");
    if (s.keyField("STEERING_SPEED_MAX_RUN_CURVE").value_or(0))
        LOG_WARN("steering: STEERING_SPEED_MAX_RUN_CURVE isn't implemented; using STEERING_SPEED_MAX_RUN");
    accel_ = t.f("STEERING_ACCEL_MAX");
    decel_ = t.f("STEERING_DECEL_MAX");
    onZ_ = t.b("STEERING_ON_Z");
    speedZero_ = t.f("STEERING_SPEED_ZERO");
    frictionGround_ = t.v("Cv_DYNAMIC_FrictionGround");
    minSpeed_ = t.f("Cf_DYNAMIC_MinSpeed");
    minTraction_ = t.f("Cf_DYNAMIC_MinTraction");
    maxStep_ = t.f("Cf_DYNAMIC_MaxStep");
    maxFloorAngleDeg_ = t.f("Cf_DYNAMIC_MaxFloorAngleDegree");
    slopeGravity_ = curves.get(s.keyField("SlopeGravityCurve").value_or(0));
    gravity_ = t.v("DYN_GRAVITY");
    forceNoDyn_ = t.b("m_bSteering_ForceNoDYN");
    if (t.b("m_bSteering_UseBezier")) LOG_WARN("steering: m_bSteering_UseBezier isn't implemented");
}

f32 Steering::maxSpeed() const {
    // FUN_1027E370 (+0x240, a scripted override, is -1: unset). FUN_1027E010 picks the block
    // whose variation coefficient applies.
    const SpeedBlock* b = running ? &run_ : &normal_;
    f32 m = b->max;
    switch (mode) {
        case Mode::WallClimbing: b = &climbing_; m = b->max; break;
        case Mode::Crawling: b = &crawling_; m = b->max; break;
        case Mode::Aiming: b = &aiming_; m = b->max * aimingFactor; break;
        case Mode::Normal: break;
    }
    return b->coeff * m * scale;
}

void Steering::measure(const dyn::Dyn& dyn) {
    // FUN_10280C60. The velocity is the DYN's, unless the steering runs without one.
    core::Vec3 v = forceNoDyn_ ? dir_ * speed_ : dyn.speed();
    const f32 m = len(v);
    measuredSpeed_ = m;  // +0x1FC / +0x1D4: what the puppet reports as its velocity (vt+0xB0)
    if (0.0001f < m) measuredDir_ = v * (1.0f / m);
    // (+0x230, a timer while the steering and the DYN disagree or a wall stops the puppet, is
    // only read by the Bezier path; the error-correction velocity +0x1E0 is zero without a
    // target error.)
    if (!onZ_) v.z = 0;
    speed_ = len(v);
    if (0.0001f < speed_) dir_ = v * (1.0f / speed_);
}

void Steering::goTo(const SteeringTarget& target, core::Vec3 pos, f32 dt) {
    // FUN_1027E220: the current velocity, speed and direction
    const f32 s0 = speed_;
    core::Vec3 v0 = dir_ * s0;
    if (!onZ_) v0.z = 0;
    core::Vec3 curDir = dir_;
    if (!onZ_) curDir.z = 0;
    if (std::fabs(curDir.x) <= 0.0001f && std::fabs(curDir.y) <= 0.0001f && std::fabs(curDir.z) <= 0.0001f)
        curDir = {0, 1, 0};
    else
        curDir = curDir * (1.0f / len(curDir));

    // The distances needed to reach the target's speed
    const f32 dv = target.speed - s0;
    const f32 accel = accel_ * accelScale, decel = accelScale * decel_;
    f32 distAccel = 0, distBrake = 0;
    if (dv <= 0)
        distBrake = (dv * dv) / (decel * 2.0f);
    else
        distAccel = (dv * dv) / (accel * 2.0f);

    core::Vec3 d = target.pos - pos;
    if (!onZ_) d.z = 0;
    const f32 invDt = 1.0f / dt;
    const f32 needSpeed = std::sqrt(invDt * d.y * invDt * d.y + invDt * d.x * invDt * d.x + invDt * d.z * invDt * d.z);
    const f32 dist = len(d);
    const core::Vec3 dirTo = 0.0001f < dist ? d * (1.0f / dist) : curDir;
    // (m_bSteering_UseBezier bends dirTo; off for the player)

    core::Vec3 nv;
    if (distBrake <= dist || core::dot(dirTo, curDir) < -0.0001f) {
        f32 s;
        if (distAccel < dist) {
            s = target.cruiseSpeed;
            if (!(speedZero_ <= target.speed) && !(s - needSpeed < 0.0f)) s = needSpeed;
        } else {
            s = target.speed;
        }
        const f32 m = maxSpeed();
        if (0.0f <= s - m) s = m;
        const core::Vec3 wanted = dirTo * s;
        const core::Vec3 change = wanted - v0;
        const core::Vec3 need = change * invDt;
        f32 limit = accel;
        if (0.0f < s0 && core::dot(need, v0) < 0.0f) limit = decel;
        const f32 needLen = len(need);
        nv = limit <= needLen ? v0 + change * (limit / needLen) : wanted;
        if (core::dot(nv, v0) < 0.0f) {  // reversing: stop rather than overshoot
            const f32 step = len(nv - v0);
            if (step < std::fabs(v0.x) || step < std::fabs(v0.y) || step < std::fabs(v0.z)) nv = {};
        }
    } else {
        // Braking into the target: DECEL (not scaled), then the exact speed near the end
        f32 s = s0 - decel_ * dt;
        if (s < 0.0f) s = 0.0f;
        if (dist < s * dt) {
            if (dist <= distBrake * 0.16666667f) {
                if (invDt * dv < decel_ * 6.0f) s = target.speed;
            } else {
                s = needSpeed;
            }
        }
        nv = dirTo * s;
    }
    speed_ = len(nv);
    if (0.0001f < speed_) dir_ = nv * (1.0f / speed_);
}

void Steering::noCommand(f32 dt) {
    // FUN_102808F0
    f32 s = speed_ - decel_ * dt;
    if (s < 0.0f) s = 0.0f;
    const core::Vec3 v = dir_ * s;
    speed_ = len(v);
    if (0.0001f < speed_) dir_ = v * (1.0f / speed_);
}

void Steering::clampToMaxSpeed() {
    // FUN_10280A50 (m_ForwardSpeedCurve, null for the player, would scale the maximum by the
    // direction's dot with the sight)
    f32 s = speed_;
    if (0.0001f < std::fabs(s)) {
        const f32 m = maxSpeed();
        if (m - s < 0.0f) s = m;
    }
    const core::Vec3 v = dir_ * s;
    speed_ = len(v);
    if (0.0001f < speed_) dir_ = v * (1.0f / speed_);
}

void Steering::applyToDyn(dyn::Dyn& dyn, f32 dt, core::Vec3 pos, f32 groundTimer, const cob::World* world) {
    // FUN_1027FB50. "Special" states (wall climbing; puppet flags 0x8000, +0x282, +0x23D) turn
    // off gravity and the feet sphere.
    const bool special = mode == Mode::WallClimbing;
    // FUN_10282250, the ground snap: once the puppet has been off the ground for its grace time
    // (+0x234 <= 0), a ray 0.5 m down from the feet (physics::Interface, world 0, the puppet's
    // bodies ignored, one hit) and the hit's normal taken off the direction, which isn't
    // normalised again: the wanted velocity gets |v| into the surface below
    if (snapToGround && !onZ_ && !special && groundTimer <= 0.0f && world) {
        cob::World::RayHit hit;
        if (world->rayCast(pos, {0, 0, -0.5f}, hit)) dir_ = dir_ - hit.normal;
    }
    core::Vec3 wanted = dir_ * speed_;
    if (forceNoDyn_) return;  // (the kinematic path moves the object itself; not the player's)
    dyn.frictionSet(frictionGround_);
    dyn.frictionModelMinSpeedSet(minSpeed_);
    dyn.frictionModelMinTractionSet(minTraction_);
    dyn.frictionModelTimeToStopSet(1.0f);
    dyn.flagsSet(dyn::flag::AlwaysCollide, 0);
    dyn.maxStepSet(maxStep_);
    dyn.wallCosAngleSet(std::cos(maxFloorAngleDeg_ * 0.017453292f));
    const core::Vec3 k = dyn.friction();
    dyn.tractionSet({k.x * wanted.x, k.y * wanted.y, k.z * wanted.z});
    if (!onZ_ && !special) {
        core::Vec3 v = dyn.speed();
        if (std::fabs(wanted.x) <= minSpeed_ && std::fabs(wanted.y) <= minSpeed_ && std::fabs(wanted.z) <= minSpeed_) {
            // Near-still: don't slide down, and stop sooner
            if (dyn.hasGroundReport() && v.z < 0.0f) v.z = 0.0f;
            dyn.frictionModelMinSpeedSet(dt * std::fabs(gravity_.z) * 2.0f);
        }
        wanted.z = v.z + wanted.z;
    }
    dyn.flagsSet(dyn::flag::StopOnReverse, 0);
    dyn.speedSet(wanted);
    f32 factor = 0.0f;
    if (!special) {
        factor = 1.0f;
        if (slopeGravity_ && dyn.hasGroundReport()) {
            // The ground's slope as a fraction of the steepest floor. (FUN_100110E0 then blends it
            // with the direction across the slope; no player curve, not implemented.)
            if (const dyn::Dyn::Report* g = dyn.report(0, dyn::kGround)) {
                const f32 slope = std::acos(std::fmin(1.0f, std::fmax(-1.0f, g->triangleNormal.z)));
                factor = slopeGravity_->evaluate(slope / (maxFloorAngleDeg_ * 0.017453292f));
            }
        }
    }
    dyn.gravitySet(gravity_ * (special ? 0.0f : factor));
    // ZDM 0 (the feet) is off in special states
    dyn.zdmFlagsSet(0, special ? 2 : 0, special ? 0 : 2);
    // (+0x23E: ZDM 1, the head, is also off in states 7 and 4: the crouch; not implemented)
}

}  // namespace rabbids
