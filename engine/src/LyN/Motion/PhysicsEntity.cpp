#include "Motion/PhysicsEntity.h"

#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Objects/GameObject.h"
#include "Zones/ZoneModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Gear/Logging/NanTrace.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "Motion/HitSurface.h"
#include "CRuntime/Libm.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Joints/JointSpherical.h"
#include "Motion/MotionSetup/mtn_constraint.h"
#include "Abi/Physics.h"
#include "Motion/MotionSetup/File.h"
#include "Physics/CapsuleCast.h"

// PhysicsEntity (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   physics_entity.cpp                (no class of its own)
//   physics_shape.cpp                  (no class of its own)
//   Joint.cpp                          (no class of its own)
//   Extraction.cpp                     (no class of its own)

namespace LyN::Motion {

PhysicsEntity::PhysicsEntity(std::string name, u32 worldIndex) : library_(std::move(name)), worldIndex_(worldIndex) {}

PhysicsEntity::~PhysicsEntity() {
    if (Physics::instance()) managerWorld().forgetPairsOf(*this);  // [I] T51 (8)
    removeFromWorld();
    for (auto& b : bodies_) library_.removeBody(b->library());
}

PhysicsWorld& PhysicsEntity::managerWorld() const { return Physics::instance()->world(worldIndex_); }

void PhysicsEntity::enabledBox(Gear::Vec3 minMax[2]) const {
    // 0x72DBB0: the first body enabled in the library (0x878B10) gives its box (vt+0x1C), each later
    // one widens it (0x72E010: a min kept while the other's minus it isn't negative, a max kept
    // while it minus the other's isn't)
    bool first = true;
    for (const auto& b : bodies_) {
        if (!b->library().enabled()) continue;
        Gear::Vec3 box[2];
        b->boxGet(box);
        if (first) {
            minMax[0] = box[0];
            minMax[1] = box[1];
            first = false;
            continue;
        }

        for (int i = 0; i < 3; i++) {
            f32& lo = (&minMax[0].x)[i];
            f32& hi = (&minMax[1].x)[i];
            const f32 blo = (&box[0].x)[i], bhi = (&box[1].x)[i];

            lo = 0.0f <= blo - lo ? lo : blo;
            hi = 0.0f <= hi - bhi ? hi : bhi;
        }
    }
}

PhysicsBody& PhysicsEntity::addBody(std::unique_ptr<LyN::MotionLibrary::Body> body) {
    LyN::MotionLibrary::Body& b = *body;
    library_.addBody(b);  // 0x8E43B0
    bodies_.push_back(std::make_unique<PhysicsBody>(std::move(body), *this));
    return *bodies_.back();
}

void PhysicsEntity::addToWorld() {
    // 0x72CC50
    if (inWorld() || !Physics::instance()) return;
    world_ = &managerWorld();
    world_->library().addEntity(library_);  // 0x877A30
    updateLists();
    for (auto& b : bodies_) b->updateLists(false);  // 0x726470
}

void PhysicsEntity::removeFromWorld() {
    // 0x72E3F0: each body's 0x726490, out of the library's world (0x877B30), then the lists
    // (0x72F9A0, each body's 0x726470)
    if (!inWorld()) return;
    for (auto& b : bodies_) b->leaveWorld();
    library_.world()->removeEntity(library_);
    world_ = nullptr;
    updateLists();
    for (auto& b : bodies_) b->updateLists(false);
}

void PhysicsEntity::updateLists() {
    // 0x72F9A0
    if (frozen_ || !Physics::instance()) return;
    const bool in = inWorld();
    bool keyframed = false, keyframedNotBlending = false, dynamic = false, motorised = false;
    for (auto& b : bodies_) {
        if (!b->library().enabled() || b->isStatic()) continue;
        if (!b->keyframed()) {
            dynamic = true;
            if (b->parentJointMotorised()) motorised = true;  // +0x10, 0x726230
        } else {
            keyframed = true;
            if (b->motionBody && b->motionBody->evolutionType == 0) keyframedNotBlending = true;
        }
    }

    PhysicsWorld& w = managerWorld();
    if ((in && keyframed) || motorised)
        PhysicsWorld::listAdd(w.preFrame, this);  // 0x72C920
    else
        PhysicsWorld::listRemove(w.preFrame, this);  // 0x72E7F0
    if (in && (dynamic || keyframedNotBlending))
        PhysicsWorld::listAdd(w.postFrame, this);  // 0x72CA30
    else
        PhysicsWorld::listRemove(w.postFrame, this);
    if (in && dynamic && analysis.on)
        PhysicsWorld::listAdd(w.analysis, this);  // 0x72C700
    else
        PhysicsWorld::listRemove(w.analysis, this);
    if (in && dynamic && analysis.on && analysis.sounds)
        PhysicsWorld::listAdd(w.sounds, this);  // 0x72C810
    else
        PhysicsWorld::listRemove(w.sounds, this);
    if (in && dynamic && !(skeletonExtractionPeriod < 0.0f))
        PhysicsWorld::listAdd(w.extraction, this);  // 0x72CB40
    else
        PhysicsWorld::listRemove(w.extraction, this);
}

void PhysicsEntity::prePhysics(f32 dt) {
    // 0x731070: an MTN's drive (vt+4, 0x7521D0), else a ZDE's (vt+8, 0x75E4E0)
    if (owner) {
        owner->prePhysics(dt);
    } else if (zone) {
        zone->prePhysics();
    }
}

LyN::Objects::GameObject* PhysicsEntity::ownerObject() const {
    if (owner) return owner->owner();
    if (zone) return zone->owner();
    return nullptr;
}

physics::Body* PhysicsEntity::bodyGet(u32 i) { return i < bodies_.size() ? bodies_[i].get() : nullptr; }

void PhysicsEntity::resetBodiesToTargets() {
    // 0x72CD10: its owner when it's an MTN (vt+4), then 0x7508E0
    if (owner) owner->resetBodiesToTargets();
}

void PhysicsEntity::command(i32 command, f32 value) {
    // 0x72CD40: its MTN modifier's (vt+4) 0x7A0DA0
    if (owner) owner->command(command, value);
}

void PhysicsEntity::setContactAnalyze(bool on) {
    // 0x72EEE0: +0x18, each analysed body's contact reports (vt+0xEC), the owner's 0x72FCB0, the lists
    analysis.on = on;
    for (u32 i : analysis.bodies)
        if (i < bodies_.size()) bodies_[i]->setContactReports(on);
    updateLists();
}

void PhysicsEntity::addAnalysedBody(u32 index) {
    // 0x72C580: appended (0x857EC0), its contact reports on (vt+0xEC(1)), the owner's 0x72FC10
    analysis.bodies.push_back(index);
    if (index < bodies_.size()) bodies_[index]->setContactReports(true);
}

namespace {

LyN::MotionLibrary::ShapeEntry& entryOf(PhysicsBody& b, u32 i) { return b.library().entries()[i]; }

// The setters' tail: the proxy's ORs and flags (0x879440 and the like), the body woken when its
// entity is in a world (0x890C60)
void refresh(PhysicsBody& b) {
    b.library().updateFilter();
    if (LyN::MotionLibrary::World* w = b.library().world()) w->wakeBody(b.library());
}

}  // namespace

u32 PhysicsShape::type() const {
    // 0x87AC80
    const LyN::MotionLibrary::Shape* s = entryOf(body_, entry_).shape.get();
    const u32 t = s ? s->type() & 0x7FFF : 0;
    return 2 <= t && t <= 7 ? t - 1 : 0;
}

void PhysicsShape::setTransform(const Gear::Mat4& m) {
    // 0x7A0100 -> 0x87B4A0
    Gear::nanTraceCheck("PhysicsShape::setTransform", m.m, 16);
    body_.library().setShapeTransform(entry_, LyN::MotionLibrary::Transform::fromMat4(m), true);
    if (LyN::MotionLibrary::World* w = body_.library().world()) w->wakeBody(body_.library());
}

void PhysicsShape::setCapsuleHalfLength(f32 h) {
    // 0x736070
    Gear::nanTraceCheck("PhysicsShape::setCapsuleHalfLength", &h, 1);
    LyN::MotionLibrary::setCapsuleHalfLength(body_.library(), entry_, h);
}

void PhysicsShape::setRadius(f32 r) { LyN::MotionLibrary::setSphereRadius(body_.library(), entry_, r); }

void PhysicsShape::setHalfExtents(Gear::Vec3 h) { LyN::MotionLibrary::setBoxHalfExtents(body_.library(), entry_, h); }

bool PhysicsShape::containsPoint(Gear::Vec3 p) const { return body_.library().containsPoint(entry_, p); }

void PhysicsShape::setGroup(u32 group, bool fromTable) {
    // 0x79FE10
    const u64 bit = u64(i64(i32(1u << (group & 0x1F))));  // 1 << g, sign-extended into the high word
    entryOf(body_, entry_).group = bit;  // 0x87B1D0
    refresh(body_);
    if (fromTable) setRules(groupRules(this->group()));  // 0x735B60 -> 0x6451C0 -> 0x79FF60
    swapRagdollGroup(body_.keyframed());                 // 0x7A0320 (the body's vt+0x100)
}

u32 PhysicsShape::group() const {
    // 0x7A03B0's vt+0x38: the entry's group bits shifted down until nothing's left (0x735B60)
    u64 g = entryOf(body_, entry_).group;
    u32 n = 0;
    while ((g >>= 1) != 0) n++;

    return n;
}

void PhysicsShape::swapRagdollGroup(bool keyframed) {
    // 0x7A0320
    const u32 g = group();
    if (g == 4) {
        if (keyframed) setGroup(5, true);
    } else if (g == 5 && !keyframed) {
        setGroup(4, true);
    }
}

void PhysicsShape::setRules(u64 rules) {
    entryOf(body_, entry_).rules = rules;  // 0x87B6B0
    refresh(body_);
}

void PhysicsShape::setLocalGroup(u32 group) {
    entryOf(body_, entry_).localGroup = 1u << (group & 0x1F);  // 0x87B390
    refresh(body_);
}

void PhysicsShape::setLocalRules(u32 rules) {
    entryOf(body_, entry_).localRules = rules;  // 0x87B430
    refresh(body_);
}

void PhysicsShape::setQueryFlags(u64 flags) {
    entryOf(body_, entry_).queryFlags = flags;  // 0x87B640 (no wake)
    body_.library().updateFilter();
}

void PhysicsShape::setDetects(bool on) {
    // 0x79FFB0 -> 0x87B290 (0x87A2C0: the entry's bit 0x4, the proxy's "no detection" flag); unless the
    // entry already collides and detects as asked (0x87AFF0)
    LyN::MotionLibrary::ShapeEntry& e = entryOf(body_, entry_);
    if (detects() == on) return;
    e.flags =
        u8(on ? e.flags | LyN::MotionLibrary::ShapeEntry::Detects : e.flags & ~LyN::MotionLibrary::ShapeEntry::Detects);
    refresh(body_);

    // Switching it on makes its body ignore what it overlaps (0x726080, only with the .mtn flag 0x800)
    if (on) body_.ignoreOverlappedBodies();
}

bool PhysicsShape::detects() const {
    const u8 f = body_.library().entries()[entry_].flags;
    return (f & LyN::MotionLibrary::ShapeEntry::Collidable) && (f & LyN::MotionLibrary::ShapeEntry::Detects);
}

void PhysicsShape::setReports(bool on) {
    // 0x7A01E0 -> 0x87B2C0: the entry's bit 0x8, then +0x6E bit 0 when no entry reports
    LyN::MotionLibrary::ShapeEntry& e = entryOf(body_, entry_);
    if (bool(e.flags & LyN::MotionLibrary::ShapeEntry::Reports) == on) return;
    e.flags =
        u8(on ? e.flags | LyN::MotionLibrary::ShapeEntry::Reports : e.flags & ~LyN::MotionLibrary::ShapeEntry::Reports);
    refresh(body_);
}

void PhysicsShape::setFlag10(bool on) {
    // 0x7A0040 -> 0x87B330: the entry's bit 0x10 and the body's +0x6C bit 0 (the world's event 4 / 5:
    // the CCD pass, MotionLibrary/Queries/Sweeps.h, casts the bodies with the bit)
    LyN::MotionLibrary::ShapeEntry& e = entryOf(body_, entry_);
    if (bool(e.flags & LyN::MotionLibrary::ShapeEntry::Flag10) == on) return;
    e.flags =
        u8(on ? e.flags | LyN::MotionLibrary::ShapeEntry::Flag10 : e.flags & ~LyN::MotionLibrary::ShapeEntry::Flag10);
    body_.library().updateCcd();
}

LyN::MotionLibrary::Constraint& Joint::addLibrary(PhysicsBody& base, PhysicsBody& attached,
                                                  std::unique_ptr<LyN::MotionLibrary::Constraint> j) {
    LyN::MotionLibrary::Entity* eb = base.library().entity();
    LyN::MotionLibrary::Entity* ea = attached.library().entity();
    if (ea != eb) return eb->world()->addConstraint(std::move(j));
    return eb->addConstraint(std::move(j));
}

std::unique_ptr<Joint> Joint::pointToPoint(PhysicsBody& base, PhysicsBody& attached, Gear::Vec3 anchorBase,
                                           Gear::Vec3 anchorAttached) {
    // 0x72B1E0
    LyN::MotionLibrary::Constraint& lib =
        addLibrary(base, attached,
                   std::make_unique<LyN::MotionLibrary::PointToPoint>(base.library(), &attached.library(), anchorBase,
                                                                      anchorAttached));
    auto joint = std::make_unique<Joint>(lib, base, attached);

    if (&base.entity() == &attached.entity()) attached.parentJoint = joint.get();
    return joint;
}

namespace {

// 0x890C60 on the library joint's body A (the library's setters end with it)
void wakeA(LyN::MotionLibrary::Constraint& c) {
    if (LyN::MotionLibrary::World* w = c.bodyA->world()) w->wakeBody(*c.bodyA);
}

}  // namespace

f32 motorGain(f32 s) {
    // 0x72AC60: c = (s − 0 ≥ 0) ? s : 0, then (1 − s ≥ 0) ? c : 1
    f32 c = (s - 0.0f >= 0.0f) ? s : 0.0f;
    if (!(1.0f - s >= 0.0f)) c = 1.0f;
    return LyN::CRuntime::libm_sse2_powf(10.0f, 6.0f * c) - 1.0f;
}

u32 Joint::kind() const { return library_->type(); }

void Joint::applyHingeMotor() {
    // 0x72B900 -> 0x87C740 (0x8F0D20: the mode, then a wake of A); the lists (0x72F9A0)
    auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
    hinge.desc.motorMode = hingeStrength_ == 0.0f ? 0 : hingeMode_;
    wakeA(hinge);
    base_->entity().updateLists();
}

void Joint::applySphericalMotor() {
    // 0x72B970 -> 0x87C960 (0x8F19A0, a wake of A); the lists
    auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
    spherical.desc.motorOn = sphericalStrength_ == 0.0f ? false : sphericalMotor_;
    wakeA(spherical);
    base_->entity().updateLists();
}

void Joint::setSphericalMotor(bool on) {
    // 0x72B8D0. [I] The write-back into the constraint's info (0x72BA10) isn't mirrored: the file
    // is shared (docs/deviations.md T51 (5))
    sphericalMotor_ = on;
    applySphericalMotor();
}

void Joint::setHingeMode(u32 mode) {
    // 0x72B6D0 (the info's +0x5C, 0x72B9D0, likewise)
    hingeMode_ = mode;
    applyHingeMotor();
}

void Joint::setSphericalTarget(const Gear::Mat4& m) {
    // 0x72B840: only with the motor on; the matrix's 3x3 (0x79F8A0) into the description (0x87C800)
    auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
    if (!spherical.desc.motorOn) return;
    for (int r = 0; r < 3; r++) spherical.desc.target.row[r] = {m.m[4 * r], m.m[4 * r + 1], m.m[4 * r + 2]};
    wakeA(spherical);
}

void Joint::setHingeTarget(f32 target) {
    // 0x72B680: only when the mode isn't 0 (0x87C670 -> 0x8F0DB0)
    auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
    if (hinge.desc.motorMode == 0) return;
    hinge.desc.motorTarget = target;
    wakeA(hinge);
}

void Joint::setStrength(f32 s) {
    // 0x7297B0: 0x72B5E0 for a hinge, 0x72B790 for a spherical joint: the gain into the
    // description (0x87C6A0 / 0x87C8A0, a wake of A), the motor applied, the strength into the
    // constraint's info (+0x68 / +0x8C: MtnConstraint::strength)
    if (link &&
        (kind() == LyN::MotionLibrary::Constraint::kHinge || kind() == LyN::MotionLibrary::Constraint::kSpherical))
        link->strength = s;
    if (kind() == LyN::MotionLibrary::Constraint::kHinge) {
        hingeStrength_ = s;
        auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
        hinge.desc.maxForce = motorGain(s);
        wakeA(hinge);
        applyHingeMotor();
    } else if (kind() == LyN::MotionLibrary::Constraint::kSpherical) {
        sphericalStrength_ = s;
        auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
        spherical.desc.maxForce = motorGain(s);
        wakeA(spherical);
        applySphericalMotor();
    }
}

// The entity's extraction (docs/formats/motion.md 4.4): a ragdoll's bodies pulled back out of the
// walls, down its bodies' tree from body 0 (0x72D060), after an effector that asks for it
// (entity vt+0x44, 0x72D030: 0x72CFB0(0.5, one way)) or every m_skeletonExtractionPeriod seconds
// while body 0 is awake (0x730200: 0x72CFB0(0, both ways)).
namespace {

// 0x7255A0: the box's centre, (min + max)·0.5 per axis
Gear::Vec3 centreOf(const LyN::MotionLibrary::Aabb& b) {
    return {(b.min.x + b.max.x) * 0.5f, (b.min.y + b.max.y) * 0.5f, (b.min.z + b.max.z) * 0.5f};
}

// 0x478EA0, SQRTSS
f32 norm3(Gear::Vec3 v) { return std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z); }

// A world ray (world 0, the mask, "any hit": maxHits 0) through the physics interface; whether
// it hit (result vt+0x10): the library's ray on MOTION's bodies (formats/motion_library.md 9.2;
// front faces only, so "there and back" can disagree on a mesh's one side)
bool worldRayHits(physics::Interface& q, Gear::Vec3 origin, Gear::Vec3 delta, u32 mask) {
    physics::Ray* ray = q.rayNew();
    ray->set(&origin, &delta);
    ray->commit();
    physics::QueryParams* params = q.queryParamsNew();
    params->queryMaskSet(mask, 0);
    params->commit();
    physics::Result* r = q.castRayWorld(0, q.worldGet(0), ray, 0, params);  // 0x5CFDB0(0, 0, 0)
    q.queriesRun(0);
    const bool hit = r && r->hasHit();
    q.resultRelease(r);
    q.queryParamsRelease(params);
    q.rayRelease(ray);

    return hit;
}

// The ray against the child body itself (0x72E2F0 -> physics::Interface vt+0x80 on the entity,
// mask 0x20000): its last hit on the body. [I] The library's ray against an entity isn't
// reimplemented: the body's spheres and capsules whose query flags have the mask's bit, at its
// physics pose (Physics/CapsuleCast.h: no hit from inside, so none from the body's own centre)
bool bodyRayHit(PhysicsBody& b, Gear::Vec3 origin, Gear::Vec3 delta, Gear::Vec3& hit) {
    bool any = false;
    const LyN::MotionLibrary::Transform frame = b.library().transform();
    for (auto& s : b.shapes()) {
        const LyN::MotionLibrary::ShapeEntry& e = b.library().entries()[s->entry()];
        if (!(e.queryFlags & 0x20000) || !e.shape) continue;
        const LyN::MotionLibrary::Transform f = e.transformIn(frame);
        Gear::Vec3 q0 = f.t, q1 = f.t;
        f32 reach = 0;

        if (e.shape->type() == LyN::MotionLibrary::Shape::kSphere) {
            reach = static_cast<const LyN::MotionLibrary::ShapeSphere&>(*e.shape).radius;
        } else if (e.shape->type() == LyN::MotionLibrary::Shape::kCapsule) {
            const auto& c = static_cast<const LyN::MotionLibrary::ShapeCapsule&>(*e.shape);
            reach = c.radius;
            q0 = {f.t.x - f.y.x * c.halfLength, f.t.y - f.y.y * c.halfLength, f.t.z - f.y.z * c.halfLength};
            q1 = {f.t.x + f.y.x * c.halfLength, f.t.y + f.y.y * c.halfLength, f.t.z + f.y.z * c.halfLength};
        } else {
            continue;
        }

        LyN::Physics::CapsuleContact k;
        if (!LyN::Physics::raySegment(origin, delta, q0, q1, reach, k)) continue;
        hit = k.onCapsule;
        any = true;
    }

    return any;
}

}  // namespace

