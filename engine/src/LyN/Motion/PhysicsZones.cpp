#include <cmath>

#include "CRuntime/Msvcr110.h"
#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "Camera/View.h"
#include "MotionLibrary/RigidBody.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/ContactReports.h"
#include "Objects/ObjectNatives.h"
#include "Sound/SLib/SlibAI.h"
#include "Particles/ParticleModifier.h"
#include "Math/Matrices.h"
#include "Math/Vectors.h"
#include "Skeleton/SkeletonModifier.h"

// PhysicsZones (source): the three kinds of zone body, as PhysicsBody members (docs/formats/motion.md 4.8). A zone is a
// phantom body whose overlap reports (OverlapReport, ContactReports.h) the post-frame remakes (0x799780).
//   door zone         updateDoorZone: pushes the bodies it overlaps the way the door turns (0x79ECB0)
//   floating zones    water: damping, sleep thresholds, buoyancy, splashes and ripples (0x79C0F0 .. 0x79D6C0)
//   repulsive zone    updateRepulsiveZone: pushes the bodies it overlaps away, and refits a capsule (0x79D7D0)
// Every routine is in the exe's scalar order, in a file built with -ffp-contract=off: each stays whole, because the
// rounding of its float expressions mirrors the exe's.
//
// Was: zone_door.cpp (the door zone's frame), zone_floating.cpp (the floating zones), zone_repulsive.cpp (the
// repulsive zone).

