#include "Rabbids/Puppet/Steering.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {
f32 len(Gear::Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

Gear::Vec3 unit(Gear::Vec3 v) {
    const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (l == 0.0f) return {};
    const f32 k = 1.0f / l;
    return {v.x * k, v.y * k, v.z * k};
}

// An angle brought into −π..π the DLL's way
f32 wrapAngle(f32 a) {
    a = a - f32(int(a * 0.15915494f)) * 6.2831855f;
    if (3.1415927f < std::fabs(a)) a = a - (a < 0.0f ? -1.0f : 1.0f) * 6.2831855f;
    return a;
}

// The rotation rows (X, Y, Z) of FUN_102FF9F0(up, sight): Y the sight, Z the up, X = Y × Z
// (with Y.x + 1 when they're parallel), then Y = Z × X
void rowsFromUpSight(Gear::Vec3 up, Gear::Vec3 sight, Gear::Vec3 rows[3]) {
    Gear::Vec3 y = unit(sight), z = unit(up), x;
    x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        y.x = y.x + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - z.z * y.x, z.y * y.x - y.y * z.x};
    }

    x = unit(x);
    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x};
    rows[0] = x;
    rows[1] = y;
    rows[2] = z;
}

// FUN_102FF6F0(sight, up): Y the sight, Z the up, X = Y × Z (with Z.y + 1 when they're parallel),
// then Z = X × Y
void rowsFromSightUp(Gear::Vec3 sight, Gear::Vec3 up, Gear::Vec3 rows[3]) {
    Gear::Vec3 y = unit(sight), z = unit(up), x;
    x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        z.y = z.y + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }

    x = unit(x);
    z = {y.z * x.y - y.y * x.z, y.x * x.z - y.z * x.x, y.y * x.x - y.x * x.y};
    rows[0] = x;
    rows[1] = y;
    rows[2] = z;
}
}  // namespace

void Steering::load(const reflx::View& s) {
    Tuning tuning(s, "m_Steering");
    auto block = [&](const char* max, const char* variation) {
        SpeedBlock b;
        b.max = tuning.readFloat(max);

        // CruisingSpeedVariation (0x34 bytes, registration near 0x10282D02): the coefficient is
        // re-rolled between CoeffMin and CoeffMax every TimerMin..TimerMax s (FUN_102824B0), 1 from
        // the constructor (0x10282C30). Every player block has 1 and 1. RotationAngleMaxCurve (+0x10)
        // drives the target's wobble with a command (0x10282610, the zombies' blocks only)
        Tuning v(s.structField(variation), variation);
        b.timerMin = v.readFloat("TimerMin");
        b.timerMax = v.readFloat("TimerMax");
        b.coeffMin = v.readFloat("CoeffMin");
        b.coeffMax = v.readFloat("CoeffMax");
        b.periodMin = v.readFloat("RotationPeriodMin");
        b.periodMax = v.readFloat("RotationPeriodMax");
        b.angleCurve = curveGet(s.structField(variation).keyField("RotationAngleMaxCurve").value_or(0));

        return b;
    };

    normal_ = block("STEERING_SPEED_MAX_NORMAL", "SpeedVariation_Normal");
    run_ = block("STEERING_SPEED_MAX_RUN", "SpeedVariation_Run");
    climbing_ = block("STEERING_SPEED_MAX_WALL_CLIMBING", "SpeedVariation_Climbing");
    crawling_ = block("STEERING_SPEED_MAX_CRAWLING", "SpeedVariation_Crawling");
    aiming_ = block("STEERING_SPEED_MAX_AIMING", "SpeedVariation_Aiming");
    // STEERING_SPEED_MAX_RUN_CURVE (+0x40) isn't implemented: STEERING_SPEED_MAX_RUN is used (OT-0355)
    accel_ = tuning.readFloat("STEERING_ACCEL_MAX");
    decel_ = tuning.readFloat("STEERING_DECEL_MAX");
    onZ_ = tuning.readBool("STEERING_ON_Z");
    speedZero_ = tuning.readFloat("STEERING_SPEED_ZERO");
    sightSpeedCurve_ = curveGet(s.keyField("SightSpeedMaxCurve").value_or(0));
    sightAccel_ = tuning.readFloat("SIGHT_ACCEL_MAX");
    sightDecel_ = tuning.readFloat("SIGHT_DECEL_MAX");
    sightSpeedMax_ = tuning.readFloat("SIGHT_SPEED_MAX");
    m_bSight_ForceImmediate = tuning.readBool("m_bSight_ForceImmediate");
    frictionGround_ = tuning.readVec3("Cv_DYNAMIC_FrictionGround");

    minSpeed_ = tuning.readFloat("Cf_DYNAMIC_MinSpeed");
    minTraction_ = tuning.readFloat("Cf_DYNAMIC_MinTraction");
    maxStep_ = tuning.readFloat("Cf_DYNAMIC_MaxStep");
    maxFloorAngleDeg_ = tuning.readFloat("Cf_DYNAMIC_MaxFloorAngleDegree");
    slopeGravity_ = curveGet(s.keyField("SlopeGravityCurve").value_or(0));
    gravity_ = tuning.readVec3("DYN_GRAVITY");
    m_bSteering_ForceNoDYN = tuning.readBool("m_bSteering_ForceNoDYN");
    m_bSteering_UseBezier = tuning.readBool("m_bSteering_UseBezier");
    m_BezierTangentCurrentPointCurve = curveGet(s.keyField("m_BezierTangentCurrentPointCurve").value_or(0));
    m_BezierTangentDestinationPointCurve = curveGet(s.keyField("m_BezierTangentDestinationPointCurve").value_or(0));
    m_ForwardSpeedCurve = curveGet(s.keyField("m_ForwardSpeedCurve").value_or(0));
    m_StrafeSpeedCurve = curveGet(s.keyField("m_StrafeSpeedCurve").value_or(0));
    successDistance_ = tuning.readFloat("STEERING_SUCCESS_DISTANCE");
    correctionCoeff_ = tuning.readFloat("ERROR_CORRECTION_COEFF");
    correctionSpeedMin_ = tuning.readFloat("ERROR_CORRECTION_SPEED_MIN");
}

