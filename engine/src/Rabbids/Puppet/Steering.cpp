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
// The DLL's single-precision constants
constexpr f32 kPiRadians = 3.1415927f;
constexpr f32 kTwoPi = 6.2831855f;
constexpr f32 kInverseTwoPi = 0.15915494f;      // 1 / 2π: wrapAngle counts the whole turns with it
constexpr f32 kDegreesToRadians = 0.017453292f;
constexpr f32 kNearZero = 0.0001f;  // the DLL's "is zero" tolerance for lengths, speeds and vector components

// measure (0x10280C60): the DYN's speed may differ from the commanded one by this much (+0x1F8)
constexpr f32 kDisturbanceTolerance = 0.05f;

// goTo (0x10280FE0): the Bezier bends the way beyond this share of the maximum speed
constexpr f32 kBezierDistanceShare = 0.3f;

// The puppet's categories the steering tests (Puppet::category, FUN_102720B0)
constexpr i32 kSteeringCategoryClimbing = 3;  // wall climbing
constexpr i32 kSteeringCategoryCrawling = 4;
constexpr i32 kSteeringCategoryAiming = 5;
constexpr i32 kSteeringCategoryCrouched = 7;  // crouched, for the bunny's head sphere (0x1027FB50)

// OBJ_MDFGet's class of the MOTION modifier (whose index 1 is the ragdoll's, FUN_102806F0)
constexpr i64 kSteeringMotionModifier = 0x44;

// FUN_102806F0's ragdoll follow
constexpr u32 kRagdollSightBody = 5;  // the body whose lying direction gives the sight (0x10276160)
constexpr u32 kRagdollQueryMask = 2;  // the ray's query mask (+0x10)

// FUN_1027FB50's calls into the DYN
constexpr i64 kDynFlagAlwaysCollide = 0x40;
constexpr i64 kDynFlagStopOnReverse = 0x200;
constexpr i64 kDynGroundReport = 2;          // DYN_ReportGetV's report type: the ground's
constexpr i64 kDynReportTriangleNormal = 1;  // DYN_ReportGetV's field: the triangle's normal
constexpr i64 kZdmFeet = 0;                  // the shapes whose flags DYN_ZDMFlagsSet sets: the feet sphere
constexpr i64 kZdmHead = 1;                  // the head sphere (a bunny's)
constexpr i64 kZdmFlagOff = 2;               // the flag that switches a shape off

f32 lengthOf(Gear::Vec3 vector) { return std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z); }

Gear::Vec3 unit(Gear::Vec3 vector) {
    const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
    if (length == 0.0f) return {};
    const f32 inverseLength = 1.0f / length;
    return {vector.x * inverseLength, vector.y * inverseLength, vector.z * inverseLength};
}

// An angle brought into −π..π the DLL's way
f32 wrapAngle(f32 angle) {
    angle = angle - f32(int(angle * kInverseTwoPi)) * kTwoPi;
    if (kPiRadians < std::fabs(angle)) angle = angle - (angle < 0.0f ? -1.0f : 1.0f) * kTwoPi;
    return angle;
}

// The rotation rows (X, Y, Z) of FUN_102FF9F0(up, sight): Y the sight, Z the up, X = Y × Z
// (with Y.x + 1 when they're parallel), then Y = Z × X
void rowsFromUpSight(Gear::Vec3 upDirection, Gear::Vec3 sightDirection, Gear::Vec3 rows[3]) {
    Gear::Vec3 front = unit(sightDirection);
    Gear::Vec3 top = unit(upDirection);
    Gear::Vec3 side;

    side = {front.y * top.z - top.y * front.z, top.x * front.z - front.x * top.z, top.y * front.x - front.y * top.x};
    if (std::fabs(side.x) <= 1e-07f && std::fabs(side.y) <= 1e-07f && std::fabs(side.z) <= 1e-07f) {
        front.x = front.x + 1.0f;
        side = {front.y * top.z - top.y * front.z, top.x * front.z - top.z * front.x,
                top.y * front.x - front.y * top.x};
    }

    side = unit(side);
    front = {top.y * side.z - top.z * side.y, top.z * side.x - top.x * side.z, top.x * side.y - top.y * side.x};
    rows[0] = side;
    rows[1] = front;
    rows[2] = top;
}

// FUN_102FF6F0(sight, up): Y the sight, Z the up, X = Y × Z (with Z.y + 1 when they're parallel),
// then Z = X × Y
void rowsFromSightUp(Gear::Vec3 sightDirection, Gear::Vec3 upDirection, Gear::Vec3 rows[3]) {
    Gear::Vec3 front = unit(sightDirection);
    Gear::Vec3 top = unit(upDirection);
    Gear::Vec3 side;

    side = {front.y * top.z - top.y * front.z, top.x * front.z - front.x * top.z, top.y * front.x - front.y * top.x};
    if (std::fabs(side.x) <= 1e-07f && std::fabs(side.y) <= 1e-07f && std::fabs(side.z) <= 1e-07f) {
        top.y = top.y + 1.0f;
        side = {front.y * top.z - top.y * front.z, top.x * front.z - front.x * top.z,
                top.y * front.x - front.y * top.x};
    }

    side = unit(side);
    top = {front.z * side.y - front.y * side.z, front.x * side.z - front.z * side.x,
           front.y * side.x - front.x * side.y};
    rows[0] = side;
    rows[1] = front;
    rows[2] = top;
}
}  // namespace

