#include "rabbids/steering.h"

#include <cmath>

#include "core/log.h"
#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
f32 len(core::Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

void Steering::load(const reflx::View& s) {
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
    slopeGravity_ = curveGet(s.keyField("SlopeGravityCurve").value_or(0));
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

void Steering::measure(zd_MDF* dyn) {
    // FUN_10280C60. The velocity is the DYN's, unless the steering runs without one.
    core::Vec3 v;
    if (forceNoDyn_)
        v = dir_ * speed_;
    else
        g_AIFunctionTable->DYN_SpeedGet(dyn, &v);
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

void Steering::snapToGroundApply(zd_OBJ* object) {
    // FUN_10282250, the ground snap: a ray 0.5 m down from the feet against the physics world
    // (world 0, default query params with the puppet's own bodies ignored, one hit), and the
    // hit's normal taken off the direction, which isn't normalised again: the wanted velocity gets
    // |v| into the surface below. (The caller checks the grace time: the puppet's +0x234 <= 0.)
    physics::Interface& physics = *g_physics_Interface;
    const core::Vec3 origin = object->zd_PosGet();  // the object's vt+0x18
    const core::Vec3 delta{0, 0, -0.5f};
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();
    physics::zd_Ray* ray = physics.zd_RayNew();
    ray->zd_Set(&origin, &delta);
    params->zd_IgnoreObject(object);
    physics::zd_World* world = physics.zd_WorldGet(0);
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* result = physics.zd_CastRayWorld(0, world, ray, 1, params);
    physics.zd_QueriesRun(0);
    if (result && result->zd_CountGet() != 0)
        if (const physics::zd_CastHit* hit = result->zd_HitGet(0)) dir_ = dir_ - hit->normal;
    if (result) physics.zd_ResultRelease(result);
    physics.zd_QueryParamsRelease(params);
    physics.zd_RayRelease(ray);
}

void Steering::applyToDyn(zd_MDF* dyn, f32 dt, zd_OBJ* object, f32 groundTimer) {
    // FUN_1027FB50. "Special" states (wall climbing; puppet flags 0x8000, +0x282, +0x23D) turn
    // off gravity and the feet sphere.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool special = mode == Mode::WallClimbing;
    // The ground snap, once the puppet has been off the ground for its grace time
    if (snapToGround && !onZ_ && !special && groundTimer <= 0.0f) snapToGroundApply(object);
    core::Vec3 wanted = dir_ * speed_;
    if (forceNoDyn_) return;  // (the kinematic path moves the object itself; not the player's)
    ai.DYN_FrictionSet(dyn, &frictionGround_);
    ai.DYN_FrictionModel_MinSpeedSet(dyn, minSpeed_);
    ai.DYN_FrictionModel_MinTractionSet(dyn, minTraction_);
    ai.DYN_FrictionModel_TimeToStopSet(dyn, 1.0f);
    ai.DYN_FlagsSet(dyn, 0x40, 0);  // always collide
    ai.DYN_MaxStepSet(dyn, maxStep_);
    ai.DYN_WallCosAngleSet(dyn, std::cos(maxFloorAngleDeg_ * 0.017453292f));
    core::Vec3 k;
    ai.DYN_FrictionGet(dyn, &k);
    const core::Vec3 traction{k.x * wanted.x, k.y * wanted.y, k.z * wanted.z};
    ai.DYN_TractionSet(dyn, &traction);
    if (!onZ_ && !special) {
        core::Vec3 v;
        ai.DYN_SpeedGet(dyn, &v);
        if (std::fabs(wanted.x) <= minSpeed_ && std::fabs(wanted.y) <= minSpeed_ && std::fabs(wanted.z) <= minSpeed_) {
            // Near-still: don't slide down, and stop sooner
            if (ai.DYN_HasGroundReport(dyn) != 0 && v.z < 0.0f) v.z = 0.0f;
            ai.DYN_FrictionModel_MinSpeedSet(dyn, dt * std::fabs(gravity_.z) * 2.0f);
        }
        wanted.z = v.z + wanted.z;
    }
    ai.DYN_FlagsSet(dyn, 0x200, 0);  // stop on reverse
    ai.DYN_SpeedSet(dyn, &wanted);
    f32 factor = 0.0f;
    if (!special) {
        factor = 1.0f;
        if (slopeGravity_ && ai.DYN_HasGroundReport(dyn) != 0) {
            // The ground's slope as a fraction of the steepest floor: ground report 0's triangle
            // normal (field 1; up, DAT_1035C0E8, if there's none). (FUN_100110E0 then blends it
            // with the direction across the slope; no player curve, not implemented.)
            core::Vec3 n{0, 0, 1};
            ai.DYN_ReportGetV(dyn, 0, 2, 1, &n);
            const f32 slope = std::acos(std::fmin(1.0f, std::fmax(-1.0f, n.z)));
            factor = ai.MTH_FloatCurve(slopeGravity_, slope / (maxFloorAngleDeg_ * 0.017453292f));
        }
    }
    const core::Vec3 gravity = gravity_ * (special ? 0.0f : factor);
    ai.DYN_GravitySet(dyn, &gravity);
    // ZDM 0 (the feet) is off in special states
    ai.DYN_ZDMFlagsSet(dyn, 0, special ? 2 : 0, special ? 0 : 2);
    // (+0x23E: ZDM 1, the head, is also off in states 7 and 4: the crouch; not implemented)
}

}  // namespace rabbids