const Steering::SpeedBlock& Steering::block() const {
    // FUN_1027E010
    if (puppet_ && puppet_->category(3)) return climbing_;
    if (puppet_ && puppet_->category(4)) return crawling_;
    if (puppet_ && puppet_->category(5)) return aiming_;

    return running ? run_ : normal_;
}

Gear::Vec3 Steering::facing() const {
    // FUN_1027E070: the object's sight (vt+0x2C)
#pragma clang fp contract(off)
    Gear::Vec3 s = puppet_->object->sightGet();
    if (puppet_->category(3)) return s;
    if (!onZ_) s.z = 0.0f;
    if (std::fabs(s.x) <= 0.0001f && std::fabs(s.y) <= 0.0001f && std::fabs(s.z) <= 0.0001f) return {0, 1, 0};
    const f32 k = 1.0f / std::sqrt(s.y * s.y + s.x * s.x + s.z * s.z);

    return {k * s.x, k * s.y, k * s.z};
}

void Steering::maxSpeedSet(f32 s) {
    // FUN_1027E570
    if (puppet_ && puppet_->category(3)) {
        climbing_.max = s;
    } else if (puppet_ && puppet_->category(4)) {
        crawling_.max = s;
    } else if (puppet_ && puppet_->category(5)) {
        aiming_.max = s;
    } else if (running) {
        run_.max = s;
    } else {
        normal_.max = s;
    }
}

void Steering::update(f32 dt, Gear::Vec3 push, f32 avoid) {
    // FUN_1027F580
    tickVariations(dt);
    measure(dt);
    if (puppet_->hasCommand()) {
        wobble(avoid);
        if (puppet_->category(3))
            climbingGoTo(puppet_->targetMutable(), puppet_->position(), dt);
        else
            goTo(puppet_->targetMutable(), puppet_->position(), dt);
    } else {
        noCommand(dt);
    }

    pushAdd(push);
    if (!puppet_->category(3)) clampToMaxSpeed();
    errorCorrection(dt);
}

void Steering::afterAnim(f32 dt) {
    // FUN_1027FAF0: the root motion unless +0x21C (the punch's contact sets it), which is cleared,
    // then the ragdoll's follow (0x102806F0), then 0x1027FB50
    if (!rootMotionOff_) {
        const u32 bits = puppet_->customFlags();  // vt+0x118
        const f32 blend = puppet_->hasCommand() ? puppet_->target().blend : 0.0f;
        rootMotion(dt, bits, blend, [&] { return puppet_->mbMove(); });
    }

    rootMotionOff_ = false;
    mbVerticalScale_ = 1.0f;
    ragdollFollow(dt);
    applyToDyn(dyn_, dt, puppet_->object, puppet_->groundTimer(), puppet_->customFlags());
}

void Steering::ragdollFollow(f32 dt) {
    // FUN_102806F0
#pragma clang fp contract(off)
    if (!puppet_->ragdollFull()) return;
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(puppet_->object, 0x44, 1);
    if (!motion) return;
    physics::Interface& phys = *g_physics_Interface;
    Gear::Vec3 point;
    phys.entityGet(motion)->bodyGet(0)->positionGet(&point);  // vt+0x2C, vt+0x28(0), vt+0x84
    physics::QueryParams* params = phys.queryParamsNew();         // vt+0xF4
    physics::Ray* ray = phys.rayNew();                            // vt+0xBC
    const Gear::Vec3 down{0.0f, 0.0f, -1.0f};

    ray->set(&point, &down);   // vt+8
    params->queryMaskSet(2, 0);  // +0x10 / +0x14
    physics::World* world = phys.worldGet(0);
    ray->commit();     // vt+0x10
    params->commit();  // vt+8
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    phys.queriesRun(0);  // vt+0xFC
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->countGet() != 0 ? result->hitGet(0) : nullptr;
        point = hit->position;  // +0x1C
    }

    const Gear::Vec3 pos = puppet_->object->posGet();  // vt+0x18
    const f32 r = 1.0f / dt;
    velocitySet({(point.x - pos.x) * r, (point.y - pos.y) * r, (point.z - pos.z) * r});  // 0x10282190
    SteeringTarget& t = puppet_->targetMutable();  // +0x1C4
    t.dir = puppet_->ragdollSight(5, 0.707f, -0.707f, 0.707f);  // 0x10276160 (0x3F34FDF4)
    t.sightExact = true;  // +0x50

    // 0x1003C1F0: the result (vt+0xB8), the params (vt+0xF8), the ray (vt+0xC0) released
    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}

void Steering::velocitySet(Gear::Vec3 v) {
    // FUN_10282190
#pragma clang fp contract(off)
    speed_ = std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);  // +0x1F8
    if (!(0.0001f < speed_)) return;
    dir_ = v;  // +0x1C8
    const f32 k = 1.0f / std::sqrt((dir_.x * dir_.x + dir_.y * dir_.y) + dir_.z * dir_.z);
    dir_ = {dir_.x * k, dir_.y * k, dir_.z * k};
}