void Steering::load(const reflx::View& steering) {
    Tuning tuning(steering, "m_Steering");
    auto readBlock = [&](const char* maxField, const char* variationField) {
        SpeedBlock speedBlock;
        speedBlock.max = tuning.readFloat(maxField);

        // CruisingSpeedVariation (0x34 bytes, registration near 0x10282D02): the coefficient is
        // re-rolled between CoeffMin and CoeffMax every TimerMin..TimerMax s (FUN_102824B0), 1 from
        // the constructor (0x10282C30). Every player block has 1 and 1. RotationAngleMaxCurve (+0x10)
        // drives the target's wobble with a command (0x10282610, the zombies' blocks only)
        Tuning variationTuning(steering.structField(variationField), variationField);
        speedBlock.timerMin = variationTuning.readFloat("TimerMin");
        speedBlock.timerMax = variationTuning.readFloat("TimerMax");
        speedBlock.coeffMin = variationTuning.readFloat("CoeffMin");
        speedBlock.coeffMax = variationTuning.readFloat("CoeffMax");
        speedBlock.periodMin = variationTuning.readFloat("RotationPeriodMin");
        speedBlock.periodMax = variationTuning.readFloat("RotationPeriodMax");
        speedBlock.angleCurve =
            curveGet(steering.structField(variationField).keyField("RotationAngleMaxCurve").value_or(0));

        return speedBlock;
    };

    normal_ = readBlock("STEERING_SPEED_MAX_NORMAL", "SpeedVariation_Normal");
    run_ = readBlock("STEERING_SPEED_MAX_RUN", "SpeedVariation_Run");
    climbing_ = readBlock("STEERING_SPEED_MAX_WALL_CLIMBING", "SpeedVariation_Climbing");
    crawling_ = readBlock("STEERING_SPEED_MAX_CRAWLING", "SpeedVariation_Crawling");
    aiming_ = readBlock("STEERING_SPEED_MAX_AIMING", "SpeedVariation_Aiming");

    // STEERING_SPEED_MAX_RUN_CURVE (+0x40) isn't implemented: STEERING_SPEED_MAX_RUN is used (OT-0355)
    accel_ = tuning.readFloat("STEERING_ACCEL_MAX");
    decel_ = tuning.readFloat("STEERING_DECEL_MAX");
    onZ_ = tuning.readBool("STEERING_ON_Z");
    speedZero_ = tuning.readFloat("STEERING_SPEED_ZERO");
    sightSpeedCurve_ = curveGet(steering.keyField("SightSpeedMaxCurve").value_or(0));
    sightAccel_ = tuning.readFloat("SIGHT_ACCEL_MAX");
    sightDecel_ = tuning.readFloat("SIGHT_DECEL_MAX");
    sightSpeedMax_ = tuning.readFloat("SIGHT_SPEED_MAX");
    m_bSight_ForceImmediate = tuning.readBool("m_bSight_ForceImmediate");
    frictionGround_ = tuning.readVec3("Cv_DYNAMIC_FrictionGround");

    minSpeed_ = tuning.readFloat("Cf_DYNAMIC_MinSpeed");
    minTraction_ = tuning.readFloat("Cf_DYNAMIC_MinTraction");
    maxStep_ = tuning.readFloat("Cf_DYNAMIC_MaxStep");
    maxFloorAngleDeg_ = tuning.readFloat("Cf_DYNAMIC_MaxFloorAngleDegree");
    slopeGravity_ = curveGet(steering.keyField("SlopeGravityCurve").value_or(0));
    gravity_ = tuning.readVec3("DYN_GRAVITY");
    m_bSteering_ForceNoDYN = tuning.readBool("m_bSteering_ForceNoDYN");
    m_bSteering_UseBezier = tuning.readBool("m_bSteering_UseBezier");
    m_BezierTangentCurrentPointCurve = curveGet(steering.keyField("m_BezierTangentCurrentPointCurve").value_or(0));
    m_BezierTangentDestinationPointCurve =
        curveGet(steering.keyField("m_BezierTangentDestinationPointCurve").value_or(0));
    m_ForwardSpeedCurve = curveGet(steering.keyField("m_ForwardSpeedCurve").value_or(0));
    m_StrafeSpeedCurve = curveGet(steering.keyField("m_StrafeSpeedCurve").value_or(0));
    successDistance_ = tuning.readFloat("STEERING_SUCCESS_DISTANCE");
    correctionCoeff_ = tuning.readFloat("ERROR_CORRECTION_COEFF");
    correctionSpeedMin_ = tuning.readFloat("ERROR_CORRECTION_SPEED_MIN");
}

const Steering::SpeedBlock& Steering::block() const {
    // FUN_1027E010
    if (puppet_ && puppet_->category(kSteeringCategoryClimbing)) return climbing_;
    if (puppet_ && puppet_->category(kSteeringCategoryCrawling)) return crawling_;
    if (puppet_ && puppet_->category(kSteeringCategoryAiming)) return aiming_;

    return running ? run_ : normal_;
}

Gear::Vec3 Steering::facing() const {
    // FUN_1027E070: the object's sight (vt+0x2C)
#pragma clang fp contract(off)
    Gear::Vec3 bodySight = puppet_->object->sightGet();
    if (puppet_->category(kSteeringCategoryClimbing)) return bodySight;
    if (!onZ_) bodySight.z = 0.0f;
    if (std::fabs(bodySight.x) <= kNearZero && std::fabs(bodySight.y) <= kNearZero &&
        std::fabs(bodySight.z) <= kNearZero)
        return {0, 1, 0};

    const f32 inverseLength =
        1.0f / std::sqrt(bodySight.y * bodySight.y + bodySight.x * bodySight.x + bodySight.z * bodySight.z);

    return {inverseLength * bodySight.x, inverseLength * bodySight.y, inverseLength * bodySight.z};
}

void Steering::maxSpeedSet(f32 maximum) {
    // FUN_1027E570
    if (puppet_ && puppet_->category(kSteeringCategoryClimbing)) {
        climbing_.max = maximum;
    } else if (puppet_ && puppet_->category(kSteeringCategoryCrawling)) {
        crawling_.max = maximum;
    } else if (puppet_ && puppet_->category(kSteeringCategoryAiming)) {
        aiming_.max = maximum;
    } else if (running) {
        run_.max = maximum;
    } else {
        normal_.max = maximum;
    }
}

void Steering::update(f32 dt, Gear::Vec3 push, f32 avoid) {
    // FUN_1027F580
    tickVariations(dt);
    measure(dt);
    if (puppet_->hasCommand()) {
        wobble(avoid);
        if (puppet_->category(kSteeringCategoryClimbing))
            climbingGoTo(puppet_->targetMutable(), puppet_->position(), dt);
        else
            goTo(puppet_->targetMutable(), puppet_->position(), dt);
    } else {
        noCommand(dt);
    }

    pushAdd(push);
    if (!puppet_->category(kSteeringCategoryClimbing)) clampToMaxSpeed();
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
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(puppet_->object, kSteeringMotionModifier, 1);
    if (!motion) return;
    physics::Interface& phys = *g_physics_Interface;
    Gear::Vec3 point;
    phys.entityGet(motion)->bodyGet(0)->positionGet(&point);  // vt+0x2C, vt+0x28(0), vt+0x84
    physics::QueryParams* params = phys.queryParamsNew();     // vt+0xF4
    physics::Ray* ray = phys.rayNew();                        // vt+0xBC
    const Gear::Vec3 down{0.0f, 0.0f, -1.0f};

    ray->set(&point, &down);                       // vt+8
    params->queryMaskSet(kRagdollQueryMask, 0);    // +0x10 / +0x14
    physics::World* world = phys.worldGet(0);
    ray->commit();     // vt+0x10
    params->commit();  // vt+8
    physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    phys.queriesRun(0);                                                     // vt+0xFC
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->countGet() != 0 ? result->hitGet(0) : nullptr;
        point = hit->position;  // +0x1C
    }

    const Gear::Vec3 objectPosition = puppet_->object->posGet();  // vt+0x18
    const f32 inverseDt = 1.0f / dt;
    velocitySet({(point.x - objectPosition.x) * inverseDt, (point.y - objectPosition.y) * inverseDt,
                 (point.z - objectPosition.z) * inverseDt});  // 0x10282190
    SteeringTarget& target = puppet_->targetMutable();      // +0x1C4
    target.dir = puppet_->ragdollSight(kRagdollSightBody, 0.707f, -0.707f, 0.707f);  // 0x10276160 (0x3F34FDF4)
    target.sightExact = true;  // +0x50

    // 0x1003C1F0: the result (vt+0xB8), the params (vt+0xF8), the ray (vt+0xC0) released
    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}

