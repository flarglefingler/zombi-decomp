#include <cmath>

#include "Camera/View.h"
#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_shape.h"
#include "Motion/physics_world.h"
#include "Motion/sound_play.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectNatives.h"
#include "Sound/SLib/SlibAI.h"
#include "Particles/ParticleModifier.h"

// The floating zones (water): a static phantom box whose top is the water line (docs/formats/
// motion.md 4.8). Its bodies (props, physical ragdolls, projectiles: groups 1, 4, 12, 18) take its
// damping and sleep thresholds while in it, are pushed up by the buoyancy every substep, and the
// zone copies a splash (with its sound) and ripples for each entity that falls in. In the exe's
// scalar order: 0x79C0F0, 0x79C010, 0x79C6D0, 0x79D140, 0x79D6C0 and their helpers.
namespace LyN::Motion {

namespace {

using Gear::Vec3;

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

// 0x724D90: the library's damping (as Motion/physics_body.cpp's)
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

}  // namespace LyN::Motion