void Steering::wobble(f32 avoid) {
    // FUN_10282610: only with the block's RotationAngleMaxCurve (the zombies' normal and run blocks)
#pragma clang fp contract(off)
    const SpeedBlock& b = block();
    if (!b.angleCurve) return;
    SteeringTarget& t = puppet_->targetMutable();
    const Gear::Vec3 p = puppet_->position();
    Gear::Vec3 d{t.pos.x - p.x, t.pos.y - p.y, t.pos.z - p.z};
    const f32 m = maxSpeed();
    const f32 len = std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);

    // (MTH_FloatCurveMarkerSet with the debug display, +0x1A4 == 1: the curve editor's marker only)
    const f32 c = g_AIFunctionTable->MTH_FloatCurve(b.angleCurve, len / m);
    const f32 a = c * b.sine * (1.0f / std::sqrt(m)) + avoid;
    d = rotateCW(d, a, {0, 0, 1});  // 0x10301500 (DAT_1035C0E8)
    const Gear::Vec3 p2 = puppet_->position();
    t.pos = {p2.x + d.x, p2.y + d.y, p2.z + d.z};
    t.dir = rotateCW(t.dir, a, {0, 0, 1});
}

void Steering::bezier(SteeringTarget& t, Gear::Vec3 pos, f32 dt, f32 dist, Gear::Vec3& dirTo) {
    // FUN_10280FE0's branch (0x1028131D..0x10281826), when dist > 0.3 × the maximum speed
#pragma clang fp contract(off)
    // The start tangent: the body's sight (0x1027E070), or the move's direction while disturbed
    Gear::Vec3 face = facing();
    Gear::Vec3 start = face;
    if (0.0f < disturbance_) {
        start = dir_;
        if (!onZ_) start.z = 0.0f;
        if (std::fabs(start.x) <= 0.0001f && std::fabs(start.y) <= 0.0001f && std::fabs(start.z) <= 0.0001f) {
            start = {0, 1, 0};
        } else {
            const f32 k = 1.0f / std::sqrt(start.y * start.y + start.x * start.x + start.z * start.z);
            start = {k * start.x, k * start.y, k * start.z};
        }
    }

    Gear::Vec3 p0 = pos, sight = t.dir, p3 = t.pos;
    if (!onZ_) {
        p0.z = 0.0f;
        start.z = 0.0f;
        sight.z = 0.0f;
        p3.z = 0.0f;
    }

    // The tangents' lengths: min(dist / 2, 2) unless their curves (of the distance) say; the start's
    // times m_ForwardSpeedCurve(dot(the way to the target, the body's sight)), 0 while disturbed
    f32 tc = dist * 0.5f;
    if (2.0f - tc < 0.0f) tc = 2.0f;
    f32 td = tc;
    if (m_BezierTangentCurrentPointCurve)
        tc = g_AIFunctionTable->MTH_FloatCurve(m_BezierTangentCurrentPointCurve, dist);
    if (m_ForwardSpeedCurve) {
        const f32 dot = dirTo.y * face.y + dirTo.x * face.x + face.z * dirTo.z;
        tc = g_AIFunctionTable->MTH_FloatCurve(m_ForwardSpeedCurve, dot) * tc;
    }

    if (0.0f < disturbance_) tc = 0.0f;
    if (m_BezierTangentDestinationPointCurve)
        td = g_AIFunctionTable->MTH_FloatCurve(m_BezierTangentDestinationPointCurve, dist);
    const Gear::Vec3 p1{p0.x + start.x * tc, p0.y + start.y * tc, start.z * tc + p0.z};
    const Gear::Vec3 p2{p3.x - sight.x * td, p3.y - sight.y * td, p3.z - td * sight.z};

    // 0x10011120 (de Casteljau) at t = the maximum speed × dt / dist: the point and the tangent
    const f32 u = maxSpeed() * dt / dist;
    Gear::Vec3 tangent;
    if (u <= 0.0f) {
        tangent = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
    } else if (1.0f <= u) {
        tangent = {p3.x - p2.x, p3.y - p2.y, p3.z - p2.z};
    } else {
        auto lerp = [u](f32 a, f32 b) { return (b - a) * u + a; };
        const Gear::Vec3 a{lerp(p0.x, p1.x), lerp(p0.y, p1.y), lerp(p0.z, p1.z)};
        const Gear::Vec3 b{lerp(p1.x, p2.x), lerp(p1.y, p2.y), lerp(p1.z, p2.z)};
        const Gear::Vec3 ab{lerp(a.x, b.x), lerp(a.y, b.y), lerp(a.z, b.z)};
        const Gear::Vec3 c{lerp(p2.x, p3.x), lerp(p2.y, p3.y), lerp(p2.z, p3.z)};
        const Gear::Vec3 bc{lerp(b.x, c.x), lerp(b.y, c.y), lerp(b.z, c.z)};

        tangent = {bc.x - ab.x, bc.y - ab.y, bc.z - ab.z};
    }

    if (0.0001f < std::fabs(tangent.x) || 0.0001f < std::fabs(tangent.y) || 0.0001f < std::fabs(tangent.z)) {
        const f32 k = 1.0f / std::sqrt(tangent.y * tangent.y + tangent.x * tangent.x + tangent.z * tangent.z);
        dirTo = {tangent.x * k, tangent.y * k, tangent.z * k};
        t.dir = dirTo;  // the target's sight (+0xC): the body turns along the curve
    }
    // (the debug display, +0x1A4 == 1, draws the curve)
}

void Steering::pushAdd(Gear::Vec3 push) {
    // FUN_1027F950: +0x22D = not climbing and no custom flag 0x800; then the push kept (+0x1EC) and
    // added to the velocity, or zeroed
#pragma clang fp contract(off)
    const u32 bits = puppet_->customFlags();  // vt+0x118
    if (puppet_->category(3) || (bits & 0x800u)) {
        push_ = {};
        return;
    }

    push_ = push;
    const f32 s = speed_;
    const f32 x = push_.x + dir_.x * s, y = push_.y + dir_.y * s, z = push_.z + dir_.z * s;
    speed_ = std::sqrt(y * y + x * x + z * z);
    if (0.0001f < speed_) {
        const f32 k = 1.0f / std::sqrt(x * x + y * y + z * z);
        dir_ = {x * k, y * k, z * k};
    }
}