void Steering::velocitySet(Gear::Vec3 newVelocity) {
    // FUN_10282190
#pragma clang fp contract(off)
    // +0x1F8
    speed_ = std::sqrt((newVelocity.x * newVelocity.x + newVelocity.y * newVelocity.y) + newVelocity.z * newVelocity.z);
    if (!(kNearZero < speed_)) return;
    dir_ = newVelocity;  // +0x1C8
    const f32 inverseLength = 1.0f / std::sqrt((dir_.x * dir_.x + dir_.y * dir_.y) + dir_.z * dir_.z);
    dir_ = {dir_.x * inverseLength, dir_.y * inverseLength, dir_.z * inverseLength};
}

void Steering::wobble(f32 avoid) {
    // FUN_10282610: only with the block's RotationAngleMaxCurve (the zombies' normal and run blocks)
#pragma clang fp contract(off)
    const SpeedBlock& speedBlock = block();
    if (!speedBlock.angleCurve) return;
    SteeringTarget& target = puppet_->targetMutable();
    const Gear::Vec3 puppetPosition = puppet_->position();
    Gear::Vec3 toTarget{target.pos.x - puppetPosition.x, target.pos.y - puppetPosition.y,
                        target.pos.z - puppetPosition.z};
    const f32 maximum = maxSpeed();
    const f32 distance = std::sqrt(toTarget.y * toTarget.y + toTarget.x * toTarget.x + toTarget.z * toTarget.z);

    // (MTH_FloatCurveMarkerSet with the debug display, +0x1A4 == 1: the curve editor's marker only)
    const f32 curveValue = g_AIFunctionTable->MTH_FloatCurve(speedBlock.angleCurve, distance / maximum);
    const f32 angle = curveValue * speedBlock.sine * (1.0f / std::sqrt(maximum)) + avoid;
    toTarget = rotateCW(toTarget, angle, {0, 0, 1});  // 0x10301500 (DAT_1035C0E8)
    const Gear::Vec3 newPosition = puppet_->position();
    target.pos = {newPosition.x + toTarget.x, newPosition.y + toTarget.y, newPosition.z + toTarget.z};
    target.dir = rotateCW(target.dir, angle, {0, 0, 1});
}

void Steering::bezier(SteeringTarget& target, Gear::Vec3 pos, f32 dt, f32 dist, Gear::Vec3& dirTo) {
    // FUN_10280FE0's branch (0x1028131D..0x10281826), when dist > 0.3 × the maximum speed
#pragma clang fp contract(off)
    // The start tangent: the body's sight (0x1027E070), or the move's direction while disturbed
    Gear::Vec3 face = facing();
    Gear::Vec3 start = face;
    if (0.0f < disturbance_) {
        start = dir_;
        if (!onZ_) start.z = 0.0f;
        if (std::fabs(start.x) <= kNearZero && std::fabs(start.y) <= kNearZero && std::fabs(start.z) <= kNearZero) {
            start = {0, 1, 0};
        } else {
            const f32 inverseLength = 1.0f / std::sqrt(start.y * start.y + start.x * start.x + start.z * start.z);
            start = {inverseLength * start.x, inverseLength * start.y, inverseLength * start.z};
        }
    }

    Gear::Vec3 point0 = pos;
    Gear::Vec3 destinationSight = target.dir;
    Gear::Vec3 point3 = target.pos;

    if (!onZ_) {
        point0.z = 0.0f;
        start.z = 0.0f;
        destinationSight.z = 0.0f;
        point3.z = 0.0f;
    }

    // The tangents' lengths: min(dist / 2, 2) unless their curves (of the distance) say; the start's
    // times m_ForwardSpeedCurve(dot(the way to the target, the body's sight)), 0 while disturbed
    f32 startTangentLength = dist * 0.5f;
    if (2.0f - startTangentLength < 0.0f) startTangentLength = 2.0f;
    f32 destinationTangentLength = startTangentLength;
    if (m_BezierTangentCurrentPointCurve)
        startTangentLength = g_AIFunctionTable->MTH_FloatCurve(m_BezierTangentCurrentPointCurve, dist);
    if (m_ForwardSpeedCurve) {
        const f32 facingDot = dirTo.y * face.y + dirTo.x * face.x + face.z * dirTo.z;
        startTangentLength = g_AIFunctionTable->MTH_FloatCurve(m_ForwardSpeedCurve, facingDot) * startTangentLength;
    }

    if (0.0f < disturbance_) startTangentLength = 0.0f;
    if (m_BezierTangentDestinationPointCurve)
        destinationTangentLength = g_AIFunctionTable->MTH_FloatCurve(m_BezierTangentDestinationPointCurve, dist);
    const Gear::Vec3 point1{point0.x + start.x * startTangentLength, point0.y + start.y * startTangentLength,
                            start.z * startTangentLength + point0.z};
    const Gear::Vec3 point2{point3.x - destinationSight.x * destinationTangentLength,
                            point3.y - destinationSight.y * destinationTangentLength,
                            point3.z - destinationTangentLength * destinationSight.z};

    // 0x10011120 (de Casteljau) at t = the maximum speed × dt / dist: the point and the tangent
    const f32 curveParameter = maxSpeed() * dt / dist;
    Gear::Vec3 tangent;
    if (curveParameter <= 0.0f) {
        tangent = {point1.x - point0.x, point1.y - point0.y, point1.z - point0.z};
    } else if (1.0f <= curveParameter) {
        tangent = {point3.x - point2.x, point3.y - point2.y, point3.z - point2.z};
    } else {
        auto lerp = [curveParameter](f32 from, f32 to) { return (to - from) * curveParameter + from; };
        const Gear::Vec3 edge01{lerp(point0.x, point1.x), lerp(point0.y, point1.y), lerp(point0.z, point1.z)};
        const Gear::Vec3 edge12{lerp(point1.x, point2.x), lerp(point1.y, point2.y), lerp(point1.z, point2.z)};
        const Gear::Vec3 blend012{lerp(edge01.x, edge12.x), lerp(edge01.y, edge12.y), lerp(edge01.z, edge12.z)};
        const Gear::Vec3 edge23{lerp(point2.x, point3.x), lerp(point2.y, point3.y), lerp(point2.z, point3.z)};
        const Gear::Vec3 blend123{lerp(edge12.x, edge23.x), lerp(edge12.y, edge23.y), lerp(edge12.z, edge23.z)};

        tangent = {blend123.x - blend012.x, blend123.y - blend012.y, blend123.z - blend012.z};
    }

    if (kNearZero < std::fabs(tangent.x) || kNearZero < std::fabs(tangent.y) || kNearZero < std::fabs(tangent.z)) {
        const f32 inverseLength =
            1.0f / std::sqrt(tangent.y * tangent.y + tangent.x * tangent.x + tangent.z * tangent.z);
        dirTo = {tangent.x * inverseLength, tangent.y * inverseLength, tangent.z * inverseLength};
        target.dir = dirTo;  // the target's sight (+0xC): the body turns along the curve
    }
    // (the debug display, +0x1A4 == 1, draws the curve)
}