void PhysicsEntity::extract() {
    // vt+0x44 (0x72D030): 0x72CFB0(0.5 (0xC946C8), one way)
    extractTree(0.5f, false);
}

void PhysicsEntity::extractPeriodically(f32 dt) {
    // 0x730200: with a body 0 that isn't asleep (vt+0xD8), the timer (+0x170) runs; past the period
    // (+0x16C) it's reset and the bodies extracted both ways without the push (0x72CFB0(0, 1))
    if (bodies_.empty() || bodies_[0]->asleep()) return;
    extractionTimer = extractionTimer + dt;
    if (skeletonExtractionPeriod < extractionTimer) {
        extractionTimer = 0;
        extractTree(0.0f, true);
    }
}

void PhysicsEntity::extractTree(f32 factor, bool twoWay) {
    // 0x72CFB0: with bodies (vt+0x24), from body 0 as a clear root at the zero vector (DAT_00DB932C)
    if (bodies_.empty()) return;
    extractFrom(0, true, {}, factor, twoWay);
}

void PhysicsEntity::extractFrom(u32 index, bool clear, Gear::Vec3 ref, f32 factor, bool twoWay) {
    // 0x72D060: this body's box centre (vt+0x1C, 0x7255A0), the reference when it's clear
    PhysicsBody& b = *bodies_[index];
    const Gear::Vec3 c = centreOf(b.library().proxy.aabb);
    if (clear) ref = c;
    const Body* data = b.motionBody ? &b.motionBody->data() : nullptr;
    const u32 n = data ? u32(data->children.size()) : 0;  // vt+0x158 (0x7256F0)
    physics::Interface* q = Physics::instance() ? Physics::instance()->queries : nullptr;

    for (u32 i = 0; i < n; i++) {
        const u32 childIndex = data->children[i];  // vt+0x15C (0x725690)
        if (childIndex >= bodies_.size()) continue;
        PhysicsBody& ch = *bodies_[childIndex];
        const Gear::Vec3 cc = centreOf(ch.library().proxy.aabb);
        bool ok = clear;

        if (clear && !ch.isStatic() && !ch.keyframed() && q) {
            const Gear::Vec3 off{cc.x - c.x, cc.y - c.y, cc.z - c.z};
            const f32 dist = norm3(off);
            if (dist != 0.0f) {
                Gear::Vec3 push{};
                if (0.0f < factor) {
                    // The child's half diagonal (0x72DEE0) along the offset, from its centre
                    const LyN::MotionLibrary::Aabb& box = ch.library().proxy.aabb;
                    const f32 half =
                        norm3({box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z}) * 0.5f;
                    const f32 k = half / dist;
                    const Gear::Vec3 dir{off.x * k, off.y * k, off.z * k};
                    Gear::Vec3 hit;

                    if (bodyRayHit(ch, cc, dir, hit))
                        push = {(hit.x - cc.x) * factor, (hit.y - cc.y) * factor, (hit.z - cc.z) * factor};
                }

                const Gear::Vec3 end{cc.x + push.x, cc.y + push.y, cc.z + push.z};
                const Gear::Vec3 d{end.x - c.x, end.y - c.y, end.z - c.z};

                // The world from this body's centre to the child's (mask 2: the LD surfaces); both
                // ways agreeing, or one way clear
                const bool there = worldRayHits(*q, c, d, 2);
                if (!twoWay) {
                    ok = !there;
                } else {
                    const bool back = worldRayHits(*q, end, {-d.x, -d.y, -d.z}, 2);
                    ok = there == back;
                }
            }
        }

        if (!ok) {
            // Moved by the offset from its centre to the reference (vt+0x84, vt+0x80)
            const Gear::Vec3 p = ch.position();
            ch.setPosition({p.x + (ref.x - cc.x), p.y + (ref.y - cc.y), p.z + (ref.z - cc.z)});
        }

        extractFrom(childIndex, ok, ref, factor, twoWay);
    }
}

}  // namespace LyN::Motion