void Steering::errorCorrection(f32 dt) {
    // FUN_1027F6C0: toward the target's error (+0x30, the actor's offset from where the puppet was;
    // its z dropped unless STEERING_ON_Z) at max(ERROR_CORRECTION_COEFF × the speed,
    // ERROR_CORRECTION_SPEED_MIN), at most the error over dt; the puppet's +0xC0 the move it makes
    // this frame, which the actor's follow takes off (0x1025B140)
#pragma clang fp contract(off)
    const SteeringTarget& t = puppet_->target();
    const f32 ex = t.delta.x, ey = t.delta.y, ez = onZ_ ? t.delta.z : 0.0f;
    const f32 len = std::sqrt(ex * ex + ey * ey + ez * ez);

    correction_ = {};
    Gear::Vec3 move{};
    if (0.0001f < std::fabs(len)) {
        f32 c = correctionCoeff_ * speed_;
        if (c - correctionSpeedMin_ < 0.0f) c = correctionSpeedMin_;
        f32 k = len / dt;
        if (c - len / dt < 0.0f) k = c;
        k = k / len;
        correction_ = {k * ex, k * ey, k * ez};
        const f32 s = speed_;
        const f32 y = dir_.y * s + correction_.y, x = correction_.x + s * dir_.x, z = correction_.z + dir_.z * s;
        speed_ = std::sqrt(y * y + x * x + z * z);
        if (0.0001f < speed_) {
            const f32 n = 1.0f / std::sqrt(x * x + y * y + z * z);
            dir_ = {x * n, y * n, z * n};
        }

        move = {correction_.x * dt, dt * correction_.y, correction_.z * dt};
    }

    puppet_->steeringCorrectionSet(move);
}

void Steering::tickVariations(f32 dt) {
    // 0x1027F580's five 0x102824B0: the timer down by dt, the sine at its phase; at 0 the timer, the
    // coefficient and the period re-rolled with the gamecode's generator (three steps), the phase
    // kept continuous
#pragma clang fp contract(off)
    SpeedBlock* blocks[5] = {&normal_, &run_, &climbing_, &crawling_, &aiming_};
    const f32 k = 7.62945273891e-06f;  // (the DLL's single-precision operations, no fused multiply-adds)
    for (SpeedBlock* b : blocks) {
        const f32 t = b->timer - dt;
        b->timer = t;
        const f32 f = (t * 6.2831855f) / b->period + b->phase;
        b->sine = std::sin(f);
        if (t <= 0.0f) {
            b->timer = f32(i32(g_zd_Random.step())) * (b->timerMax - b->timerMin) * k + b->timerMin;
            b->coeff = f32(i32(g_zd_Random.step())) * (b->coeffMax - b->coeffMin) * k + b->coeffMin;
            const f32 p = f32(i32(g_zd_Random.step())) * (b->periodMax - b->periodMin) * k + b->periodMin;
            b->period = p;
            b->phase = f - (b->timer * 6.2831855f) / p;
        }
    }
}

void Steering::initVariations() {
    // 0x102827D0's table draws
    SpeedBlock* blocks[5] = {&normal_, &run_, &climbing_, &crawling_, &aiming_};
    for (SpeedBlock* b : blocks) {
        b->phase = g_zd_RandomTable.next() * 6.2831855f;
        b->timer = g_zd_RandomTable.next() * b->period;
    }
}

f32 Steering::maxSpeed() const {
    // FUN_1027E370: +0x240 when set (0 or more: the player's explosion knock-back's 20 for its
    // frame, Rabbids/Behaviours/Player/PlayerHit.h), else the maximum by the
    // puppet's category (0x102720B0 3, 4, 5 on +0x1B0) as FUN_1027E010 picks the block whose variation
    // coefficient applies: climbing (+0x7C), crawling (+0xB4), aiming (+0xEC, times the playable
    // actor's weapon in use's m_AimMoveCoef: +0xBC vt+0xAC -> vt+0x12C -> +0xDE0 -> +0x2EC), else
    // RUN (+0x3C) when running (+0x20E; its curve +0x40 isn't implemented, see load()), else NORMAL
    // (+0x4). Then times the coefficient and the scale (+0x214). (The DLL reads +0xDE0 without
    // testing the playable actor, which only a player in category 5 has. Its last factor, the
    // global options' bit 6 (DAT_10379E8C +0x10CC +0x84) with an actor of type 0x15, isn't
    // mirrored: [I] not traced.)
    const SpeedBlock& b = block();
    f32 m;

    if (0.0f <= maxOverride_) {
        m = maxOverride_;
    } else if (puppet_ && puppet_->category(3)) {
        m = climbing_.max;
    } else if (puppet_ && puppet_->category(4)) {
        m = crawling_.max;
    } else if (puppet_ && puppet_->category(5)) {
        m = aiming_.max;
        Entity* actor = puppet_->entity() ? puppet_->entity()->actorGet() : nullptr;
        if (Entity* playable = actor ? actor->playableGet() : nullptr)
            if (const Weapon_Entity* w = static_cast<PlayableActor*>(playable)->weaponInUse()) m = w->aimMoveCoef() * m;
    } else {
        m = running ? run_.max : normal_.max;
    }

    return b.coeff * m * scale;
}