void Steering::pushAdd(Gear::Vec3 push) {
    // FUN_1027F950: +0x22D = not climbing and no custom flag 0x800; then the push kept (+0x1EC) and
    // added to the velocity, or zeroed
#pragma clang fp contract(off)
    const u32 bits = puppet_->customFlags();  // vt+0x118
    if (puppet_->category(kSteeringCategoryClimbing) || (bits & kCustomFlagNoPushNoGravity)) {
        push_ = {};
        return;
    }

    push_ = push;
    const f32 currentSpeed = speed_;
    const f32 x = push_.x + dir_.x * currentSpeed;
    const f32 y = push_.y + dir_.y * currentSpeed;
    const f32 z = push_.z + dir_.z * currentSpeed;

    speed_ = std::sqrt(y * y + x * x + z * z);
    if (kNearZero < speed_) {
        const f32 inverseLength = 1.0f / std::sqrt(x * x + y * y + z * z);
        dir_ = {x * inverseLength, y * inverseLength, z * inverseLength};
    }
}

void Steering::errorCorrection(f32 dt) {
    // FUN_1027F6C0: toward the target's error (+0x30, the actor's offset from where the puppet was;
    // its z dropped unless STEERING_ON_Z) at max(ERROR_CORRECTION_COEFF × the speed,
    // ERROR_CORRECTION_SPEED_MIN), at most the error over dt; the puppet's +0xC0 the move it makes
    // this frame, which the actor's follow takes off (0x1025B140)
#pragma clang fp contract(off)
    const SteeringTarget& target = puppet_->target();
    const f32 ex = target.delta.x;
    const f32 ey = target.delta.y;
    const f32 ez = onZ_ ? target.delta.z : 0.0f;
    const f32 errorLength = std::sqrt(ex * ex + ey * ey + ez * ez);

    correction_ = {};
    Gear::Vec3 move{};
    if (kNearZero < std::fabs(errorLength)) {
        f32 correctionSpeed = correctionCoeff_ * speed_;
        if (correctionSpeed - correctionSpeedMin_ < 0.0f) correctionSpeed = correctionSpeedMin_;
        f32 correctionScale = errorLength / dt;
        if (correctionSpeed - errorLength / dt < 0.0f) correctionScale = correctionSpeed;
        correctionScale = correctionScale / errorLength;
        correction_ = {correctionScale * ex, correctionScale * ey, correctionScale * ez};
        const f32 currentSpeed = speed_;
        const f32 y = dir_.y * currentSpeed + correction_.y;
        const f32 x = correction_.x + currentSpeed * dir_.x;
        const f32 z = correction_.z + dir_.z * currentSpeed;

        speed_ = std::sqrt(y * y + x * x + z * z);
        if (kNearZero < speed_) {
            const f32 inverseLength = 1.0f / std::sqrt(x * x + y * y + z * z);
            dir_ = {x * inverseLength, y * inverseLength, z * inverseLength};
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
    const f32 randomScale = 7.62945273891e-06f;  // (the DLL's single-precision operations, no fused multiply-adds)
    for (SpeedBlock* speedBlock : blocks) {
        const f32 timer = speedBlock->timer - dt;
        speedBlock->timer = timer;
        const f32 sinePhase = (timer * kTwoPi) / speedBlock->period + speedBlock->phase;
        speedBlock->sine = std::sin(sinePhase);
        if (timer <= 0.0f) {
            speedBlock->timer =
                f32(i32(g_zd_Random.step())) * (speedBlock->timerMax - speedBlock->timerMin) * randomScale +
                speedBlock->timerMin;
            speedBlock->coeff =
                f32(i32(g_zd_Random.step())) * (speedBlock->coeffMax - speedBlock->coeffMin) * randomScale +
                speedBlock->coeffMin;
            const f32 period =
                f32(i32(g_zd_Random.step())) * (speedBlock->periodMax - speedBlock->periodMin) * randomScale +
                speedBlock->periodMin;

            speedBlock->period = period;
            speedBlock->phase = sinePhase - (speedBlock->timer * kTwoPi) / period;
        }
    }
}

void Steering::initVariations() {
    // 0x102827D0's table draws
    SpeedBlock* blocks[5] = {&normal_, &run_, &climbing_, &crawling_, &aiming_};
    for (SpeedBlock* speedBlock : blocks) {
        speedBlock->phase = g_zd_RandomTable.next() * kTwoPi;
        speedBlock->timer = g_zd_RandomTable.next() * speedBlock->period;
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
    const SpeedBlock& modeBlock = block();
    f32 maximum;

    if (0.0f <= maxOverride_) {
        maximum = maxOverride_;
    } else if (puppet_ && puppet_->category(kSteeringCategoryClimbing)) {
        maximum = climbing_.max;
    } else if (puppet_ && puppet_->category(kSteeringCategoryCrawling)) {
        maximum = crawling_.max;
    } else if (puppet_ && puppet_->category(kSteeringCategoryAiming)) {
        maximum = aiming_.max;
        Entity* actor = puppet_->entity() ? puppet_->entity()->actorGet() : nullptr;
        if (Entity* playable = actor ? actor->playableGet() : nullptr) {
            if (const Weapon_Entity* weapon = static_cast<PlayableActor*>(playable)->weaponInUse())
                maximum = weapon->aimMoveCoef() * maximum;
        }
    } else {
        maximum = running ? run_.max : normal_.max;
    }

    return modeBlock.coeff * maximum * scale;
}

void Steering::measure(f32 dt) {
    // FUN_10280C60. The velocity is the DYN's, unless the steering runs without one (+0x1A9) or a
    // control bit moves the object itself (+0x1AC).
    Gear::Vec3 currentVelocity;
    const bool dynOn = !m_bSteering_ForceNoDYN && controlBits == 0;
    if (!dynOn) {
        currentVelocity = dir_ * speed_;
    } else {
        g_AIFunctionTable->DYN_SpeedGet(dyn_, &currentVelocity);
    }

    const f32 measuredLength = lengthOf(currentVelocity);
    measuredSpeed_ = measuredLength;  // +0x1FC / +0x1D4: what the puppet reports as its velocity (vt+0xB0)
    if (kNearZero < measuredLength) measuredDir_ = currentVelocity * (1.0f / measuredLength);
    if (!onZ_) currentVelocity.z = 0;
    {
        // The disturbance timer (+0x230): 0.5 s while pushed, off the commanded speed (+0x1F8) by
        // more than 0.05, or against a wall; else it counts down, and after a root motion with the
        // custom flag 0x10000 (+0x20D) the velocity is the steering's direction at the speed it had
        // before (+0x200), not the DYN's
#pragma clang fp contract(off)
        const f32 horizontal =
            std::sqrt(currentVelocity.z * currentVelocity.z +
                      (currentVelocity.x * currentVelocity.x + currentVelocity.y * currentVelocity.y));
        const bool calm =
            !(kNearZero < std::fabs(push_.x) || kNearZero < std::fabs(push_.y) || kNearZero < std::fabs(push_.z)) &&
            std::fabs(horizontal - speed_) <= kDisturbanceTolerance;
        const bool wall = dynOn && g_AIFunctionTable->DYN_HasWallReport(dyn_) != 0;

        if (!calm || wall) {
            disturbance_ = 0.5f;
        } else {
            if (rootMotionBit16_) {
                currentVelocity = {dir_.x * speedBeforeRootMotion_, dir_.y * speedBeforeRootMotion_,
                                   dir_.z * speedBeforeRootMotion_};
            }

            const f32 remaining = disturbance_ - dt;
            disturbance_ = -remaining < 0.0f ? remaining : 0.0f;
        }

        // The last error correction (+0x1E0) taken off
        currentVelocity = {currentVelocity.x - correction_.x, currentVelocity.y - correction_.y,
                           currentVelocity.z - correction_.z};
    }

    speed_ = lengthOf(currentVelocity);
    if (kNearZero < speed_) dir_ = currentVelocity * (1.0f / speed_);
}

void Steering::climbingGoTo(SteeringTarget& target, Gear::Vec3 pos, f32 dt) {
    // 0x10281FF0: the displacement over one frame becomes the wanted 3D velocity, capped at
    // 0x1027E370's current maximum. It has no acceleration, ground projection or braking branch.
    if (dt <= 0.0f) return;
    const f32 inverseDt = 1.0f / dt;
    Gear::Vec3 wantedVelocity{(target.pos.x - pos.x) * inverseDt, (target.pos.y - pos.y) * inverseDt,
                              (target.pos.z - pos.z) * inverseDt};
    f32 wantedSpeed = lengthOf(wantedVelocity);
    const f32 maximum = maxSpeed();

    if (maximum < wantedSpeed) {
        const f32 cap = maximum / wantedSpeed;
        wantedVelocity = wantedVelocity * cap;
        wantedSpeed = lengthOf(wantedVelocity);
    }

    speed_ = wantedSpeed;
    if (kNearZero < wantedSpeed) dir_ = wantedVelocity * (1.0f / wantedSpeed);
}

void Steering::goTo(SteeringTarget& target, Gear::Vec3 pos, f32 dt) {
    // FUN_1027E220: the current velocity, speed and direction
    const f32 currentSpeed = speed_;
    Gear::Vec3 currentVelocity = dir_ * currentSpeed;
    if (!onZ_) currentVelocity.z = 0;
    Gear::Vec3 currentDirection = dir_;
    if (!onZ_) currentDirection.z = 0;
    if (std::fabs(currentDirection.x) <= kNearZero && std::fabs(currentDirection.y) <= kNearZero &&
        std::fabs(currentDirection.z) <= kNearZero) {
        currentDirection = {0, 1, 0};
    } else {
        currentDirection = currentDirection * (1.0f / lengthOf(currentDirection));
    }

    // The distances needed to reach the target's speed
    const f32 speedChange = target.speed - currentSpeed;
    const f32 accel = accel_ * accelScale, decel = accelScale * decel_;
    f32 distAccel = 0, distBrake = 0;

    if (speedChange <= 0)
        distBrake = (speedChange * speedChange) / (decel * 2.0f);
    else
        distAccel = (speedChange * speedChange) / (accel * 2.0f);

    Gear::Vec3 toTarget = target.pos - pos;
    if (!onZ_) toTarget.z = 0;
    const f32 invDt = 1.0f / dt;
    const f32 needSpeed = std::sqrt(invDt * toTarget.y * invDt * toTarget.y + invDt * toTarget.x * invDt * toTarget.x +
                                    invDt * toTarget.z * invDt * toTarget.z);
    const f32 dist = lengthOf(toTarget);
    Gear::Vec3 dirTo = kNearZero < dist ? toTarget * (1.0f / dist) : currentDirection;

    // m_bSteering_UseBezier (off for the player) bends dirTo beyond 0.3 × the maximum speed
    if (m_bSteering_UseBezier && maxSpeed() * kBezierDistanceShare < dist) bezier(target, pos, dt, dist, dirTo);

    Gear::Vec3 newVelocity;
    if (distBrake <= dist || Gear::dot(dirTo, currentDirection) < -kNearZero) {
        f32 wantedSpeed;
        if (distAccel < dist) {
            wantedSpeed = target.cruiseSpeed;
            if (!(speedZero_ <= target.speed) && !(wantedSpeed - needSpeed < 0.0f)) wantedSpeed = needSpeed;
        } else {
            wantedSpeed = target.speed;
        }

        const f32 maximum = maxSpeed();
        if (0.0f <= wantedSpeed - maximum) wantedSpeed = maximum;
        const Gear::Vec3 wanted = dirTo * wantedSpeed;
        const Gear::Vec3 change = wanted - currentVelocity;
        const Gear::Vec3 need = change * invDt;
        f32 limit = accel;

        if (0.0f < currentSpeed && Gear::dot(need, currentVelocity) < 0.0f) limit = decel;
        const f32 needLen = lengthOf(need);
        newVelocity = limit <= needLen ? currentVelocity + change * (limit / needLen) : wanted;
        if (Gear::dot(newVelocity, currentVelocity) < 0.0f) {  // reversing: stop rather than overshoot
            const f32 step = lengthOf(newVelocity - currentVelocity);
            if (step < std::fabs(currentVelocity.x) || step < std::fabs(currentVelocity.y) ||
                step < std::fabs(currentVelocity.z))
                newVelocity = {};
        }
    } else {
        // Braking into the target: DECEL (not scaled), then the exact speed near the end
        f32 brakedSpeed = currentSpeed - decel_ * dt;
        if (brakedSpeed < 0.0f) brakedSpeed = 0.0f;
        if (dist < brakedSpeed * dt) {
            if (dist <= distBrake * 0.16666667f) {
                if (invDt * speedChange < decel_ * 6.0f) brakedSpeed = target.speed;
            } else {
                brakedSpeed = needSpeed;
            }
        }

        newVelocity = dirTo * brakedSpeed;
    }

    speed_ = lengthOf(newVelocity);
    if (kNearZero < speed_) dir_ = newVelocity * (1.0f / speed_);
}

void Steering::noCommand(f32 dt) {
    // FUN_102808F0
    f32 slowedSpeed = speed_ - decel_ * dt;
    if (slowedSpeed < 0.0f) slowedSpeed = 0.0f;
    const Gear::Vec3 slowedVelocity = dir_ * slowedSpeed;
    speed_ = lengthOf(slowedVelocity);
    if (kNearZero < speed_) dir_ = slowedVelocity * (1.0f / speed_);
}

void Steering::clampToMaxSpeed() {
    // FUN_10280A50: the maximum times m_StrafeSpeedCurve (+0x144; null for the player) of the
    // direction's dot with the body's sight (0x1027E070)
    f32 clampedSpeed = speed_;
    if (kNearZero < std::fabs(clampedSpeed)) {
        f32 maximum = maxSpeed();
        if (m_StrafeSpeedCurve) {
#pragma clang fp contract(off)
            const Gear::Vec3 bodyFacing = facing();
            const f32 facingDot = dir_.y * bodyFacing.y + bodyFacing.x * dir_.x + dir_.z * bodyFacing.z;
            maximum = g_AIFunctionTable->MTH_FloatCurve(m_StrafeSpeedCurve, facingDot) * maximum;
        }

        if (maximum - clampedSpeed < 0.0f) clampedSpeed = maximum;
    }

    const Gear::Vec3 clampedVelocity = dir_ * clampedSpeed;
    speed_ = lengthOf(clampedVelocity);
    if (kNearZero < speed_) dir_ = clampedVelocity * (1.0f / speed_);
}

void Steering::snapToGroundApply(OBJ* object) {
    // FUN_10282250, the ground snap: a ray 0.5 m down from the feet against the physics world
    // (world 0, default query params with the puppet's own bodies ignored, one hit), and the
    // hit's normal taken off the direction, which isn't normalised again: the wanted velocity gets
    // |v| into the surface below. (The caller checks the grace time: the puppet's +0x234 <= 0.)
    physics::Interface& physicsInterface = *g_physics_Interface;
    const Gear::Vec3 origin = object->posGet();  // the object's vt+0x18
    const Gear::Vec3 delta{0, 0, -0.5f};
    physics::QueryParams* params = physicsInterface.queryParamsNew();
    physics::Ray* ray = physicsInterface.rayNew();

    ray->set(&origin, &delta);
    params->ignoreObject(object);
    physics::World* world = physicsInterface.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* result = physicsInterface.castRayWorld(0, world, ray, 1, params);
    physicsInterface.queriesRun(0);
    if (result && result->countGet() != 0) {
        if (const physics::CastHit* hit = result->hitGet(0)) dir_ = dir_ - hit->normal;
    }

    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(params);
    physicsInterface.rayRelease(ray);
}

f32 Steering::sightSpeedMaxGet(const SteeringTarget& target) const {
    // FUN_1027E180 (MTH_FloatCurveMarkerSet first: the curve editor's marker)
    f32 maximum = sightSpeedMax_;
    if (sightSpeedCurve_) {
        const f32 curveValue = g_AIFunctionTable->MTH_FloatCurve(sightSpeedCurve_, speed_);
        maximum = (maximum - curveValue) * target.blend + curveValue;
    }

    return sightScale_ * maximum;
}

void Steering::sight(Gear::Mat4& matrix, const SteeringTarget& target, f32 dt, u32 bits, MDF* actionKit, f32 rates[2]) {
    // FUN_1027E6E0 (its third argument the rates, the steering's +0x204 from 0x1027F1E0)
    // (Stays whole: a cut of the rate-limited turn into its own function compiles to other instructions)
    const f32* elements = matrix.m;
    const Gear::Vec3 bodySight{elements[4], elements[5], elements[6]};
    const Gear::Vec3 bodyUp{elements[8], elements[9], elements[10]};
    f32 workRates[2] = {rates[0], rates[1]};
    Gear::Vec3 wantedSight = target.dir;

    // +0x14D: category 3 (wall climbing) keeps the sight's own height and rebuilds the body from
    // it; categories 4, 2 and 6 slerp the up toward the ground's (FUN_10272740): not the player's
    bool rebuild = puppet_ && puppet_->category(kSteeringCategoryClimbing);  // FUN_102720B0(3) on +0x1B0
    if (!rebuild) {
        // FUN_103013A0: the sight's part along the body's up taken off; the body's sight when
        // nothing is left
        const Gear::Vec3 upUnit = unit(bodyUp);
        const f32 alongUp = wantedSight.y * upUnit.y + wantedSight.x * upUnit.x + wantedSight.z * upUnit.z;
        wantedSight = {wantedSight.x - upUnit.x * alongUp, wantedSight.y - upUnit.y * alongUp,
                       wantedSight.z - upUnit.z * alongUp};
        if (std::sqrt(wantedSight.y * wantedSight.y + wantedSight.x * wantedSight.x + wantedSight.z * wantedSight.z) <
            kNearZero)
            wantedSight = bodySight;
        const f32 inverseLength = 1.0f / std::sqrt(wantedSight.y * wantedSight.y + wantedSight.x * wantedSight.x +
                                                   wantedSight.z * wantedSight.z);
        wantedSight = {wantedSight.x * inverseLength, wantedSight.y * inverseLength, wantedSight.z * inverseLength};
    }

    // Into the body's frame (FUN_100246B0, its transpose): the yaw and the pitch to turn
    Gear::Vec3 localSight{elements[1] * wantedSight.y + elements[0] * wantedSight.x + elements[2] * wantedSight.z,
                          elements[5] * wantedSight.y + elements[4] * wantedSight.x + elements[6] * wantedSight.z,
                          elements[9] * wantedSight.y + elements[8] * wantedSight.x + elements[10] * wantedSight.z};
    const f32 front = wantedSight.y * bodySight.y + wantedSight.x * bodySight.x + wantedSight.z * bodySight.z;
    const f32 inverseLocalLength =
        1.0f / std::sqrt(localSight.x * localSight.x + localSight.y * localSight.y + localSight.z * localSight.z);

    localSight = {localSight.x * inverseLocalLength, localSight.y * inverseLocalLength,
                  localSight.z * inverseLocalLength};
    const f32 pitch = wrapAngle(std::asin((front <= 0.0f ? -1.0f : 1.0f) * localSight.z));
    const f32 yaw = wrapAngle(f32(std::atan2(double(-localSight.x), double(localSight.y))));
    Gear::Vec3 newLocalSight;  // the new sight in the body's frame

    if (!m_bSight_ForceImmediate && !target.sightExact) {
        // Each angle at a rate that accelerates (SIGHT_ACCEL_MAX), brakes (SIGHT_DECEL_MAX) to
        // stop on the target, up to the maximum (FUN_1027E180)
        const f32 brakeFactor = 0.5f / (sightScale_ * sightDecel_);
        const f32 brakeAngle[2] = {workRates[0] * workRates[0] * brakeFactor,
                                   workRates[1] * workRates[1] * brakeFactor};
        const f32 maxRate = sightSpeedMaxGet(target), minRate = -maxRate;
        const f32 decelStep = sightScale_ * sightDecel_ * dt;
        const f32 invDt = 1.0f / dt;
        const f32 accelStep = sightAccel_ * sightScale_ * dt;
        const f32 angle[2] = {yaw, pitch};
        f32 turned[2] = {0.0f, 0.0f};

        for (int i = 0; i < 2; i++) {
            const f32 rate = workRates[i];
            const f32 direction = ((std::fabs(rate) <= kNearZero ? angle[i] : rate) < 0.0f) ? -1.0f : 1.0f;
            f32 slowedRate = rate - decelStep * direction;
            const f32 speededRate = accelStep * direction + rate;

            if (std::fabs(slowedRate) <= kNearZero || speededRate * slowedRate < 0.0f) slowedRate = 0.0f;
            f32 slowedClamped = minRate;
            if (0.0f <= slowedRate - minRate) slowedClamped = slowedRate;
            if (maxRate - slowedRate < 0.0f) slowedClamped = maxRate;
            f32 speededClamped = minRate;
            if (0.0f <= speededRate - minRate) speededClamped = speededRate;
            if (maxRate - speededRate < 0.0f) speededClamped = maxRate;
            const f32 lowestRate = 0.0f <= speededClamped - slowedClamped ? slowedClamped : speededClamped;
            const f32 highestRate = 0.0f <= slowedClamped - speededClamped ? slowedClamped : speededClamped;
            const f32 wantedRate = angle[i] * invDt;

            if (wantedRate < lowestRate || highestRate < wantedRate) {
                workRates[i] =
                    (std::fabs(angle[i]) < brakeAngle[i] || angle[i] * rate < 0.0f) ? slowedClamped : speededClamped;
                turned[i] = dt * workRates[i] + turned[i];
            } else if (kNearZero < std::fabs(wantedRate) || slowedClamped != 0.0f) {
                workRates[i] = wantedRate;
                turned[i] = angle[i];
            } else {
                workRates[i] = 0.0f;
                turned[i] = angle[i];
            }
        }

        rates[0] = workRates[0];
        rates[1] = workRates[1];
        const f32 sinYaw = std::sin(turned[0]), cosYaw = std::cos(turned[0]), sinPitch = std::sin(turned[1]);
        const f32 cosPitch = std::sqrt(1.0f - sinPitch * sinPitch);
        newLocalSight = {cosPitch * -sinYaw, cosPitch * cosYaw, sinPitch};
    } else {
        // At once: the rates the turn takes
        const f32 invDt = 1.0f / dt;
        rates[0] = yaw * invDt;
        rates[1] = invDt * pitch;
        newLocalSight = localSight;
    }

    // The magic box's turn (custom flag 0x1000), unless the puppet is fully ragdolled (+0x282)
    if (actionKit && !(puppet_ && puppet_->ragdollFull()) && (bits & kCustomFlagMagicBoxTurn)) {
        Gear::Vec3 magicBoxSight;
        g_AIFunctionTable->ACT_CurMBRotGet(actionKit, &magicBoxSight);
        newLocalSight =
            mbTurnBlend_ == 1.0f ? magicBoxSight : vecSlerp(Gear::Vec3{0, 1, 0}, magicBoxSight, mbTurnBlend_, false);
        rebuild = (bits & kCustomFlagMagicBoxVertical) != 0;
    }

    mbTurnBlend_ = 1.0f;
    const Gear::Vec3 newSight{
        elements[0] * newLocalSight.x + newLocalSight.y * elements[4] + elements[8] * newLocalSight.z,
        elements[5] * newLocalSight.y + elements[1] * newLocalSight.x + elements[9] * newLocalSight.z,
        elements[6] * newLocalSight.y + elements[2] * newLocalSight.x + elements[10] * newLocalSight.z};
    Gear::Vec3 rows[3];

    if (rebuild) {
        rowsFromSightUp(newSight, bodyUp, rows);
    } else {
        // The up slerped toward the target's at 0.5 rad/s
        const Gear::Vec3 targetUp = target.up;
        const f32 lengths = (targetUp.y * targetUp.y + targetUp.x * targetUp.x + targetUp.z * targetUp.z) *
                            (bodyUp.y * bodyUp.y + bodyUp.x * bodyUp.x + bodyUp.z * bodyUp.z);
        f32 angleBetween;

        if (-lengths < 0.0f) {
            const f32 cosine =
                (targetUp.y * bodyUp.y + targetUp.x * bodyUp.x + targetUp.z * bodyUp.z) / std::sqrt(lengths);
            angleBetween = cosine < 1.0f ? (-1.0f < cosine ? std::acos(cosine) : kPiRadians) : 0.0f;
        } else {
            angleBetween = std::acos(0.0f);
        }

        if (angleBetween - kNearZero < 0.0f) angleBetween = kNearZero;
        f32 slerpFraction = (dt * 0.5f) / angleBetween;
        slerpFraction = slerpFraction < 0.0f ? 0.0f : (1.0f - slerpFraction < 0.0f ? 1.0f : slerpFraction);
        rowsFromUpSight(vecSlerp(bodyUp, targetUp, slerpFraction, true), newSight, rows);
    }

    // FUN_10300440: the rotation rows set, the translation kept
    for (int i = 0; i < 3; i++) {
        matrix.m[i * 4 + 0] = rows[i].x;
        matrix.m[i * 4 + 1] = rows[i].y;
        matrix.m[i * 4 + 2] = rows[i].z;
        matrix.m[i * 4 + 3] = 0.0f;
    }

    matrix.m[15] = 1.0f;
}

void Steering::rootMotionApply(f32 dt, u32 bits, f32 blend, Gear::Vec3 mb) {
    // FUN_10280320 (after the flags' test; +0x200 keeps the last speed and +0x20D the flags' bit
    // 0x10000, which nothing here reads). FUN_1027E220: the current speed, velocity and direction
    // (z dropped unless on Z; (0,1,0) when too small)
    const f32 currentSpeed = speed_;
    Gear::Vec3 currentVelocity = dir_ * currentSpeed;
    if (!onZ_) currentVelocity.z = 0;
    Gear::Vec3 direction = dir_;
    if (!onZ_) direction.z = 0;
    if (std::fabs(direction.x) <= kNearZero && std::fabs(direction.y) <= kNearZero &&
        std::fabs(direction.z) <= kNearZero) {
        direction = {0, 1, 0};
    } else {
        direction = direction * (1.0f / lengthOf(direction));
    }

    // The move's scale (+0x220..+0x228, 1 each frame) and the time scale (+0x238): over dt; the
    // time scale back to 1
    const f32 timeScale = mbTimeScale_ / dt;
    const Gear::Vec3 magicBoxVelocity{mb.x * timeScale, mb.y * timeScale, mb.z * mbVerticalScale_ * timeScale};
    mbTimeScale_ = 1.0f;

    // Plus the soft collision's push (+0x1EC / +0x1F0) the steering's own share keeps
    const f32 moveX = push_.x * (1.0f - blend) + magicBoxVelocity.x;
    const f32 moveY = push_.y * (1.0f - blend) + magicBoxVelocity.y;
    if ((bits & kCustomFlagMagicBoxDirection) && (std::fabs(moveX) > kNearZero || std::fabs(moveY) > kNearZero)) {
        const f32 moveLength = std::sqrt(moveX * moveX + moveY * moveY);

        // 0x103006B0
        direction = vecSlerp(Gear::Vec3{moveX / moveLength, moveY / moveLength, 0.0f}, direction, blend, true);
    }

    f32 newSpeed = currentSpeed;
    const f32 horizontalSpeed = std::sqrt(moveX * moveX + moveY * moveY);
    if (bits & kCustomFlagMagicBoxSpeed) newSpeed = (newSpeed - horizontalSpeed) * blend + horizontalSpeed;
    Gear::Vec3 newVelocity{direction.x * newSpeed, direction.y * newSpeed, currentVelocity.z};
    if (bits & kCustomFlagMagicBoxVertical) newVelocity.z = magicBoxVelocity.z;
    speed_ = lengthOf(newVelocity);
    if (kNearZero < speed_) dir_ = newVelocity * (1.0f / speed_);
}

void Steering::applyToDyn(MDF* dynModifier, f32 dt, OBJ* object, f32 groundTimer, u32 bits) {
    // FUN_1027FB50. Two "special" states: the first (category 3, wall climbing; custom flag
    // 0x8000; the puppet's +0x282; +0x23D) drops the ground snap, the vertical speed kept and the
    // gravity; the second (+0x282; flag 0x800 or category 3, unless the puppet's signal list 1008
    // is live, +0x145: a zombie's fall landing; +0x1B4) turns gravity and the feet sphere off. The
    // puppet's +0x282: fully ragdolled (0x10275F30, every body of its ragdoll in mode 0 or 2)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const bool climbing = puppet_ && puppet_->category(kSteeringCategoryClimbing);  // FUN_102720B0(3) on +0x1B0
    const bool ragdolled = puppet_ && puppet_->ragdollFull();                      // +0x1B0's +0x282
    const bool groundlessState = climbing || (bits & kCustomFlagMagicBoxVertical) != 0 || ragdolled || noGravityFrame;
    const bool signal1008 = puppet_ && puppet_->signal1008();
    const bool floatingState =
        ragdolled || (((bits & kCustomFlagNoPushNoGravity) != 0 || climbing) && !signal1008) || noGravityHold_;

    // The ground snap, once the puppet has been off the ground for its grace time
    if (snapToGround && !onZ_ && !groundlessState && groundTimer <= 0.0f) snapToGroundApply(object);
    Gear::Vec3 wanted = dir_ * speed_;

    // When the puppet's actor (+0xBC, vt+0xAC) may not think (vt+0x130: a zombie's 0x10095790 is the
    // game-active bit and the cinematics' NPC lock, the player's 0x10254310 the bit alone), the
    // wanted speed is 0 and the DYN's apply is switched off: a zombie stays where it stands, without
    // gravity or collision, while a cinematic locks the NPCs (M01's wake-up keeps John Doe wedged
    // under the travel agency's iron curtain, docs/gameplay/zombie_types.md 10)
    bool think = true;
    if (puppet_ && puppet_->entity()) {
        if (const Entity* actor = puppet_->entity()->actorGet()) think = actor->mayThink();
    }

    if (!think) wanted = {};

    // The DYN applies unless m_bSteering_ForceNoDYN or a control bit (+0x1AC) or the actor may not
    // think: then the object moves by the velocity over TIME's dt itself (its vt+0x1C), without
    // collision or gravity
    const bool dynOn = !m_bSteering_ForceNoDYN && controlBits == 0 && think;
    ai.MDF_ControlApplySet(dynModifier, dynOn ? 1 : 0);
    if (!dynOn) {
        const f32 frameTime = ai.TIME_GetDT();
        const Gear::Vec3 position = object->posGet();
        const Gear::Vec3 newPosition{position.x + wanted.x * frameTime, position.y + wanted.y * frameTime,
                                     position.z + wanted.z * frameTime};

        object->posSet(&newPosition);
        return;
    }

    ai.DYN_FrictionSet(dynModifier, &frictionGround_);
    ai.DYN_FrictionModel_MinSpeedSet(dynModifier, minSpeed_);
    ai.DYN_FrictionModel_MinTractionSet(dynModifier, minTraction_);
    ai.DYN_FrictionModel_TimeToStopSet(dynModifier, 1.0f);
    ai.DYN_FlagsSet(dynModifier, kDynFlagAlwaysCollide, 0);  // always collide
    ai.DYN_MaxStepSet(dynModifier, maxStep_);
    ai.DYN_WallCosAngleSet(dynModifier, std::cos(maxFloorAngleDeg_ * kDegreesToRadians));
    Gear::Vec3 friction;
    ai.DYN_FrictionGet(dynModifier, &friction);
    const Gear::Vec3 traction{friction.x * wanted.x, friction.y * wanted.y, friction.z * wanted.z};
    ai.DYN_TractionSet(dynModifier, &traction);
    if (!onZ_ && !groundlessState) {
        Gear::Vec3 dynVelocity;
        ai.DYN_SpeedGet(dynModifier, &dynVelocity);
        if (std::fabs(wanted.x) <= minSpeed_ && std::fabs(wanted.y) <= minSpeed_ && std::fabs(wanted.z) <= minSpeed_) {
            // Near-still: don't slide down, and stop sooner
            if (ai.DYN_HasGroundReport(dynModifier) != 0 && dynVelocity.z < 0.0f) dynVelocity.z = 0.0f;
            ai.DYN_FrictionModel_MinSpeedSet(dynModifier, dt * std::fabs(gravity_.z) * 2.0f);
        }

        wanted.z = dynVelocity.z + wanted.z;
    }

    ai.DYN_FlagsSet(dynModifier, kDynFlagStopOnReverse, 0);  // stop on reverse
    ai.DYN_SpeedSet(dynModifier, &wanted);
    f32 factor = 0.0f;
    if (!groundlessState) {
        factor = 1.0f;
        if (slopeGravity_ && ai.DYN_HasGroundReport(dynModifier) != 0) {
            // The ground's slope as a fraction of the steepest floor: ground report 0's triangle
            // normal (field 1; up, DAT_1035C0E8, if there's none). On a slope (the normal's z past 1e-4
            // and 1e-4 short of 1) FUN_100110E0, a maximum, takes the larger of the curve's value and
            // how much the steering's direction goes along the slope's horizontal normal
            // (MTH_FloatCurveMarkerSet, the curve editor's marker, is not mirrored)
            Gear::Vec3 groundNormal{0, 0, 1};
            ai.DYN_ReportGetV(dynModifier, 0, kDynGroundReport, kDynReportTriangleNormal, &groundNormal);
            const f32 slope = std::acos(std::fmin(1.0f, std::fmax(-1.0f, groundNormal.z)));
            factor = ai.MTH_FloatCurve(slopeGravity_, slope / (maxFloorAngleDeg_ * kDegreesToRadians));
            if (kNearZero < groundNormal.z && kNearZero < 1.0f - groundNormal.z) {
#pragma clang fp contract(off)
                const f32 inverse = 1.0f / std::sqrt(groundNormal.x * groundNormal.x + groundNormal.y * groundNormal.y);
                const f32 along =
                    inverse * groundNormal.x * dir_.x + dir_.y * inverse * groundNormal.y + dir_.z * inverse * 0.0f;

                if (!(0.0f <= factor - along)) factor = along;
            }
        }
    }

    const Gear::Vec3 gravity = gravity_ * (floatingState ? 0.0f : factor);
    ai.DYN_GravitySet(dynModifier, &gravity);

    // ZDM 0 (the feet) is off in the second special state
    ai.DYN_ZDMFlagsSet(dynModifier, kZdmFeet, floatingState ? kZdmFlagOff : 0, floatingState ? 0 : kZdmFlagOff);

    // A rabbids::BunnyPuppet's (+0x23E) ZDM 1 (the head, walls only) too, and in its categories 7
    // (crouched) and 4 (crawling: under a crawl zone's ceiling, or a leg lost) (0x102720B0)
    if (bunny_) {
        const bool off =
            floatingState ||
            (puppet_ && (puppet_->category(kSteeringCategoryCrouched) || puppet_->category(kSteeringCategoryCrawling)));

        ai.DYN_ZDMFlagsSet(dynModifier, kZdmHead, off ? kZdmFlagOff : 0, off ? 0 : kZdmFlagOff);
    }
}

void Steering::reset(const SteeringTarget& target, MDF* dynModifier, f32 dt, OBJ* object, f32 groundTimer, u32 bits) {
    // FUN_10282410
    speed_ = target.speed;          // +0x1F8
    measuredSpeed_ = target.speed;  // +0x1FC (+0x200 too)
    dir_ = target.dir;              // +0x1C8
    measuredDir_ = target.dir;      // +0x1D4

    // (+0x1E0..+0x1E8, the correction, zero: not kept here)
    const bool savedHold = noGravityHold_, savedFrame = noGravityFrame;
    noGravityHold_ = true;
    noGravityFrame = true;
    applyToDyn(dynModifier, dt, object, groundTimer, bits);
    noGravityFrame = savedFrame;
    noGravityHold_ = savedHold;
}

}  // namespace Rabbids
