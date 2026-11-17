#include <cmath>

#include "CRuntime/Libm.h"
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
#include "Math/matrix.h"
#include "Math/vec_angle.h"
#include "Skeleton/SkeletonModifier.h"

// PhysicsZones (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   zone_door.cpp                         (no class of its own)
//   zone_floating.cpp                 (no class of its own)
//   zone_repulsive.cpp               (no class of its own)

namespace LyN::Motion {

// A door zone's frame (0x79ECB0; docs/formats/motion.md 4.8), in the exe's scalar order.
namespace {

using Gear::Vec3;

// The object of a body's entity (its MTN modifier's, +0x20), null without one
const LyN::Objects::GameObject* objectOf(const PhysicsBody& b) {
    const Modifier* m = b.entity().owner;
    return m ? m->owner() : nullptr;
}

// (a.x·b.x + a.y·b.y) + a.z·b.z
f32 dotXYZ(const Vec3& a, const Vec3& b) { return (a.x * b.x + a.y * b.y) + a.z * b.z; }

}  // namespace

void PhysicsBody::updateDoorZone(f32 dt) {
    // 0x79ECB0: each overlapping body that moves, of another object (as the repulsive zone's),
    // on the side the door turns toward
    const LyN::Objects::GameObject* self = objectOf(*this);
    const size_t n = overlapReports_.size();  // +0x70, taken first
    for (size_t i = 0; i < n; i++) {
        const OverlapReport& report = overlapReports_[i];  // 0x799110
        if (report.state == 3) continue;
        PhysicsBody& other = *report.other;
        if (other.isStatic() || other.keyframed()) continue;  // vt+0xC, vt+0x100
        const LyN::Objects::GameObject* object = objectOf(other);
        if (object == self) continue;
        const LyN::Objects::GameObject* linkOwner = object && object->tableLink ? object->tableLink->owner : nullptr;
        if (linkOwner == self) continue;

        // The zone's matrix (vt+0x7C: rows X, Y, Z, T), the body's box centre (vt+0x1C, 0x7255A0)
        const Gear::Mat4 m = matrix();
        const Vec3 x{m.m[0], m.m[1], m.m[2]}, y{m.m[4], m.m[5], m.m[6]}, t{m.m[12], m.m[13], m.m[14]};
        const LyN::MotionLibrary::Aabb box = other.library().proxy.aabb;
        const Vec3 c{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};

        // Its offset from the zone's origin, flat; its distance (0x478EA0, √)
        const Vec3 d{c.x - t.x, c.y - t.y, 0.0f};
        const f32 r = std::sqrt((d.x * d.x + d.y * d.y) + d.z * d.z);

        // The zone's yaw rate (vt+0x2C along 0xDB9350, (0, 0, 1)) and the arc its turn sweeps at r
        // this frame: 2r·sin(ω·dt / 2)
        const Vec3 w = angularVelocity();
        const f32 omega = (w.x * 0.0f + w.y * 0.0f) + w.z * 1.0f;
        const f32 twoR = 2.0f * r;
        const f32 arc = twoR * LyN::CRuntime::libm_sse2_sinf((omega * dt) * 0.5f);

        // The body's side of the zone along its Y and the turn's sign must agree (COMISS: a NaN
        // counts as negative; UCOMISS: unequal when either is)
        const f32 side = dotXYZ(d, y) < 0.0f || std::isnan(dotXYZ(d, y)) ? -1.0f : 1.0f;
        const f32 turn = omega < 0.0f || std::isnan(omega) ? -1.0f : 1.0f;
        if (!(side == turn)) continue;

        // Its velocity (vt+0x24): along Y set to the door's sensibility × RotationStrength ×
        // arc / dt, along X to the sensibility × CentrifugalStrength; woken (vt+0x20)
        Vec3 v = other.linearVelocity();
        const f32 vy = dotXYZ(v, y);
        v = {v.x - y.x * vy, v.y - y.y * vy, v.z - y.z * vy};
        const f32 along = ((other.doorSensibility * door.rotationStrength) * arc) / dt;
        v = {v.x + y.x * along, v.y + y.y * along, v.z + y.z * along};
        const f32 vx = dotXYZ(v, x);
        v = {v.x - x.x * vx, v.y - x.y * vx, v.z - x.z * vx};
        const f32 out = other.doorSensibility * door.centrifugalStrength;
        v = {v.x + x.x * out, v.y + x.y * out, v.z + x.z * out};
        other.setLinearVelocity(v, true);
    }
}

// The floating zones (water): a static phantom box whose top is the water line (docs/formats/
// motion.md 4.8). Its bodies (props, physical ragdolls, projectiles: groups 1, 4, 12, 18) take its
// damping and sleep thresholds while in it, are pushed up by the buoyancy every substep, and the
// zone copies a splash (with its sound) and ripples for each entity that falls in. In the exe's
// scalar order: 0x79C0F0, 0x79C010, 0x79C6D0, 0x79D140, 0x79D6C0 and their helpers.
namespace {

// 0x478EA0: (x·x + y·y) + z·z
f32 len2(Vec3 v) { return (v.x * v.x + v.y * v.y) + v.z * v.z; }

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
f32 dampingToLibrary(f32 d) {
    const f32 a = (d - 0.0f >= 0.0f) ? d : 0.0f;
    const f32 b = (1.0f - d >= 0.0f) ? a : 1.0f;
    return 1.0f - LyN::CRuntime::libm_sse2_powf(10.0f, -6.0f * b);
}

// 0x79C5A0(object, on, scale): the object's first PAR modifier (0x6339A0(10, 0)): its global size
// (+0x1AC) × scale, then each of its sub-systems' emission on or off (0x7E96E0)
void particlesSet(LyN::Objects::GameObject* o, bool on, f32 scale) {
    if (!o) return;
    auto* par = static_cast<LyN::Particles::Modifier*>(o->modifier(LyN::Particles::kComponent, 0));
    if (!par) return;
    par->globalSizeScale(scale);
    par->emittingSet(on);
}

}  // namespace

void PhysicsBody::setFloatingZone(PhysicsBody* zone) {
    // 0x79C0F0
    if (zone == floatingZone) return;
    const bool movable = !isStatic();  // vt+0xC
    LyN::MotionLibrary::RigidBody* r = rigid();
    if (floatingZone) {
        // Out of the old one (flag 0x1000 cleared): its own damping (0x729580 with +0x9C, every axis;
        // +0x24 = +0xA0 and the library's) and sleep thresholds (+0xA4 .. +0xAC) back, each kept
        // value −1 after
        flags &= ~0x1000u;
        setLinearDampingAxes(savedLinearDamping, savedLinearDamping, savedLinearDamping);
        savedLinearDamping = -1.0f;
        angularDamping_ = savedAngularDamping;
        if (movable && r) r->angularDamping = dampingToLibrary(angularDamping_);  // 0x87FFD0
        savedAngularDamping = -1.0f;
        for (int i = 0; i < 3; i++) {
            if (movable && r) r->sleepThresholds[i] = savedSleeping[i];  // 0x8801B0, 0x880190, 0x8801D0
            savedSleeping[i] = -1.0f;
        }
    }

    floatingZone = zone;
    if (zone) {
        // Into the new one (flag 0x1000): its own kept, the zone's applied: the linear damping
        // horizontal, horizontal, vertical (0x79C640), the angular (+0xF8), the sleep thresholds
        // (+0x100 .. +0x108; the kept ones the library's, 0 for a static body)
        flags |= 0x1000u;
        savedLinearDamping = linearDamping_[0];
        setLinearDampingAxes(zone->floating.linearHorizontalDamping, zone->floating.linearHorizontalDamping,
                             zone->floating.linearVerticalDamping);
        savedAngularDamping = angularDamping_;
        angularDamping_ = zone->floating.angularDamping;
        if (movable && r) r->angularDamping = dampingToLibrary(angularDamping_);
        const f32 zoneSleep[3] = {zone->floating.sleepingLinearVelocity, zone->floating.sleepingAngularVelocity,
                                  zone->floating.sleepingStillDuration};
        for (int i = 0; i < 3; i++) {
            savedSleeping[i] = movable ? sleepingThreshold(u32(i)) : 0.0f;  // 0x87FD90 / 0x87FD50 / 0x87FDC0
            if (movable && r) r->sleepThresholds[i] = zoneSleep[i];
        }
    }

    updateLists(false);  // 0x729E10(0)
}

void PhysicsBody::releaseFloatingZone() {
    // 0x79C010: each report not of a deactivated body whose body is in this zone, out of it; then
    // every ripple let go (0x79BD50(0))
    for (size_t i = 0; i < overlapReports_.size(); i++) {
        const OverlapReport& rep = overlapReports_[i];
        if (rep.state == 3 || !rep.other) continue;
        if (rep.other->floatingZone == this) rep.other->setFloatingZone(nullptr);
    }

    stopRipples(nullptr);
}

void PhysicsBody::applyBuoyancy(f32 h) {
    // 0x79C6D0, for a body in a zone that isn't keyframed (vt+0x100) and goes up slower than the
    // zone's VelocityUpMaxNorm (+0xFC, COMISS: a NaN passes no test)
    PhysicsBody* zone = floatingZone;
    if (!zone || keyframed()) return;
    const Vec3 v = linearVelocity();  // vt+0x24
    if (!(zone->floating.velocityUpMaxNorm > v.z)) return;
    Physics* physics = Physics::instance();

    // The world's gravity (0x645820(entity +0x10) vt+0x2C), the body's box and centre, the zone's
    // box and centre
    const LyN::MotionLibrary::Vec3 g = entity_.managerWorld().library().desc().gravity;
    Vec3 box[2];
    boxGet(box);  // vt+0x1C
    const Vec3 c = centre(box);
    Vec3 zoneBox[2];
    zone->boxGet(zoneBox);
    const Vec3 zc = centre(zoneBox);

    // The water line: the zone's top, waving within 20 m of view 0's camera (the world's +0x7618
    // +0x60, 0x615580): a cosine of the distance from the zone's centre less the wave's speed × the
    // physics time (+0x18, 0x645680), over a wavelength of speed × period, × the half amplitude
    const LyN::Camera::View* view = LyN::Camera::view(0);
    const Vec3 eye = view ? Vec3{view->matrix.at(0, 3), view->matrix.at(1, 3), view->matrix.at(2, 3)} : Vec3{};
    const bool near = 20.0f > distance(eye, c);
    f32 wave = 0.0f;

    if (near) {
        const f32 t = physics ? physics->time() : 0.0f;
        const f32 length = zone->floating.waveSpeed * zone->floating.wavePeriod;
        const f32 d = distance(zc, c);
        const f32 x = d - zone->floating.waveSpeed * t;
        const f32 m = f32(std::fmod(double(x), double(length)));  // _CIfmod (0xAA20D2) on doubles

        wave = LyN::CRuntime::libm_sse2_cosf((m / length) * 6.2831855f);  // 0xAA20CC
    }

    const f32 level = wave * zone->floating.waveHalfAmplitude + zoneBox[1].z;

    // The submerged fraction (+0xBC): 1 with the box's top under the line, else the part below it
    const Gear::Mat4 world = matrix();  // vt+0x7C
    const Vec3 bc = {(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
    submerged = 1.0f;
    if (box[1].z > level) submerged = (level - box[0].z) / (box[1].z - box[0].z);
    if (!(submerged > 0.0f)) return;

    // Upward, ((((volume × f) × f) × density·1000) × −g.z) × h × the body's sensibility (+0x8C)
    const f32 volumeNow = volume();  // vt+0x50
    const f32 density = zone->floating.density * 1000.0f;
    const f32 up = ((((volumeNow * submerged) * submerged) * density) * -g.z) * h * floatingSensibility;
    const Vec3 j = {0.0f, 0.0f, up};

    // At the box's centre (+0xB0) ...
    buoyancyPoint = bc;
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
        const f32 k = 3.0f / (2.0f * mass);
        const f32 a = std::sqrt(((-i00 + i11) + i22) * k);
        const f32 b = std::sqrt(((i00 - i11) + i22) * k);
        const f32 cc = std::sqrt(((i00 + i11) - i22) * k);
        const Vec3 down = {0.0f, 0.0f, -1.0f};
        auto dotDown = [&](Vec3 axis) { return (down.x * axis.x + down.y * axis.y) + down.z * axis.z; };
        const Vec3 xa = {world.m[0] * a, world.m[1] * a, world.m[2] * a};
        const Vec3 ya = {world.m[4] * b, world.m[5] * b, world.m[6] * b};
        const Vec3 za = {world.m[8] * cc, world.m[9] * cc, world.m[10] * cc};
        const f32 out = 1.0f - submerged;
        const Vec3 o = {dotDown(xa) * out, dotDown(ya) * out, dotDown(za) * out};

        // 0x48D030: ((m4·y + x·m0) + m8·z) + T, T the box's centre
        buoyancyPoint = {((world.m[4] * o.y + o.x * world.m[0]) + world.m[8] * o.z) + bc.x,
                         ((world.m[1] * o.x + world.m[5] * o.y) + world.m[9] * o.z) + bc.y,
                         ((world.m[2] * o.x + world.m[6] * o.y) + world.m[10] * o.z) + bc.z};
    }

    // vt+0x34: the impulse at that point, neither scaled as a shot's, woken within the 20 m
    applyImpulseAt(j, buoyancyPoint, false, near);
}

void PhysicsBody::floatingZoneExits() {
    // 0x79D6C0: each deactivated body's report (state 3): its ripples let go (0x79BD50)
    const size_t n = overlapReports_.size();
    for (size_t i = 0; i < n && i < overlapReports_.size(); i++)
        if (overlapReports_[i].state == 3) stopRipples(overlapReports_[i].other);
}

void PhysicsBody::updateFloatingZone() {
    // 0x79D140: this frame's reports (their count taken first)
    Physics* physics = Physics::instance();
    const size_t n = overlapReports_.size();
    for (size_t i = 0; i < n && i < overlapReports_.size(); i++) {
        const OverlapReport rep = overlapReports_[i];
        PhysicsBody* other = rep.other;
        if (!other) continue;
        if (rep.state == 0) {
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
            const Vec3 d = {entityBox[1].x - entityBox[0].x, entityBox[1].y - entityBox[0].y,
                            entityBox[1].z - entityBox[0].z};
            const f32 splashScale = (std::sqrt(len2(d)) * 0.5f) * 2.0f;
            const f32 rippleScale = (std::sqrt(len2({d.x, d.y, 0.0f})) * 0.5f) * 2.0f;

            // The sound's parameter 0x7D: (its speed within 2..6) × 0.5 × (its speed within 0.25..1.5) × 4
            Vec3 vel;
            other->linearVelocityGet(&vel);  // vt+0x24
            const f32 s1 = std::sqrt(len2(vel));
            f32 a = s1;
            if (s1 - 2.0f < 0.0f) a = 2.0f;
            const f32 slow = (6.0f - s1 < 0.0f) ? 6.0f : a;
            const f32 k1 = slow * 0.5f;
            const f32 s2 = std::sqrt(len2(vel));
            f32 b = s2;

            if (s2 - 0.25f < 0.0f) b = 0.25f;
            const f32 fast = (1.5f - s2 < 0.0f) ? 1.5f : b;
            const f32 k2 = fast * 4.0f;
            const f32 parameter = k1 * k2;

            // The splash and its sound, unless its entity was activated within the last 20 physics
            // frames (+0x158, 0xBCA130: the manager's +0x14)
            const bool recent = physics && other->entity().activationFrame + 20u > physics->frame();
            if (!recent) {
                spawnFloatingEffect(0, *other, at, splashScale);  // 0x79BC20(0, …)
                playFloatingSound(0, *other, parameter);          // 0x79BB30(0, …)
            }

            spawnFloatingEffect(1, *other, at, rippleScale);  // 0x79BC20(1, …): the ripples
        } else if (rep.state == 2) {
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
        const Vec3 p = {body->buoyancyPoint.x, body->buoyancyPoint.y, zoneBox[1].z};
        effect->posSet(&p);
        const bool under = body->submerged == 1.0f;  // UCOMISS with the parity: a NaN isn't
        particlesSet(effect, !under, 1.0f);
    }
}

void PhysicsBody::spawnFloatingEffect(u32 i, PhysicsBody& body, Vec3 position, f32 scale) {
    // 0x79BC20: the zone's .mtn body's template i (+0xE8 + 4i) copied (vt+0x80(1)), placed there
    // (vt+0x1C), applied (vt+0x6C(1)) and rendered (vt+0x74(1)), its particles scaled and emitting
    // (0x79C5A0); the ripples' copy (i 1) kept with its body (+0x11C)
    LyN::Objects::GameObject* model = motionBody ? motionBody->floatingEffect(i) : nullptr;
    if (!model) return;
    OBJ* made = model->duplicate(true);
    if (!made) return;
    LyN::Objects::GameObject* copy = LyN::Objects::GameObject::from(made);
    copy->posSet(&position);
    copy->controlApplySet(true);
    copy->controlRenderSet(true);
    particlesSet(copy, true, scale);
    if (i == 1) ripples_.push_back({&body, copy->ref()});  // 0x723C00, vt+0x14, 0x857EC0
}

void PhysicsBody::playFloatingSound(u32 i, PhysicsBody& body, f32 parameter) {
    // 0x79BB30: the zone's sound i (+0xF8 + 4i) played (0x72ED60) on the surface of the body's first
    // shape (its .mtn shape's sound material, +0x14; 0 without a shape) for the zone's modifier,
    // following the zone's object (its +0x14's +0x20), then its parameter 0x7D (SLib vt+0x88)
    if (!motionBody) return;
    u32 surface = 0;
    if (!body.shapes().empty()) surface = body.shapes()[0]->data().soundMaterialId;
    Modifier& m = motionBody->owner();
    const i32 h = soundPlay(motionBody->floatingSound(i), surface, m.owner(), m);
    Physics* physics = Physics::instance();

    if (physics && physics->sound) physics->sound->instanceParamSet(h, 0x7D, parameter);
}

void PhysicsBody::stopRipples(const PhysicsBody* body) {
    // 0x79BD50: last to first, those of the body (every one for null)
    for (size_t i = ripples_.size(); i-- > 0;)
        if (!body || ripples_[i].body == body) removeRipple(i);
}

void PhysicsBody::removeRipple(size_t i) {
    // 0x79BDD0: its effect, when still there, destroyed (vt+0x88, 0x7106A0(1)); the reference let
    // go and the entry taken out
    if (LyN::Objects::GameObject* effect = LyN::Objects::GameObject::resolve(ripples_[i].effect))
        LyN::Objects::OBJ_DestroyRequest(effect);
    ripples_.erase(ripples_.begin() + std::ptrdiff_t(i));
}

void PhysicsBody::markOverlapsExited() {
    // 0x799F00
    if (!Physics::instance()) return;
    PhysicsWorld& world = entity_.managerWorld();  // 0x645820(entity +0x10)
    auto isZone = [&](const PhysicsBody* b) {     // 0x79AD10: in the world's overlap list (+0x6C)
        for (const PhysicsBody* q : world.overlapReports)
            if (q == b) return true;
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
    const size_t n = overlapReports_.size();
    for (size_t i = 0; i < n; i++) {
        if (overlapReports_[i].state == 3) continue;
        PhysicsBody* zone = overlapReports_[i].other;
        if (!zone || !isZone(zone)) continue;
        for (OverlapReport& r : zone->overlapReports_)
            if (r.other == this) r.state = 3;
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

// 0x7255A0: a box's centre, (min + max)·0.5
Vec3 centre(const LyN::MotionLibrary::Aabb& b) {
    return {(b.min.x + b.max.x) * 0.5f, (b.min.y + b.max.y) * 0.5f, (b.min.z + b.max.z) * 0.5f};
}

// 0x5D09D0 (its only caller is 0x79D7D0): v turned by `angle` about `axis`, clockwise (the sine
// term is perp × the unit axis): proj = ((a.x·v.x + a.y·v.y) + a.z·v.z) / ((a.x² + a.y²) + a.z²),
// perp = v − a·proj, out = ((perp·cos + s·(perp × n)) + a·proj) per component, n = a·(1/√|a|²)
Vec3 rotate(const Vec3& v, f32 angle, const Vec3& a) {
    const f32 proj = ((a.x * v.x + a.y * v.y) + a.z * v.z) / ((a.x * a.x + a.y * a.y) + a.z * a.z);
    const Vec3 pa = {a.x * proj, a.y * proj, a.z * proj};
    const Vec3 perp = {v.x - pa.x, v.y - pa.y, v.z - pa.z};
    const f32 c = LyN::CRuntime::libm_sse2_cosf(angle);
    Vec3 out = {c * perp.x, c * perp.y, c * perp.z};
    const f32 k = 1.0f / std::sqrt((a.x * a.x + a.y * a.y) + a.z * a.z);
    const Vec3 n = {k * a.x, k * a.y, k * a.z};
    const Vec3 w = {n.z * perp.y - n.y * perp.z, n.x * perp.z - n.z * perp.x, n.y * perp.x - n.x * perp.y};
    const f32 s = LyN::CRuntime::libm_sse2_sinf(angle);

    out.x = (s * w.x + out.x) + pa.x;
    out.y = (out.y + s * w.y) + pa.y;
    out.z = (out.z + s * w.z) + pa.z;
    return out;
}

}  // namespace

void PhysicsBody::updateRepulsiveZone() {
    // 0x79D7D0
    const LyN::Objects::GameObject* self = objectOf(*this);
    const size_t n = overlapReports_.size();  // +0x70, taken first
    for (size_t i = 0; i < n; i++) {
        const OverlapReport& report = overlapReports_[i];  // 0x799110
        if (report.state == 3) continue;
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
        const Vec3 c = centre(box);
        const Vec3 vb = other.linearVelocity();

        // The zone's box centre and velocity: its direction, its speed at most 5
        const Vec3 zc = centre(library_->proxy.aabb);
        Vec3 dir = {0.0f, 0.0f, 0.0f};
        Vec3 vz = linearVelocity();
        f32 speed = std::sqrt(len2(vz));

        if (0.001f < speed) {
            const f32 k = 1.0f / speed;
            dir = {vz.x * k, vz.y * k, vz.z * k};
        }

        if (!(5.0f - speed >= 0.0f)) speed = 5.0f;
        vz = {dir.x * speed, dir.y * speed, dir.z * speed};

        // The horizontal offset from the zone to the body and its direction
        Vec3 d = {c.x - zc.x, c.y - zc.y, 0.0f};
        Vec3 nrm = {0.0f, 0.0f, 0.0f};
        const f32 dist = std::sqrt(len2(d));

        if (0.001f < dist) {
            const f32 k = 1.0f / dist;
            nrm = {d.x * k, d.y * k, d.z * k};
        }

        // Behind the zone's motion: left alone, unless the zone pushes all round (flag 0x200)
        if (!(flags & 0x200) && 0.0f > (d.x * dir.x + d.y * dir.y) + d.z * dir.z) continue;
        const Vec3 cvec = {nrm.x * repulsive.centrifugal, nrm.y * repulsive.centrifugal, nrm.z * repulsive.centrifugal};
        Vec3 m = {0.0f, 0.0f, 0.0f};

        // The zone's velocity turned half way toward the body (about Z, 0xDB9350)
        const Vec3 up = {0.0f, 0.0f, 1.0f};
        const f32 angle = LyN::Math::vecSignedAngle(dir, nrm, up);  // 0xB6BCD0
        const Vec3 vr = rotate(vz, -0.5f * angle, up);
        const f32 lr = std::sqrt(len2(vr));
        const f32 e = lr > 1e-7f ? lr : 1.0f;
        const f32 ke = 1.0f / e;
        const Vec3 u = {vr.x * ke, vr.y * ke, vr.z * ke};

        // ... when the body is slower along it: the difference, × the movement influence
        if (lr > (vb.x * u.x + vb.y * u.y) + vb.z * u.z)
            m = {(vr.x - vb.x) * repulsive.movement, (vr.y - vb.y) * repulsive.movement,
                 (vr.z - vb.z) * repulsive.movement};
        const Vec3 imp = {cvec.x + m.x, cvec.y + m.y, cvec.z + m.z};

        // The impulse: × the body's mass (vt+0x44), × the strength, × the body's sensibility (+0x90)
        const f32 mass = other.mass();
        Vec3 j = {imp.x * mass, imp.y * mass, imp.z * mass};
        j = {j.x * repulsive.strength, j.y * repulsive.strength, j.z * repulsive.strength};
        const f32 sens = other.repulsiveSensibility;
        j = {j.x * sens, j.y * sens, j.z * sens};

        // At the body's centre moved back toward the zone by the rotation factor × its box's
        // largest extent (x against y, then against z; a tie keeps the first)
        const Vec3 ext = {box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z};
        const f32 exy = (ext.x - ext.y >= 0.0f) ? ext.x : ext.y;
        const f32 maxE = (exy - ext.z >= 0.0f) ? exy : ext.z;
        const f32 k = repulsive.rotationFactor * maxE;
        const Vec3 p = {c.x - d.x * k, c.y - d.y * k, c.z - d.z * k};

        // Woken when the push is above 0.2
        const bool wake = std::sqrt(len2(imp)) > 0.2f;
        other.applyImpulseAt(j, p, false, wake);  // vt+0x34
    }

    // A capsule following the skeleton (shape 0 a capsule, flag 0x4000): refitted between the
    // middles of bones A0, A1 and of B0, B1 in the object's space
    if (shapes_.empty() || shapes_[0]->type() != 3 || !(flags & 0x4000) || !motionBody) return;
    LyN::Skeleton::Modifier* skeleton = motionBody->owner().skeleton();  // +4's +0x14's +0x2C
    if (!skeleton) return;
    Vec3 pos[4];
    for (int b = 0; b < 4; b++) {
        if (skeleton->skeleton().find(repulsive.bones[b]) < 0) return;  // 0x635660
        const Gear::Mat4 m = skeleton->bone(repulsive.bones[b]);         // 0x637F50
        pos[b] = {m.m[12], m.m[13], m.m[14]};
    }

    const Vec3 mid1 = {(pos[0].x + pos[1].x) * 0.5f, (pos[0].y + pos[1].y) * 0.5f, (pos[0].z + pos[1].z) * 0.5f};
    const Vec3 mid2 = {(pos[2].x + pos[3].x) * 0.5f, (pos[2].y + pos[3].y) * 0.5f, (pos[2].z + pos[3].z) * 0.5f};
    const Vec3 mid = {(mid1.x + mid2.x) * 0.5f, (mid1.y + mid2.y) * 0.5f, (mid1.z + mid2.z) * 0.5f};

    // 0x479410: √((dy² + dx²) + dz²)
    const f32 dx = mid1.x - mid2.x, dy = mid1.y - mid2.y, dz = mid1.z - mid2.z;
    const f32 half = std::sqrt((dy * dy + dx * dx) + dz * dz) * 0.5f;
    if (!(1e-7f < half)) return;
    const f32 k = 1.0f / (half * 2.0f);
    const Vec3 axis = {(mid2.x - mid1.x) * k, (mid2.y - mid1.y) * k, (mid2.z - mid1.z) * k};
    Gear::Mat4 frame = LyN::Math::fromYAxis(axis);  // 0xB631A0

    frame.m[12] = mid.x, frame.m[13] = mid.y, frame.m[14] = mid.z;
    shapes_[0]->setTransform(frame);         // vt+0x1C
    shapes_[0]->setCapsuleHalfLength(half);  // vt+0xA0
}

}  // namespace LyN::Motion