void Steering::measure(f32 dt) {
    // FUN_10280C60. The velocity is the DYN's, unless the steering runs without one (+0x1A9) or a
    // control bit moves the object itself (+0x1AC).
    Gear::Vec3 v;
    const bool dynOn = !m_bSteering_ForceNoDYN && controlBits == 0;
    if (!dynOn)
        v = dir_ * speed_;
    else
        g_AIFunctionTable->DYN_SpeedGet(dyn_, &v);
    const f32 m = len(v);
    measuredSpeed_ = m;  // +0x1FC / +0x1D4: what the puppet reports as its velocity (vt+0xB0)
    if (0.0001f < m) measuredDir_ = v * (1.0f / m);
    if (!onZ_) v.z = 0;
    {
        // The disturbance timer (+0x230): 0.5 s while pushed, off the commanded speed (+0x1F8) by
        // more than 0.05, or against a wall; else it counts down, and after a root motion with the
        // custom flag 0x10000 (+0x20D) the velocity is the steering's direction at the speed it had
        // before (+0x200), not the DYN's
#pragma clang fp contract(off)
        const f32 horizontal = std::sqrt(v.z * v.z + (v.x * v.x + v.y * v.y));
        const bool calm =
            !(0.0001f < std::fabs(push_.x) || 0.0001f < std::fabs(push_.y) || 0.0001f < std::fabs(push_.z)) &&
            std::fabs(horizontal - speed_) <= 0.05f;
        const bool wall = dynOn && g_AIFunctionTable->DYN_HasWallReport(dyn_) != 0;

        if (!calm || wall) {
            disturbance_ = 0.5f;
        } else {
            if (rootMotionBit16_)
                v = {dir_.x * speedBeforeRootMotion_, dir_.y * speedBeforeRootMotion_, dir_.z * speedBeforeRootMotion_};
            const f32 t = disturbance_ - dt;
            disturbance_ = -t < 0.0f ? t : 0.0f;
        }

        // The last error correction (+0x1E0) taken off
        v = {v.x - correction_.x, v.y - correction_.y, v.z - correction_.z};
    }

    speed_ = len(v);
    if (0.0001f < speed_) dir_ = v * (1.0f / speed_);
}

void Steering::climbingGoTo(SteeringTarget& target, Gear::Vec3 pos, f32 dt) {
    // 0x10281FF0: the displacement over one frame becomes the wanted 3D velocity, capped at
    // 0x1027E370's current maximum. It has no acceleration, ground projection or braking branch.
    if (dt <= 0.0f) return;
    const f32 inv = 1.0f / dt;
    Gear::Vec3 v{(target.pos.x - pos.x) * inv, (target.pos.y - pos.y) * inv, (target.pos.z - pos.z) * inv};
    f32 s = len(v);
    const f32 maximum = maxSpeed();

    if (maximum < s) {
        const f32 k = maximum / s;
        v = v * k;
        s = len(v);
    }

    speed_ = s;
    if (0.0001f < s) dir_ = v * (1.0f / s);
}