namespace LyN::Motion {

namespace {

using Gear::Vec3;

// An overlap report's state (OverlapReport::state, docs/formats/motion.md 4.8): 0 the bodies began to overlap,
// 2 they've parted, 3 the zone's body was deactivated (0x799F00)
constexpr u32 kOverlapBegan = 0;
constexpr u32 kOverlapParted = 2;
constexpr u32 kOverlapExited = 3;

// The object of a body's entity (its MTN modifier's, +0x20), null without one. Shared by the door and the
// repulsive zone (one copy in the merged unit)
const LyN::Objects::GameObject* objectOf(const PhysicsBody& body) {
    const Modifier* modifier = body.entity().owner;
    return modifier ? modifier->owner() : nullptr;
}

// 0x478EA0: (x·x + y·y) + z·z. Shared by the floating and the repulsive zone (one copy in the merged unit)
f32 len2(Vec3 vector) { return (vector.x * vector.x + vector.y * vector.y) + vector.z * vector.z; }

// (a.x·b.x + a.y·b.y) + a.z·b.z
f32 dotXYZ(const Vec3& a, const Vec3& b) { return (a.x * b.x + a.y * b.y) + a.z * b.z; }

}  // namespace

// A door zone's frame (0x79ECB0; docs/formats/motion.md 4.8), in the exe's scalar order. One exe routine: kept whole.
void PhysicsBody::updateDoorZone(f32 dt) {
    // 0x79ECB0: each overlapping body that moves, of another object (as the repulsive zone's),
    // on the side the door turns toward
    const LyN::Objects::GameObject* self = objectOf(*this);
    const size_t reportCount = overlapReports_.size();  // +0x70, taken first
    for (size_t i = 0; i < reportCount; i++) {
        const OverlapReport& report = overlapReports_[i];  // 0x799110
        if (report.state == kOverlapExited) continue;
        PhysicsBody& other = *report.other;
        if (other.isStatic() || other.keyframed()) continue;  // vt+0xC, vt+0x100
        const LyN::Objects::GameObject* object = objectOf(other);
        if (object == self) continue;
        const LyN::Objects::GameObject* linkOwner = object && object->tableLink ? object->tableLink->owner : nullptr;
        if (linkOwner == self) continue;

        // The zone's matrix (vt+0x7C: rows X, Y, Z, T), the body's box centre (vt+0x1C, 0x7255A0)
        const Gear::Mat4 zoneMatrix = matrix();
        const Vec3 axisX{zoneMatrix.m[0], zoneMatrix.m[1], zoneMatrix.m[2]};
        const Vec3 axisY{zoneMatrix.m[4], zoneMatrix.m[5], zoneMatrix.m[6]};
        const Vec3 origin{zoneMatrix.m[12], zoneMatrix.m[13], zoneMatrix.m[14]};
        const LyN::MotionLibrary::Aabb box = other.library().proxy.aabb;
        const Vec3 boxCentre{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                             (box.min.z + box.max.z) * 0.5f};

        // Its offset from the zone's origin, flat; its distance (0x478EA0, √)
        const Vec3 offset{boxCentre.x - origin.x, boxCentre.y - origin.y, 0.0f};
        const f32 distance = std::sqrt((offset.x * offset.x + offset.y * offset.y) + offset.z * offset.z);

        // The zone's yaw rate (vt+0x2C along 0xDB9350, (0, 0, 1)) and the arc its turn sweeps at r
        // this frame: 2r·sin(ω·dt / 2)
        const Vec3 angular = angularVelocity();
        const f32 omega = (angular.x * 0.0f + angular.y * 0.0f) + angular.z * 1.0f;
        const f32 twoRadius = 2.0f * distance;
        const f32 arc = twoRadius * LyN::CRuntime::libm_sse2_sinf((omega * dt) * 0.5f);

        // The body's side of the zone along its Y and the turn's sign must agree (COMISS: a NaN
        // counts as negative; UCOMISS: unequal when either is)
        const f32 side = dotXYZ(offset, axisY) < 0.0f || std::isnan(dotXYZ(offset, axisY)) ? -1.0f : 1.0f;
        const f32 turn = omega < 0.0f || std::isnan(omega) ? -1.0f : 1.0f;
        if (!(side == turn)) continue;

        // Its velocity (vt+0x24): along Y set to the door's sensibility × RotationStrength ×
        // arc / dt, along X to the sensibility × CentrifugalStrength; woken (vt+0x20)
        Vec3 velocity = other.linearVelocity();
        const f32 alongYBefore = dotXYZ(velocity, axisY);
        velocity = {velocity.x - axisY.x * alongYBefore, velocity.y - axisY.y * alongYBefore,
                    velocity.z - axisY.z * alongYBefore};
        const f32 alongY = ((other.doorSensibility * door.rotationStrength) * arc) / dt;
        velocity = {velocity.x + axisY.x * alongY, velocity.y + axisY.y * alongY, velocity.z + axisY.z * alongY};
        const f32 alongXBefore = dotXYZ(velocity, axisX);
        velocity = {velocity.x - axisX.x * alongXBefore, velocity.y - axisX.y * alongXBefore,
                    velocity.z - axisX.z * alongXBefore};
        const f32 alongX = other.doorSensibility * door.centrifugalStrength;
        velocity = {velocity.x + axisX.x * alongX, velocity.y + axisX.y * alongX, velocity.z + axisX.z * alongX};
        other.setLinearVelocity(velocity, true);
    }
}

// The floating zones (water): a static phantom box whose top is the water line (docs/formats/
// motion.md 4.8). Its bodies (props, physical ragdolls, projectiles: groups 1, 4, 12, 18) take its
// damping and sleep thresholds while in it, are pushed up by the buoyancy every substep, and the
// zone copies a splash (with its sound) and ripples for each entity that falls in. In the exe's
// scalar order: 0x79C0F0, 0x79C010, 0x79C6D0, 0x79D140, 0x79D6C0 and their helpers.
namespace {

// PhysicsBody::flags (+0x14): 0x1000 the body is in a floating zone
constexpr u32 kBodyFlagInFloatingZone = 0x1000;

// The zone's two effects and sounds (its .mtn body's templates +0xE8 + 4i and sounds +0xF8 + 4i): the splash
// (with its sound) and the ripples
constexpr u32 kFloatingSplash = 0;
constexpr u32 kFloatingRipples = 1;

// A kept damping or sleep threshold with nothing kept (set to −1 after the restore)
constexpr f32 kNothingSaved = -1.0f;

// The sleep thresholds (+0xA4 .. +0xAC, the zone's +0x100 .. +0x108): linear velocity, angular velocity, still duration
constexpr int kSleepThresholdCount = 3;

// 0x724D90: the library's damping, 1 − 10^(−6·damping)
constexpr f32 kDampingBase = 10.0f;
constexpr f32 kDampingExponentScale = -6.0f;

// The water waves only within 20 m of view 0's camera (0x79C6D0)
constexpr f32 kWaveNearDistance = 20.0f;

// The cosine's argument (0xAA20CC): the wave's fraction of its wavelength × 2π
constexpr f32 kTwoPi = 6.2831855f;

// The zone's density × 1000 (0x79C6D0)
constexpr f32 kDensityScale = 1000.0f;

// A splash and its sound are skipped for an entity activated within the last 20 physics frames (0x79D140)
constexpr u32 kRecentActivationFrames = 20;

// The splash sound's parameter (SLib vt+0x88, 0x79BB30): the entity's speed clamped to 2..6, × 0.5, times its speed
// clamped to 0.25..1.5, × 4 (0x79D140)
constexpr u32 kSoundParameterSplashSpeed = 0x7D;
constexpr f32 kSoundFirstMin = 2.0f;
constexpr f32 kSoundFirstMax = 6.0f;
constexpr f32 kSoundFirstScale = 0.5f;
constexpr f32 kSoundSecondMin = 0.25f;
constexpr f32 kSoundSecondMax = 1.5f;
constexpr f32 kSoundSecondScale = 4.0f;

// 0x479410: the distance between two points, √(((a.y − b.y)² + (a.x − b.x)²) + (a.z − b.z)²)
f32 distance(Vec3 a, Vec3 b) {
    const f32 dz = (a.z - b.z) * (a.z - b.z);
    return std::sqrt(((a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x)) + dz);
}

// 0x7255A0: a box's centre, (min + max)·0.5
Vec3 centre(const Vec3 box[2]) {
    return {(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
}

// 0x724D90: the library's damping (as Motion/PhysicsBody.cpp's)
f32 dampingToLibrary(f32 damping) {
    const f32 atLeastZero = (damping - 0.0f >= 0.0f) ? damping : 0.0f;
    const f32 atMostOne = (1.0f - damping >= 0.0f) ? atLeastZero : 1.0f;
    return 1.0f - LyN::CRuntime::libm_sse2_powf(kDampingBase, kDampingExponentScale * atMostOne);
}

// 0x79C5A0(object, on, scale): the object's first PAR modifier (0x6339A0(10, 0)): its global size
// (+0x1AC) × scale, then each of its sub-systems' emission on or off (0x7E96E0)
void particlesSet(LyN::Objects::GameObject* object, bool on, f32 scale) {
    if (!object) return;
    auto* particles = static_cast<LyN::Particles::Modifier*>(object->modifier(LyN::Particles::kComponent, 0));
    if (!particles) return;
    particles->globalSizeScale(scale);
    particles->emittingSet(on);
}

}  // namespace

void PhysicsBody::setFloatingZone(PhysicsBody* zone) {
    // 0x79C0F0
    if (zone == floatingZone) return;
    const bool movable = !isStatic();  // vt+0xC
    LyN::MotionLibrary::RigidBody* libraryBody = rigid();
    if (floatingZone) {
        // Out of the old one (flag 0x1000 cleared): its own damping (0x729580 with +0x9C, every axis;
        // +0x24 = +0xA0 and the library's) and sleep thresholds (+0xA4 .. +0xAC) back, each kept
        // value −1 after
        flags &= ~kBodyFlagInFloatingZone;
        setLinearDampingAxes(savedLinearDamping, savedLinearDamping, savedLinearDamping);
        savedLinearDamping = kNothingSaved;
        angularDamping_ = savedAngularDamping;
        if (movable && libraryBody) libraryBody->angularDamping = dampingToLibrary(angularDamping_);  // 0x87FFD0
        savedAngularDamping = kNothingSaved;
        for (int i = 0; i < kSleepThresholdCount; i++) {
            if (movable && libraryBody) {
                libraryBody->sleepThresholds[i] = savedSleeping[i];  // 0x8801B0, 0x880190, 0x8801D0
            }

            savedSleeping[i] = kNothingSaved;
        }
    }

    floatingZone = zone;
    if (zone) {
        // Into the new one (flag 0x1000): its own kept, the zone's applied: the linear damping
        // horizontal, horizontal, vertical (0x79C640), the angular (+0xF8), the sleep thresholds
        // (+0x100 .. +0x108; the kept ones the library's, 0 for a static body)
        flags |= kBodyFlagInFloatingZone;
        savedLinearDamping = linearDamping_[0];
        setLinearDampingAxes(zone->floating.linearHorizontalDamping, zone->floating.linearHorizontalDamping,
                             zone->floating.linearVerticalDamping);
        savedAngularDamping = angularDamping_;
        angularDamping_ = zone->floating.angularDamping;
        if (movable && libraryBody) libraryBody->angularDamping = dampingToLibrary(angularDamping_);
        const f32 zoneSleep[kSleepThresholdCount] = {zone->floating.sleepingLinearVelocity,
                                                     zone->floating.sleepingAngularVelocity,
                                                     zone->floating.sleepingStillDuration};

        for (int i = 0; i < kSleepThresholdCount; i++) {
            savedSleeping[i] = movable ? sleepingThreshold(u32(i)) : 0.0f;  // 0x87FD90 / 0x87FD50 / 0x87FDC0
            if (movable && libraryBody) libraryBody->sleepThresholds[i] = zoneSleep[i];
        }
    }

    updateLists(false);  // 0x729E10(0)
}

void PhysicsBody::releaseFloatingZone() {
    // 0x79C010: each report not of a deactivated body whose body is in this zone, out of it; then
    // every ripple let go (0x79BD50(0))
    for (size_t i = 0; i < overlapReports_.size(); i++) {
        const OverlapReport& report = overlapReports_[i];
        if (report.state == kOverlapExited || !report.other) continue;
        if (report.other->floatingZone == this) report.other->setFloatingZone(nullptr);
    }

    stopRipples(nullptr);
}

// One exe routine (0x79C6D0): kept whole.
void PhysicsBody::applyBuoyancy(f32 substep) {
    // 0x79C6D0, for a body in a zone that isn't keyframed (vt+0x100) and goes up slower than the
    // zone's VelocityUpMaxNorm (+0xFC, COMISS: a NaN passes no test)
    PhysicsBody* zone = floatingZone;
    if (!zone || keyframed()) return;
    const Vec3 velocity = linearVelocity();  // vt+0x24
    if (!(zone->floating.velocityUpMaxNorm > velocity.z)) return;
    Physics* physics = Physics::instance();

    // The world's gravity (0x645820(entity +0x10) vt+0x2C), the body's box and centre, the zone's
    // box and centre
    const LyN::MotionLibrary::Vec3 gravity = entity_.managerWorld().library().desc().gravity;
    Vec3 box[2];
    boxGet(box);  // vt+0x1C
    const Vec3 boxCentre = centre(box);
    Vec3 zoneBox[2];
    zone->boxGet(zoneBox);
    const Vec3 zoneCentre = centre(zoneBox);

    // The water line: the zone's top, waving within 20 m of view 0's camera (the world's +0x7618
    // +0x60, 0x615580): a cosine of the distance from the zone's centre less the wave's speed × the
    // physics time (+0x18, 0x645680), over a wavelength of speed × period, × the half amplitude
    const LyN::Camera::View* view = LyN::Camera::view(0);
    const Vec3 eye = view ? Vec3{view->matrix.at(0, 3), view->matrix.at(1, 3), view->matrix.at(2, 3)} : Vec3{};
    const bool near = kWaveNearDistance > distance(eye, boxCentre);
    f32 wave = 0.0f;

    if (near) {
        const f32 physicsTime = physics ? physics->time() : 0.0f;
        const f32 wavelength = zone->floating.waveSpeed * zone->floating.wavePeriod;
        const f32 distanceToCentre = distance(zoneCentre, boxCentre);
        const f32 travelled = distanceToCentre - zone->floating.waveSpeed * physicsTime;
        const f32 remainder = f32(std::fmod(double(travelled), double(wavelength)));  // _CIfmod (0xAA20D2) on doubles

        wave = LyN::CRuntime::libm_sse2_cosf((remainder / wavelength) * kTwoPi);  // 0xAA20CC
    }

    const f32 level = wave * zone->floating.waveHalfAmplitude + zoneBox[1].z;

    // The submerged fraction (+0xBC): 1 with the box's top under the line, else the part below it
    const Gear::Mat4 world = matrix();  // vt+0x7C
    const Vec3 impulseCentre = {(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f,
                                (box[0].z + box[1].z) * 0.5f};

    submerged = 1.0f;
    if (box[1].z > level) submerged = (level - box[0].z) / (box[1].z - box[0].z);
    if (!(submerged > 0.0f)) return;

    // Upward, ((((volume × f) × f) × density·1000) × −g.z) × h × the body's sensibility (+0x8C)
    const f32 volumeNow = volume();  // vt+0x50
    const f32 density = zone->floating.density * kDensityScale;
    const f32 up = ((((volumeNow * submerged) * submerged) * density) * -gravity.z) * substep * floatingSensibility;
    const Vec3 impulse = {0.0f, 0.0f, up};

    // At the box's centre (+0xB0) ...
    buoyancyPoint = impulseCentre;
    if (1.0f > submerged) {
        // ... lowered, partly out of the water, toward its submerged part: the half extents of the
        // box with the body's inertia and mass (vt+0x64, in the body's frame; vt+0x44), a² = ((−I00 +
        // I11) + I22)·3/(2m) and so on, each body axis × its half extent dotted with (0, 0, −1), × (1
        // − f), through the body's rotation about the box's centre (the matrix's translation
        // overwritten with it, 0x48D030)
        const LyN::MotionLibrary::Matrix3 inertia = rigid() ? rigid()->inertiaRead() : LyN::MotionLibrary::Matrix3{};
        const f32 mass = this->mass();
        const f32 i00 = (inertia.row[0].x * 1.0f + inertia.row[0].y * 0.0f) + inertia.row[0].z * 0.0f;
        const f32 i11 = (inertia.row[1].x * 0.0f + inertia.row[1].y * 1.0f) + inertia.row[1].z * 0.0f;
        const f32 i22 = (inertia.row[2].x * 0.0f + inertia.row[2].y * 0.0f) + inertia.row[2].z * 1.0f;
        const f32 extentScale = 3.0f / (2.0f * mass);
        const f32 halfExtentX = std::sqrt(((-i00 + i11) + i22) * extentScale);
        const f32 halfExtentY = std::sqrt(((i00 - i11) + i22) * extentScale);
        const f32 halfExtentZ = std::sqrt(((i00 + i11) - i22) * extentScale);
        const Vec3 down = {0.0f, 0.0f, -1.0f};
        auto dotDown = [&](Vec3 axis) { return (down.x * axis.x + down.y * axis.y) + down.z * axis.z; };
        const Vec3 extentX = {world.m[0] * halfExtentX, world.m[1] * halfExtentX, world.m[2] * halfExtentX};
        const Vec3 extentY = {world.m[4] * halfExtentY, world.m[5] * halfExtentY, world.m[6] * halfExtentY};
        const Vec3 extentZ = {world.m[8] * halfExtentZ, world.m[9] * halfExtentZ, world.m[10] * halfExtentZ};
        const f32 emerged = 1.0f - submerged;
        const Vec3 lowering = {dotDown(extentX) * emerged, dotDown(extentY) * emerged, dotDown(extentZ) * emerged};

        // 0x48D030: ((m4·y + x·m0) + m8·z) + T, T the box's centre
        buoyancyPoint = {
            ((world.m[4] * lowering.y + lowering.x * world.m[0]) + world.m[8] * lowering.z) + impulseCentre.x,
            ((world.m[1] * lowering.x + world.m[5] * lowering.y) + world.m[9] * lowering.z) + impulseCentre.y,
            ((world.m[2] * lowering.x + world.m[6] * lowering.y) + world.m[10] * lowering.z) + impulseCentre.z};
    }

    // vt+0x34: the impulse at that point, neither scaled as a shot's, woken within the 20 m
    applyImpulseAt(impulse, buoyancyPoint, false, near);
}

void PhysicsBody::floatingZoneExits() {
    // 0x79D6C0: each deactivated body's report (state 3): its ripples let go (0x79BD50)
    const size_t reportCount = overlapReports_.size();
    for (size_t i = 0; i < reportCount && i < overlapReports_.size(); i++)
        if (overlapReports_[i].state == kOverlapExited) stopRipples(overlapReports_[i].other);
}

// One exe routine (0x79D140): kept whole.
void PhysicsBody::updateFloatingZone() {
    // 0x79D140: this frame's reports (their count taken first)
    Physics* physics = Physics::instance();
    const size_t reportCount = overlapReports_.size();
    for (size_t i = 0; i < reportCount && i < overlapReports_.size(); i++) {
        const OverlapReport report = overlapReports_[i];
        PhysicsBody* other = report.other;
        if (!other) continue;
        if (report.state == kOverlapBegan) {
            // Began: a body that moves takes the zone (0x79C0F0)
            if (other->isStatic()) continue;
            other->setFloatingZone(this);

            // Its entity's body 0 only (vt+8): the effects at its entity's box's centre on the zone's
            // top (the zone's box, vt+0x1C; the entity's enabled bodies' box, vt+0x3C)
            if (other->index() != 0) continue;
            Vec3 zoneBox[2];
            boxGet(zoneBox);
            Vec3 entityBox[2] = {};
            other->entity().enabledBox(entityBox);
            Vec3 at = centre(entityBox);
            at.z = zoneBox[1].z;

            // The splash's scale the box's diagonal (0x72DEE0 × 2), the ripples' its diagonal across
            // (0x79BF20 × 2): √((dx·dx + dy·dy) + dz·dz)·0.5, then × 2
            const Vec3 extent = {entityBox[1].x - entityBox[0].x, entityBox[1].y - entityBox[0].y,
                                 entityBox[1].z - entityBox[0].z};
            const f32 splashScale = (std::sqrt(len2(extent)) * 0.5f) * 2.0f;
            const f32 rippleScale = (std::sqrt(len2({extent.x, extent.y, 0.0f})) * 0.5f) * 2.0f;

            // The sound's parameter 0x7D: (its speed within 2..6) × 0.5 × (its speed within 0.25..1.5) × 4
            // (the two factors are named by their order: the first is the speed within 2..6)
            Vec3 velocity;
            other->linearVelocityGet(&velocity);  // vt+0x24
            const f32 speedFirst = std::sqrt(len2(velocity));
            f32 atLeastFirstMin = speedFirst;
            if (speedFirst - kSoundFirstMin < 0.0f) atLeastFirstMin = kSoundFirstMin;
            const f32 clampedFirst = (kSoundFirstMax - speedFirst < 0.0f) ? kSoundFirstMax : atLeastFirstMin;
            const f32 firstFactor = clampedFirst * kSoundFirstScale;
            const f32 speedSecond = std::sqrt(len2(velocity));
            f32 atLeastSecondMin = speedSecond;

            if (speedSecond - kSoundSecondMin < 0.0f) atLeastSecondMin = kSoundSecondMin;
            const f32 clampedSecond = (kSoundSecondMax - speedSecond < 0.0f) ? kSoundSecondMax : atLeastSecondMin;
            const f32 secondFactor = clampedSecond * kSoundSecondScale;
            const f32 parameter = firstFactor * secondFactor;

            // The splash and its sound, unless its entity was activated within the last 20 physics
            // frames (+0x158, 0xBCA130: the manager's +0x14)
            const bool recent = physics && other->entity().activationFrame + kRecentActivationFrames > physics->frame();
            if (!recent) {
                spawnFloatingEffect(kFloatingSplash, *other, at, splashScale);  // 0x79BC20(0, …)
                playFloatingSound(kFloatingSplash, *other, parameter);  // 0x79BB30(0, …)
            }

            spawnFloatingEffect(kFloatingRipples, *other, at, rippleScale);  // 0x79BC20(1, …): the ripples
        } else if (report.state == kOverlapParted) {
            // Parted: out of the zone (0x79C0F0(0)), its ripples let go (0x79BD50)
            if (other->isStatic()) continue;
            other->setFloatingZone(nullptr);
            stopRipples(other);
        }
    }

    // Each ripple, last to first: let go once its effect is gone (0x79BDD0); else on the zone's top
    // at its body's buoyancy point (vt+0x1C), emitting while the body isn't wholly under
    // (0x79C5A0(effect, +0xBC != 1, 1))
    Vec3 zoneBox[2];
    boxGet(zoneBox);
    for (size_t i = ripples_.size(); i-- > 0;) {
        LyN::Objects::GameObject* effect = LyN::Objects::GameObject::resolve(ripples_[i].effect);
        if (!effect) {
            removeRipple(i);
            continue;
        }

        const PhysicsBody* body = ripples_[i].body;
        const Vec3 position = {body->buoyancyPoint.x, body->buoyancyPoint.y, zoneBox[1].z};
        effect->posSet(&position);
        const bool under = body->submerged == 1.0f;  // UCOMISS with the parity: a NaN isn't
        particlesSet(effect, !under, 1.0f);
    }
}

void PhysicsBody::spawnFloatingEffect(u32 effectIndex, PhysicsBody& body, Vec3 position, f32 scale) {
    // 0x79BC20: the zone's .mtn body's template i (+0xE8 + 4i) copied (vt+0x80(1)), placed there
    // (vt+0x1C), applied (vt+0x6C(1)) and rendered (vt+0x74(1)), its particles scaled and emitting
    // (0x79C5A0); the ripples' copy (i 1) kept with its body (+0x11C)
    LyN::Objects::GameObject* model = motionBody ? motionBody->floatingEffect(effectIndex) : nullptr;
    if (!model) return;
    OBJ* duplicate = model->duplicate(true);
    if (!duplicate) return;
    LyN::Objects::GameObject* copy = LyN::Objects::GameObject::from(duplicate);
    copy->posSet(&position);
    copy->controlApplySet(true);
    copy->controlRenderSet(true);
    particlesSet(copy, true, scale);
    if (effectIndex == kFloatingRipples) ripples_.push_back({&body, copy->ref()});  // 0x723C00, vt+0x14, 0x857EC0
}

void PhysicsBody::playFloatingSound(u32 soundIndex, PhysicsBody& body, f32 parameter) {
    // 0x79BB30: the zone's sound i (+0xF8 + 4i) played (0x72ED60) on the surface of the body's first
    // shape (its .mtn shape's sound material, +0x14; 0 without a shape) for the zone's modifier,
    // following the zone's object (its +0x14's +0x20), then its parameter 0x7D (SLib vt+0x88)
    if (!motionBody) return;
    u32 surface = 0;
    if (!body.shapes().empty()) surface = body.shapes()[0]->data().soundMaterialId;
    Modifier& modifier = motionBody->owner();
    const i32 instance = soundPlay(motionBody->floatingSound(soundIndex), surface, modifier.owner(), modifier);
    Physics* physics = Physics::instance();

    if (physics && physics->sound) physics->sound->instanceParamSet(instance, kSoundParameterSplashSpeed, parameter);
}

void PhysicsBody::stopRipples(const PhysicsBody* body) {
    // 0x79BD50: last to first, those of the body (every one for null)
    for (size_t i = ripples_.size(); i-- > 0;)
        if (!body || ripples_[i].body == body) removeRipple(i);
}

void PhysicsBody::removeRipple(size_t rippleIndex) {
    // 0x79BDD0: its effect, when still there, destroyed (vt+0x88, 0x7106A0(1)); the reference let
    // go and the entry taken out
    if (LyN::Objects::GameObject* effect = LyN::Objects::GameObject::resolve(ripples_[rippleIndex].effect))
        LyN::Objects::OBJ_DestroyRequest(effect);
    ripples_.erase(ripples_.begin() + std::ptrdiff_t(rippleIndex));
}

void PhysicsBody::markOverlapsExited() {
    // 0x799F00
    if (!Physics::instance()) return;
    PhysicsWorld& world = entity_.managerWorld();  // 0x645820(entity +0x10)
    auto isZone = [&](const PhysicsBody* candidate) {  // 0x79AD10: in the world's overlap list (+0x6C)
        for (const PhysicsBody* listed : world.overlapReports)
            if (listed == candidate) return true;
        return false;
    };

    // A body that isn't a zone: its overlaps gathered and its reports made now, while its entity is
    // in a world and its library body enabled (0x799DB0, 0x799780)
    if (!isZone(this) && entity_.inWorld() && library_->enabled()) {
        gatherOverlaps();
        makeOverlapReports();
    }

    // Each zone it overlaps: its reports of this body marked state 3. (A report {3, the zone, this
    // body} also goes onto the zone's list +0x78, 0x79AEC0, which the next 0x799780 clears unread.)
    const size_t reportCount = overlapReports_.size();
    for (size_t i = 0; i < reportCount; i++) {
        if (overlapReports_[i].state == kOverlapExited) continue;
        PhysicsBody* zone = overlapReports_[i].other;
        if (!zone || !isZone(zone)) continue;
        for (OverlapReport& zoneReport : zone->overlapReports_)
            if (zoneReport.other == this) zoneReport.state = kOverlapExited;
    }
}

void PhysicsBody::leaveWorld() {
    // 0x726490
    markOverlapsExited();
    if (isFloatingZone()) releaseFloatingZone();
}

// A repulsive zone's frame (0x79D7D0; docs/formats/motion.md 4.8), in the exe's scalar order.
namespace {

// 0x478EA0: (x² + y²) + z². `len2` (the floating zone's) and `objectOf` (the door zone's: a body's entity's MTN
// modifier's object, +0x20, null without one) above are used here: one copy of each in the merged unit.

// PhysicsBody::flags (+0x14): 0x200 the zone pushes all round (also behind its motion), 0x4000 a capsule following
// the skeleton
constexpr u32 kBodyFlagRepulsiveAllRound = 0x200;
constexpr u32 kBodyFlagCapsuleFollowsSkeleton = 0x4000;

// The engine's shape type of a capsule (PhysicsShape::type(): 1 sphere, 2 box, 3 capsule, 4 hull, 5 mesh)
constexpr u32 kEngineShapeCapsule = 3;

// A direction is taken from a vector longer than this (else it stays zero)
constexpr f32 kMinDirectionLength = 0.001f;

// The zone's speed is at most 5 for the push
constexpr f32 kMaxZoneSpeed = 5.0f;

// The zone's velocity is turned half way toward the body: the angle × −0.5 (0x79D7D0)
constexpr f32 kTurnTowardBody = -0.5f;

// A length at or below this counts as zero: the turned direction then normalises by 1, the capsule isn't refitted
constexpr f32 kTinyLength = 1e-7f;

// The push wakes the body above this size
constexpr f32 kWakeImpulse = 0.2f;

// The capsule follows the skeleton between the middles of four bones (A0, A1 and B0, B1: repulsive.bones)
constexpr int kCapsuleBoneCount = 4;

// 0x7255A0: a box's centre, (min + max)·0.5
Vec3 centre(const LyN::MotionLibrary::Aabb& box) {
    return {(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};
}

// 0x5D09D0 (its only caller is 0x79D7D0): v turned by `angle` about `axis`, clockwise (the sine
// term is perp × the unit axis): proj = ((a.x·v.x + a.y·v.y) + a.z·v.z) / ((a.x² + a.y²) + a.z²),
// perp = v − a·proj, out = ((perp·cos + s·(perp × n)) + a·proj) per component, n = a·(1/√|a|²)
// (a is `axis`, v is `vector`)
Vec3 rotate(const Vec3& vector, f32 angle, const Vec3& axis) {
    const f32 projection = ((axis.x * vector.x + axis.y * vector.y) + axis.z * vector.z) /
                           ((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
    const Vec3 alongAxis = {axis.x * projection, axis.y * projection, axis.z * projection};
    const Vec3 perpendicular = {vector.x - alongAxis.x, vector.y - alongAxis.y, vector.z - alongAxis.z};
    const f32 cosine = LyN::CRuntime::libm_sse2_cosf(angle);
    Vec3 rotated = {cosine * perpendicular.x, cosine * perpendicular.y, cosine * perpendicular.z};
    const f32 inverseLength = 1.0f / std::sqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
    const Vec3 unitAxis = {inverseLength * axis.x, inverseLength * axis.y, inverseLength * axis.z};
    const Vec3 cross = {unitAxis.z * perpendicular.y - unitAxis.y * perpendicular.z,
                        unitAxis.x * perpendicular.z - unitAxis.z * perpendicular.x,
                        unitAxis.y * perpendicular.x - unitAxis.x * perpendicular.y};
    const f32 sine = LyN::CRuntime::libm_sse2_sinf(angle);

    rotated.x = (sine * cross.x + rotated.x) + alongAxis.x;
    rotated.y = (rotated.y + sine * cross.y) + alongAxis.y;
    rotated.z = (rotated.z + sine * cross.z) + alongAxis.z;
    return rotated;
}

}  // namespace

// One exe routine (0x79D7D0): kept whole.
void PhysicsBody::updateRepulsiveZone() {
    // 0x79D7D0
    const LyN::Objects::GameObject* self = objectOf(*this);
    const size_t reportCount = overlapReports_.size();  // +0x70, taken first
    for (size_t i = 0; i < reportCount; i++) {
        const OverlapReport& report = overlapReports_[i];  // 0x799110
        if (report.state == kOverlapExited) continue;
        PhysicsBody& other = *report.other;

        // A body that moves (vt+0xC, vt+0x100), of another object, and not one the zone's object
        // holds by a table link (its +0x58's first entry)
        if (other.isStatic() || other.keyframed()) continue;
        const LyN::Objects::GameObject* object = objectOf(other);
        if (object == self) continue;
        const LyN::Objects::GameObject* linkOwner = object && object->tableLink ? object->tableLink->owner : nullptr;
        if (linkOwner == self) continue;

        // Its box (vt+0x1C) and centre, its velocity (vt+0x24; its length, 0x478EA0, unused)
        const LyN::MotionLibrary::Aabb box = other.library().proxy.aabb;
        const Vec3 boxCentre = centre(box);
        const Vec3 bodyVelocity = other.linearVelocity();

        // The zone's box centre and velocity: its direction, its speed at most 5
        const Vec3 zoneCentre = centre(library_->proxy.aabb);
        Vec3 zoneDirection = {0.0f, 0.0f, 0.0f};
        Vec3 zoneVelocity = linearVelocity();
        f32 speed = std::sqrt(len2(zoneVelocity));

        if (kMinDirectionLength < speed) {
            const f32 inverseSpeed = 1.0f / speed;
            zoneDirection = {zoneVelocity.x * inverseSpeed, zoneVelocity.y * inverseSpeed,
                             zoneVelocity.z * inverseSpeed};
        }

        if (!(kMaxZoneSpeed - speed >= 0.0f)) speed = kMaxZoneSpeed;
        zoneVelocity = {zoneDirection.x * speed, zoneDirection.y * speed, zoneDirection.z * speed};

        // The horizontal offset from the zone to the body and its direction
        Vec3 offset = {boxCentre.x - zoneCentre.x, boxCentre.y - zoneCentre.y, 0.0f};
        Vec3 bodyDirection = {0.0f, 0.0f, 0.0f};
        const f32 offsetLength = std::sqrt(len2(offset));

        if (kMinDirectionLength < offsetLength) {
            const f32 inverseLength = 1.0f / offsetLength;
            bodyDirection = {offset.x * inverseLength, offset.y * inverseLength, offset.z * inverseLength};
        }

        // Behind the zone's motion: left alone, unless the zone pushes all round (flag 0x200)
        if (!(flags & kBodyFlagRepulsiveAllRound) &&
            0.0f > (offset.x * zoneDirection.x + offset.y * zoneDirection.y) + offset.z * zoneDirection.z)
            continue;
        const Vec3 centrifugalImpulse = {bodyDirection.x * repulsive.centrifugal,
                                         bodyDirection.y * repulsive.centrifugal,
                                         bodyDirection.z * repulsive.centrifugal};
        Vec3 movementImpulse = {0.0f, 0.0f, 0.0f};

        // The zone's velocity turned half way toward the body (about Z, 0xDB9350)
        const Vec3 up = {0.0f, 0.0f, 1.0f};
        const f32 angle = LyN::Math::vecSignedAngle(zoneDirection, bodyDirection, up);  // 0xB6BCD0
        const Vec3 turnedVelocity = rotate(zoneVelocity, kTurnTowardBody * angle, up);
        const f32 turnedSpeed = std::sqrt(len2(turnedVelocity));
        const f32 normaliseBy = turnedSpeed > kTinyLength ? turnedSpeed : 1.0f;
        const f32 inverseTurnedSpeed = 1.0f / normaliseBy;
        const Vec3 turnedDirection = {turnedVelocity.x * inverseTurnedSpeed, turnedVelocity.y * inverseTurnedSpeed,
                                      turnedVelocity.z * inverseTurnedSpeed};

        // ... when the body is slower along it: the difference, × the movement influence
        if (turnedSpeed > (bodyVelocity.x * turnedDirection.x + bodyVelocity.y * turnedDirection.y) +
                              bodyVelocity.z * turnedDirection.z)
            movementImpulse = {(turnedVelocity.x - bodyVelocity.x) * repulsive.movement,
                               (turnedVelocity.y - bodyVelocity.y) * repulsive.movement,
                               (turnedVelocity.z - bodyVelocity.z) * repulsive.movement};
        const Vec3 totalImpulse = {centrifugalImpulse.x + movementImpulse.x, centrifugalImpulse.y + movementImpulse.y,
                                   centrifugalImpulse.z + movementImpulse.z};

        // The impulse: × the body's mass (vt+0x44), × the strength, × the body's sensibility (+0x90)
        const f32 mass = other.mass();
        Vec3 impulse = {totalImpulse.x * mass, totalImpulse.y * mass, totalImpulse.z * mass};
        impulse = {impulse.x * repulsive.strength, impulse.y * repulsive.strength, impulse.z * repulsive.strength};
        const f32 sensibility = other.repulsiveSensibility;
        impulse = {impulse.x * sensibility, impulse.y * sensibility, impulse.z * sensibility};

        // At the body's centre moved back toward the zone by the rotation factor × its box's
        // largest extent (x against y, then against z; a tie keeps the first)
        const Vec3 extent = {box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z};
        const f32 largerXY = (extent.x - extent.y >= 0.0f) ? extent.x : extent.y;
        const f32 largestExtent = (largerXY - extent.z >= 0.0f) ? largerXY : extent.z;
        const f32 backOff = repulsive.rotationFactor * largestExtent;
        const Vec3 point = {boxCentre.x - offset.x * backOff, boxCentre.y - offset.y * backOff,
                            boxCentre.z - offset.z * backOff};

        // Woken when the push is above 0.2
        const bool wake = std::sqrt(len2(totalImpulse)) > kWakeImpulse;
        other.applyImpulseAt(impulse, point, false, wake);  // vt+0x34
    }

    // A capsule following the skeleton (shape 0 a capsule, flag 0x4000): refitted between the
    // middles of bones A0, A1 and of B0, B1 in the object's space
    if (shapes_.empty() || shapes_[0]->type() != kEngineShapeCapsule || !(flags & kBodyFlagCapsuleFollowsSkeleton) ||
        !motionBody)
        return;
    LyN::Skeleton::Modifier* skeleton = motionBody->owner().skeleton();  // +4's +0x14's +0x2C
    if (!skeleton) return;
    Vec3 bonePositions[kCapsuleBoneCount];
    for (int i = 0; i < kCapsuleBoneCount; i++) {
        if (skeleton->skeleton().find(repulsive.bones[i]) < 0) return;  // 0x635660
        const Gear::Mat4 boneMatrix = skeleton->bone(repulsive.bones[i]);  // 0x637F50
        bonePositions[i] = {boneMatrix.m[12], boneMatrix.m[13], boneMatrix.m[14]};
    }

    const Vec3 middleA = {(bonePositions[0].x + bonePositions[1].x) * 0.5f,
                          (bonePositions[0].y + bonePositions[1].y) * 0.5f,
                          (bonePositions[0].z + bonePositions[1].z) * 0.5f};
    const Vec3 middleB = {(bonePositions[2].x + bonePositions[3].x) * 0.5f,
                          (bonePositions[2].y + bonePositions[3].y) * 0.5f,
                          (bonePositions[2].z + bonePositions[3].z) * 0.5f};
    const Vec3 middle = {(middleA.x + middleB.x) * 0.5f, (middleA.y + middleB.y) * 0.5f,
                         (middleA.z + middleB.z) * 0.5f};

    // 0x479410: √((dy² + dx²) + dz²)
    const f32 dx = middleA.x - middleB.x;
    const f32 dy = middleA.y - middleB.y;
    const f32 dz = middleA.z - middleB.z;
    const f32 halfLength = std::sqrt((dy * dy + dx * dx) + dz * dz) * 0.5f;

    if (!(kTinyLength < halfLength)) return;
    const f32 inverseLength = 1.0f / (halfLength * 2.0f);
    const Vec3 axis = {(middleB.x - middleA.x) * inverseLength, (middleB.y - middleA.y) * inverseLength,
                       (middleB.z - middleA.z) * inverseLength};
    Gear::Mat4 frame = LyN::Math::fromYAxis(axis);  // 0xB631A0

    frame.m[12] = middle.x;
    frame.m[13] = middle.y;
    frame.m[14] = middle.z;
    shapes_[0]->setTransform(frame);  // vt+0x1C
    shapes_[0]->setCapsuleHalfLength(halfLength);  // vt+0xA0
}

}  // namespace LyN::Motion