void Steering::goTo(SteeringTarget& target, Gear::Vec3 pos, f32 dt) {
    // FUN_1027E220: the current velocity, speed and direction
    const f32 s0 = speed_;
    Gear::Vec3 v0 = dir_ * s0;
    if (!onZ_) v0.z = 0;
    Gear::Vec3 curDir = dir_;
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

    Gear::Vec3 d = target.pos - pos;
    if (!onZ_) d.z = 0;
    const f32 invDt = 1.0f / dt;
    const f32 needSpeed = std::sqrt(invDt * d.y * invDt * d.y + invDt * d.x * invDt * d.x + invDt * d.z * invDt * d.z);
    const f32 dist = len(d);
    Gear::Vec3 dirTo = 0.0001f < dist ? d * (1.0f / dist) : curDir;

    // m_bSteering_UseBezier (off for the player) bends dirTo beyond 0.3 × the maximum speed
    if (m_bSteering_UseBezier && maxSpeed() * 0.3f < dist) bezier(target, pos, dt, dist, dirTo);

    Gear::Vec3 nv;
    if (distBrake <= dist || Gear::dot(dirTo, curDir) < -0.0001f) {
        f32 s;
        if (distAccel < dist) {
            s = target.cruiseSpeed;
            if (!(speedZero_ <= target.speed) && !(s - needSpeed < 0.0f)) s = needSpeed;
        } else {
            s = target.speed;
        }

        const f32 m = maxSpeed();
        if (0.0f <= s - m) s = m;
        const Gear::Vec3 wanted = dirTo * s;
        const Gear::Vec3 change = wanted - v0;
        const Gear::Vec3 need = change * invDt;
        f32 limit = accel;

        if (0.0f < s0 && Gear::dot(need, v0) < 0.0f) limit = decel;
        const f32 needLen = len(need);
        nv = limit <= needLen ? v0 + change * (limit / needLen) : wanted;
        if (Gear::dot(nv, v0) < 0.0f) {  // reversing: stop rather than overshoot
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
    const Gear::Vec3 v = dir_ * s;
    speed_ = len(v);
    if (0.0001f < speed_) dir_ = v * (1.0f / speed_);
}

void Steering::clampToMaxSpeed() {
    // FUN_10280A50: the maximum times m_StrafeSpeedCurve (+0x144; null for the player) of the
    // direction's dot with the body's sight (0x1027E070)
    f32 s = speed_;
    if (0.0001f < std::fabs(s)) {
        f32 m = maxSpeed();
        if (m_StrafeSpeedCurve) {
#pragma clang fp contract(off)
            const Gear::Vec3 f = facing();
            const f32 dot = dir_.y * f.y + f.x * dir_.x + dir_.z * f.z;
            m = g_AIFunctionTable->MTH_FloatCurve(m_StrafeSpeedCurve, dot) * m;
        }

        if (m - s < 0.0f) s = m;
    }

    const Gear::Vec3 v = dir_ * s;
    speed_ = len(v);
    if (0.0001f < speed_) dir_ = v * (1.0f / speed_);
}

void Steering::snapToGroundApply(OBJ* object) {
    // FUN_10282250, the ground snap: a ray 0.5 m down from the feet against the physics world
    // (world 0, default query params with the puppet's own bodies ignored, one hit), and the
    // hit's normal taken off the direction, which isn't normalised again: the wanted velocity gets
    // |v| into the surface below. (The caller checks the grace time: the puppet's +0x234 <= 0.)
    physics::Interface& physics = *g_physics_Interface;
    const Gear::Vec3 origin = object->posGet();  // the object's vt+0x18
    const Gear::Vec3 delta{0, 0, -0.5f};
    physics::QueryParams* params = physics.queryParamsNew();
    physics::Ray* ray = physics.rayNew();

    ray->set(&origin, &delta);
    params->ignoreObject(object);
    physics::World* world = physics.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physics.castRayWorld(0, world, ray, 1, params);
    physics.queriesRun(0);
    if (result && result->countGet() != 0)
        if (const physics::CastHit* hit = result->hitGet(0)) dir_ = dir_ - hit->normal;
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);
}

f32 Steering::sightSpeedMaxGet(const SteeringTarget& target) const {
    // FUN_1027E180 (MTH_FloatCurveMarkerSet first: the curve editor's marker)
    f32 m = sightSpeedMax_;
    if (sightSpeedCurve_) {
        const f32 c = g_AIFunctionTable->MTH_FloatCurve(sightSpeedCurve_, speed_);
        m = (m - c) * target.blend + c;
    }

    return sightScale_ * m;
}

void Steering::sight(Gear::Mat4& m, const SteeringTarget& target, f32 dt, u32 bits, MDF* kit, f32 rates[2]) {
    // FUN_1027E6E0 (its third argument the rates, the steering's +0x204 from 0x1027F1E0)
    const f32* r = m.m;
    const Gear::Vec3 sight0{r[4], r[5], r[6]}, up0{r[8], r[9], r[10]};
    f32 w[2] = {rates[0], rates[1]};
    Gear::Vec3 d = target.dir;

    // +0x14D: category 3 (wall climbing) keeps the sight's own height and rebuilds the body from
    // it; categories 4, 2 and 6 slerp the up toward the ground's (FUN_10272740): not the player's
    bool rebuild = puppet_ && puppet_->category(3);  // FUN_102720B0(3) on +0x1B0
    if (!rebuild) {
        // FUN_103013A0: the sight's part along the body's up taken off; the body's sight when
        // nothing is left
        const Gear::Vec3 u = unit(up0);
        const f32 k = d.y * u.y + d.x * u.x + d.z * u.z;
        d = {d.x - u.x * k, d.y - u.y * k, d.z - u.z * k};
        if (std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z) < 0.0001f) d = sight0;
        const f32 n = 1.0f / std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
        d = {d.x * n, d.y * n, d.z * n};
    }

    // Into the body's frame (FUN_100246B0, its transpose): the yaw and the pitch to turn
    Gear::Vec3 l{r[1] * d.y + r[0] * d.x + r[2] * d.z, r[5] * d.y + r[4] * d.x + r[6] * d.z,
                 r[9] * d.y + r[8] * d.x + r[10] * d.z};
    const f32 front = d.y * sight0.y + d.x * sight0.x + d.z * sight0.z;
    const f32 n = 1.0f / std::sqrt(l.x * l.x + l.y * l.y + l.z * l.z);

    l = {l.x * n, l.y * n, l.z * n};
    const f32 pitch = wrapAngle(std::asin((front <= 0.0f ? -1.0f : 1.0f) * l.z));
    const f32 yaw = wrapAngle(f32(std::atan2(double(-l.x), double(l.y))));
    Gear::Vec3 out;  // the new sight in the body's frame

    if (!m_bSight_ForceImmediate && !target.sightExact) {
        // Each angle at a rate that accelerates (SIGHT_ACCEL_MAX), brakes (SIGHT_DECEL_MAX) to
        // stop on the target, up to the maximum (FUN_1027E180)
        const f32 brakeK = 0.5f / (sightScale_ * sightDecel_);
        const f32 brake[2] = {w[0] * w[0] * brakeK, w[1] * w[1] * brakeK};
        const f32 maxW = sightSpeedMaxGet(target), minW = -maxW;
        const f32 decelStep = sightScale_ * sightDecel_ * dt;
        const f32 invDt = 1.0f / dt;
        const f32 accelStep = sightAccel_ * sightScale_ * dt;
        const f32 angle[2] = {yaw, pitch};
        f32 turned[2] = {0.0f, 0.0f};

        for (int i = 0; i < 2; i++) {
            const f32 wi = w[i];
            const f32 s = ((std::fabs(wi) <= 0.0001f ? angle[i] : wi) < 0.0f) ? -1.0f : 1.0f;
            f32 lo = wi - decelStep * s;
            const f32 hi = accelStep * s + wi;

            if (std::fabs(lo) <= 0.0001f || hi * lo < 0.0f) lo = 0.0f;
            f32 loC = minW;
            if (0.0f <= lo - minW) loC = lo;
            if (maxW - lo < 0.0f) loC = maxW;
            f32 hiC = minW;
            if (0.0f <= hi - minW) hiC = hi;
            if (maxW - hi < 0.0f) hiC = maxW;
            const f32 mn = 0.0f <= hiC - loC ? loC : hiC;
            const f32 mx = 0.0f <= loC - hiC ? loC : hiC;
            const f32 want = angle[i] * invDt;

            if (want < mn || mx < want) {
                w[i] = (std::fabs(angle[i]) < brake[i] || angle[i] * wi < 0.0f) ? loC : hiC;
                turned[i] = dt * w[i] + turned[i];
            } else if (0.0001f < std::fabs(want) || loC != 0.0f) {
                w[i] = want;
                turned[i] = angle[i];
            } else {
                w[i] = 0.0f;
                turned[i] = angle[i];
            }
        }

        rates[0] = w[0];
        rates[1] = w[1];
        const f32 sy = std::sin(turned[0]), cy = std::cos(turned[0]), sp = std::sin(turned[1]);
        const f32 cp = std::sqrt(1.0f - sp * sp);
        out = {cp * -sy, cp * cy, sp};
    } else {
        // At once: the rates the turn takes
        const f32 invDt = 1.0f / dt;
        rates[0] = yaw * invDt;
        rates[1] = invDt * pitch;
        out = l;
    }

    // The magic box's turn (custom flag 0x1000), unless the puppet is fully ragdolled (+0x282)
    if (kit && !(puppet_ && puppet_->ragdollFull()) && (bits & 0x1000u)) {
        Gear::Vec3 rv;
        g_AIFunctionTable->ACT_CurMBRotGet(kit, &rv);
        out = mbTurnBlend_ == 1.0f ? rv : vecSlerp(Gear::Vec3{0, 1, 0}, rv, mbTurnBlend_, false);
        rebuild = ((bits >> 15) & 1u) != 0;
    }

    mbTurnBlend_ = 1.0f;
    const Gear::Vec3 ns{r[0] * out.x + out.y * r[4] + r[8] * out.z, r[5] * out.y + r[1] * out.x + r[9] * out.z,
                        r[6] * out.y + r[2] * out.x + r[10] * out.z};
    Gear::Vec3 rows[3];

    if (rebuild) {
        rowsFromSightUp(ns, up0, rows);
    } else {
        // The up slerped toward the target's at 0.5 rad/s
        const Gear::Vec3 upT = target.up;
        const f32 lengths =
            (upT.y * upT.y + upT.x * upT.x + upT.z * upT.z) * (up0.y * up0.y + up0.x * up0.x + up0.z * up0.z);
        f32 a;

        if (-lengths < 0.0f) {
            const f32 c = (upT.y * up0.y + upT.x * up0.x + upT.z * up0.z) / std::sqrt(lengths);
            a = c < 1.0f ? (-1.0f < c ? std::acos(c) : 3.1415927f) : 0.0f;
        } else {
            a = std::acos(0.0f);
        }

        if (a - 0.0001f < 0.0f) a = 0.0001f;
        f32 f = (dt * 0.5f) / a;
        f = f < 0.0f ? 0.0f : (1.0f - f < 0.0f ? 1.0f : f);
        rowsFromUpSight(vecSlerp(up0, upT, f, true), ns, rows);
    }

    // FUN_10300440: the rotation rows set, the translation kept
    for (int i = 0; i < 3; i++) {
        m.m[i * 4 + 0] = rows[i].x;
        m.m[i * 4 + 1] = rows[i].y;
        m.m[i * 4 + 2] = rows[i].z;
        m.m[i * 4 + 3] = 0.0f;
    }

    m.m[15] = 1.0f;
}

void Steering::rootMotionApply(f32 dt, u32 bits, f32 blend, Gear::Vec3 mb) {
    // FUN_10280320 (after the flags' test; +0x200 keeps the last speed and +0x20D the flags' bit
    // 0x10000, which nothing here reads). FUN_1027E220: the current speed, velocity and direction
    // (z dropped unless on Z; (0,1,0) when too small)
    const f32 speed0 = speed_;
    Gear::Vec3 vel = dir_ * speed0;
    if (!onZ_) vel.z = 0;
    Gear::Vec3 dir = dir_;
    if (!onZ_) dir.z = 0;
    if (std::fabs(dir.x) <= 0.0001f && std::fabs(dir.y) <= 0.0001f && std::fabs(dir.z) <= 0.0001f)
        dir = {0, 1, 0};
    else
        dir = dir * (1.0f / len(dir));

    // The move's scale (+0x220..+0x228, 1 each frame) and the time scale (+0x238): over dt; the
    // time scale back to 1
    const f32 k = mbTimeScale_ / dt;
    const Gear::Vec3 mbv{mb.x * k, mb.y * k, mb.z * mbVerticalScale_ * k};
    mbTimeScale_ = 1.0f;

    // Plus the soft collision's push (+0x1EC / +0x1F0) the steering's own share keeps
    const f32 hx = push_.x * (1.0f - blend) + mbv.x, hy = push_.y * (1.0f - blend) + mbv.y;
    if ((bits & 0x2000u) && (std::fabs(hx) > 0.0001f || std::fabs(hy) > 0.0001f)) {
        const f32 l = std::sqrt(hx * hx + hy * hy);
        dir = vecSlerp(Gear::Vec3{hx / l, hy / l, 0.0f}, dir, blend, true);  // 0x103006B0
    }

    f32 speed = speed0;
    const f32 h = std::sqrt(hx * hx + hy * hy);
    if (bits & 0x4000u) speed = (speed - h) * blend + h;
    Gear::Vec3 out{dir.x * speed, dir.y * speed, vel.z};
    if (bits & 0x8000u) out.z = mbv.z;
    speed_ = len(out);
    if (0.0001f < speed_) dir_ = out * (1.0f / speed_);
}

void Steering::applyToDyn(MDF* dyn, f32 dt, OBJ* object, f32 groundTimer, u32 bits) {
    // FUN_1027FB50. Two "special" states: the first (category 3, wall climbing; custom flag
    // 0x8000; the puppet's +0x282; +0x23D) drops the ground snap, the vertical speed kept and the
    // gravity; the second (+0x282; flag 0x800 or category 3, unless the puppet's signal list 1008
    // is live, +0x145: a zombie's fall landing; +0x1B4) turns gravity and the feet sphere off. The
    // puppet's +0x282: fully ragdolled (0x10275F30, every body of its ragdoll in mode 0 or 2)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool climbing = puppet_ && puppet_->category(3);  // FUN_102720B0(3) on +0x1B0
    const bool ragdolled = puppet_ && puppet_->ragdollFull();  // +0x1B0's +0x282
    const bool special1 = climbing || (bits & 0x8000u) != 0 || ragdolled || noGravityFrame;
    const bool signal1008 = puppet_ && puppet_->signal1008();
    const bool special2 = ragdolled || (((bits & 0x800u) != 0 || climbing) && !signal1008) || noGravityHold_;

    // The ground snap, once the puppet has been off the ground for its grace time
    if (snapToGround && !onZ_ && !special1 && groundTimer <= 0.0f) snapToGroundApply(object);
    Gear::Vec3 wanted = dir_ * speed_;

    // When the puppet's actor (+0xBC, vt+0xAC) may not think (vt+0x130: a zombie's 0x10095790 is the
    // game-active bit and the cinematics' NPC lock, the player's 0x10254310 the bit alone), the
    // wanted speed is 0 and the DYN's apply is switched off: a zombie stays where it stands, without
    // gravity or collision, while a cinematic locks the NPCs (M01's wake-up keeps John Doe wedged
    // under the travel agency's iron curtain, docs/gameplay/zombie_types.md 10)
    bool think = true;
    if (puppet_ && puppet_->entity())
        if (const Entity* actor = puppet_->entity()->actorGet()) think = actor->mayThink();
    if (!think) wanted = {};

    // The DYN applies unless m_bSteering_ForceNoDYN or a control bit (+0x1AC) or the actor may not
    // think: then the object moves by the velocity over TIME's dt itself (its vt+0x1C), without
    // collision or gravity
    const bool dynOn = !m_bSteering_ForceNoDYN && controlBits == 0 && think;
    ai.MDF_ControlApplySet(dyn, dynOn ? 1 : 0);
    if (!dynOn) {
        const f32 t = ai.TIME_GetDT();
        const Gear::Vec3 p = object->posGet();
        const Gear::Vec3 to{p.x + wanted.x * t, p.y + wanted.y * t, p.z + wanted.z * t};

        object->posSet(&to);
        return;
    }

    ai.DYN_FrictionSet(dyn, &frictionGround_);
    ai.DYN_FrictionModel_MinSpeedSet(dyn, minSpeed_);
    ai.DYN_FrictionModel_MinTractionSet(dyn, minTraction_);
    ai.DYN_FrictionModel_TimeToStopSet(dyn, 1.0f);
    ai.DYN_FlagsSet(dyn, 0x40, 0);  // always collide
    ai.DYN_MaxStepSet(dyn, maxStep_);
    ai.DYN_WallCosAngleSet(dyn, std::cos(maxFloorAngleDeg_ * 0.017453292f));
    Gear::Vec3 k;
    ai.DYN_FrictionGet(dyn, &k);
    const Gear::Vec3 traction{k.x * wanted.x, k.y * wanted.y, k.z * wanted.z};
    ai.DYN_TractionSet(dyn, &traction);
    if (!onZ_ && !special1) {
        Gear::Vec3 v;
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
    if (!special1) {
        factor = 1.0f;
        if (slopeGravity_ && ai.DYN_HasGroundReport(dyn) != 0) {
            // The ground's slope as a fraction of the steepest floor: ground report 0's triangle
            // normal (field 1; up, DAT_1035C0E8, if there's none). On a slope (the normal's z past 1e-4
            // and 1e-4 short of 1) FUN_100110E0, a maximum, takes the larger of the curve's value and
            // how much the steering's direction goes along the slope's horizontal normal
            // (MTH_FloatCurveMarkerSet, the curve editor's marker, is not mirrored)
            Gear::Vec3 n{0, 0, 1};
            ai.DYN_ReportGetV(dyn, 0, 2, 1, &n);
            const f32 slope = std::acos(std::fmin(1.0f, std::fmax(-1.0f, n.z)));
            factor = ai.MTH_FloatCurve(slopeGravity_, slope / (maxFloorAngleDeg_ * 0.017453292f));
            if (1e-4f < n.z && 1e-4f < 1.0f - n.z) {
#pragma clang fp contract(off)
                const f32 inverse = 1.0f / std::sqrt(n.x * n.x + n.y * n.y);
                const f32 along = inverse * n.x * dir_.x + dir_.y * inverse * n.y + dir_.z * inverse * 0.0f;
                if (!(0.0f <= factor - along)) factor = along;
            }
        }
    }

    const Gear::Vec3 gravity = gravity_ * (special2 ? 0.0f : factor);
    ai.DYN_GravitySet(dyn, &gravity);

    // ZDM 0 (the feet) is off in the second special state
    ai.DYN_ZDMFlagsSet(dyn, 0, special2 ? 2 : 0, special2 ? 0 : 2);

    // A rabbids::BunnyPuppet's (+0x23E) ZDM 1 (the head, walls only) too, and in its categories 7
    // (crouched) and 4 (crawling: under a crawl zone's ceiling, or a leg lost) (0x102720B0)
    if (bunny_) {
        const bool off = special2 || (puppet_ && (puppet_->category(7) || puppet_->category(4)));
        ai.DYN_ZDMFlagsSet(dyn, 1, off ? 2 : 0, off ? 0 : 2);
    }
}

void Steering::reset(const SteeringTarget& target, MDF* dyn, f32 dt, OBJ* object, f32 groundTimer, u32 bits) {
    // FUN_10282410
    speed_ = target.speed;          // +0x1F8
    measuredSpeed_ = target.speed;  // +0x1FC (+0x200 too)
    dir_ = target.dir;              // +0x1C8
    measuredDir_ = target.dir;      // +0x1D4

    // (+0x1E0..+0x1E8, the correction, zero: not kept here)
    const bool hold = noGravityHold_, frame = noGravityFrame;
    noGravityHold_ = true;
    noGravityFrame = true;
    applyToDyn(dyn, dt, object, groundTimer, bits);
    noGravityFrame = frame;
    noGravityHold_ = hold;
}

}  // namespace Rabbids
