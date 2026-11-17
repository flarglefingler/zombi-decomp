// The physics entity of a MOTION component and what hangs off it (docs/formats/motion.md 4):
//   PhysicsEntity  the entity (0x72CE40): its bodies, the world's lists (0x72F9A0), the owner's drive, the contact
//                  analysis switches (0x72EEE0, 0x72C580) and the extraction of a ragdoll out of the walls (4.4:
//                  0x72D030, 0x730200, 0x72CFB0, 0x72D060);
//   PhysicsShape   a body wrapper's shape (0x735770, ...): its properties into the library's shape entry (0x7A7020);
//   Joint          the joint wrapper (0x72AB70) with its motor state (0x72B900, 0x72B970) and motorGain (0x72AC60).
// Was: physics_entity.cpp, physics_shape.cpp, Joint.cpp, Extraction.cpp (the extraction functions of PhysicsEntity).
// Built with -ffp-contract=off: no function here is cut into steps and no float expression has intermediates.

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

namespace LyN::Motion {

namespace {

// The library shape's type, as PhysicsShape::type() maps it to the engine's (0x87AC80)
constexpr i32 kLibraryShapeTypeMask = 0x7FFF;  // the type's low 15 bits
constexpr u32 kFirstLibraryShapeType = 2;      // the library's types 2 to 7 are the engine's 1 to 6
constexpr u32 kLastLibraryShapeType = 7;

// A shape's collision group (0x79FE10, 0x7A0320)
constexpr u32 kGroupShiftMask = 0x1F;      // a group number's bits: the entry's group is the bit 1 << group
constexpr u32 kRagdollGroup = 4;           // a ragdoll's shapes: the group of a body that isn't keyframed
constexpr u32 kKeyframedRagdollGroup = 5;  // the ragdoll's shapes on a keyframed body

// The extraction's rays (docs/formats/motion.md 4.4)
constexpr i32 kBodyRayQueryBit = 0x20000;  // the child body's own ray: the query flags the shapes need (0x72E2F0)
constexpr u32 kLdSurfaceQueryMask = 2;     // the world ray's mask: the LD surfaces
constexpr f32 kExtractPushFactor = 0.5f;   // the one-way extraction's push factor (0xC946C8, 0x72D030)

// motorGain (0x72AC60): 10^(6·s) − 1
constexpr f32 kMotorGainBase = 10.0f;
constexpr f32 kMotorGainExponentPerStrength = 6.0f;

}  // namespace

PhysicsEntity::PhysicsEntity(std::string name, u32 worldIndex) : library_(std::move(name)), worldIndex_(worldIndex) {}

PhysicsEntity::~PhysicsEntity() {
    if (Physics::instance()) managerWorld().forgetPairsOf(*this);  // [I] T51 (8)
    removeFromWorld();
    for (auto& body : bodies_) library_.removeBody(body->library());
}

PhysicsWorld& PhysicsEntity::managerWorld() const { return Physics::instance()->world(worldIndex_); }

void PhysicsEntity::enabledBox(Gear::Vec3 minMax[2]) const {
    // 0x72DBB0: the first body enabled in the library (0x878B10) gives its box (vt+0x1C), each later
    // one widens it (0x72E010: a min kept while the other's minus it isn't negative, a max kept
    // while it minus the other's isn't)
    bool first = true;
    for (const auto& body : bodies_) {
        if (!body->library().enabled()) continue;

        Gear::Vec3 box[2];
        body->boxGet(box);
        if (first) {
            minMax[0] = box[0];
            minMax[1] = box[1];
            first = false;
            continue;
        }

        for (int i = 0; i < 3; i++) {
            f32& low = (&minMax[0].x)[i];
            f32& high = (&minMax[1].x)[i];
            const f32 otherLow = (&box[0].x)[i];
            const f32 otherHigh = (&box[1].x)[i];

            low = 0.0f <= otherLow - low ? low : otherLow;
            high = 0.0f <= high - otherHigh ? high : otherHigh;
        }
    }
}

PhysicsBody& PhysicsEntity::addBody(std::unique_ptr<LyN::MotionLibrary::Body> body) {
    LyN::MotionLibrary::Body& libraryBody = *body;
    library_.addBody(libraryBody);  // 0x8E43B0
    bodies_.push_back(std::make_unique<PhysicsBody>(std::move(body), *this));
    return *bodies_.back();
}

void PhysicsEntity::addToWorld() {
    // 0x72CC50
    if (inWorld() || !Physics::instance()) return;

    world_ = &managerWorld();
    world_->library().addEntity(library_);  // 0x877A30
    updateLists();
    for (auto& body : bodies_) body->updateLists(false);  // 0x726470
}

void PhysicsEntity::removeFromWorld() {
    // 0x72E3F0: each body's 0x726490, out of the library's world (0x877B30), then the lists
    // (0x72F9A0, each body's 0x726470)
    if (!inWorld()) return;

    for (auto& body : bodies_) body->leaveWorld();
    library_.world()->removeEntity(library_);
    world_ = nullptr;
    updateLists();
    for (auto& body : bodies_) body->updateLists(false);
}

void PhysicsEntity::updateLists() {
    // 0x72F9A0
    if (frozen_ || !Physics::instance()) return;

    const bool entityInWorld = inWorld();
    bool keyframed = false;
    bool keyframedNotBlending = false;
    bool dynamic = false;
    bool motorised = false;

    for (auto& body : bodies_) {
        if (!body->library().enabled() || body->isStatic()) continue;

        if (!body->keyframed()) {
            dynamic = true;
            if (body->parentJointMotorised()) motorised = true;  // +0x10, 0x726230
        } else {
            keyframed = true;
            if (body->motionBody && body->motionBody->evolutionType == 0) keyframedNotBlending = true;
        }
    }

    PhysicsWorld& physicsWorld = managerWorld();
    if ((entityInWorld && keyframed) || motorised) {
        PhysicsWorld::listAdd(physicsWorld.preFrame, this);  // 0x72C920
    } else {
        PhysicsWorld::listRemove(physicsWorld.preFrame, this);  // 0x72E7F0
    }

    if (entityInWorld && (dynamic || keyframedNotBlending)) {
        PhysicsWorld::listAdd(physicsWorld.postFrame, this);  // 0x72CA30
    } else {
        PhysicsWorld::listRemove(physicsWorld.postFrame, this);
    }

    if (entityInWorld && dynamic && analysis.on) {
        PhysicsWorld::listAdd(physicsWorld.analysis, this);  // 0x72C700
    } else {
        PhysicsWorld::listRemove(physicsWorld.analysis, this);
    }

    if (entityInWorld && dynamic && analysis.on && analysis.sounds) {
        PhysicsWorld::listAdd(physicsWorld.sounds, this);  // 0x72C810
    } else {
        PhysicsWorld::listRemove(physicsWorld.sounds, this);
    }

    if (entityInWorld && dynamic && !(skeletonExtractionPeriod < 0.0f)) {
        PhysicsWorld::listAdd(physicsWorld.extraction, this);  // 0x72CB40
    } else {
        PhysicsWorld::listRemove(physicsWorld.extraction, this);
    }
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

physics::Body* PhysicsEntity::bodyGet(u32 index) { return index < bodies_.size() ? bodies_[index].get() : nullptr; }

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
    for (u32 bodyIndex : analysis.bodies)
        if (bodyIndex < bodies_.size()) bodies_[bodyIndex]->setContactReports(on);
    updateLists();
}

void PhysicsEntity::addAnalysedBody(u32 index) {
    // 0x72C580: appended (0x857EC0), its contact reports on (vt+0xEC(1)), the owner's 0x72FC10
    analysis.bodies.push_back(index);
    if (index < bodies_.size()) bodies_[index]->setContactReports(true);
}

namespace {

LyN::MotionLibrary::ShapeEntry& entryOf(PhysicsBody& body, u32 entryIndex) {
    return body.library().entries()[entryIndex];
}

// The setters' tail: the proxy's ORs and flags (0x879440 and the like), the body woken when its
// entity is in a world (0x890C60)
void refresh(PhysicsBody& body) {
    body.library().updateFilter();
    if (LyN::MotionLibrary::World* libraryWorld = body.library().world()) libraryWorld->wakeBody(body.library());
}

}  // namespace

u32 PhysicsShape::type() const {
    // 0x87AC80
    const LyN::MotionLibrary::Shape* shape = entryOf(body_, entry_).shape.get();
    const u32 libraryType = shape ? shape->type() & kLibraryShapeTypeMask : 0;
    return kFirstLibraryShapeType <= libraryType && libraryType <= kLastLibraryShapeType ? libraryType - 1 : 0;
}

void PhysicsShape::setTransform(const Gear::Mat4& matrix) {
    // 0x7A0100 -> 0x87B4A0
    Gear::nanTraceCheck("PhysicsShape::setTransform", matrix.m, 16);
    body_.library().setShapeTransform(entry_, LyN::MotionLibrary::Transform::fromMat4(matrix), true);
    if (LyN::MotionLibrary::World* libraryWorld = body_.library().world()) libraryWorld->wakeBody(body_.library());
}

void PhysicsShape::setCapsuleHalfLength(f32 halfLength) {
    // 0x736070
    Gear::nanTraceCheck("PhysicsShape::setCapsuleHalfLength", &halfLength, 1);
    LyN::MotionLibrary::setCapsuleHalfLength(body_.library(), entry_, halfLength);
}

void PhysicsShape::setRadius(f32 radius) { LyN::MotionLibrary::setSphereRadius(body_.library(), entry_, radius); }

void PhysicsShape::setHalfExtents(Gear::Vec3 halfExtents) {
    LyN::MotionLibrary::setBoxHalfExtents(body_.library(), entry_, halfExtents);
}

bool PhysicsShape::containsPoint(Gear::Vec3 point) const { return body_.library().containsPoint(entry_, point); }

void PhysicsShape::setGroup(u32 group, bool fromTable) {
    // 0x79FE10
    const u64 bit = u64(i64(i32(1u << (group & kGroupShiftMask))));  // 1 << g, sign-extended into the high word
    entryOf(body_, entry_).group = bit;                              // 0x87B1D0
    refresh(body_);
    if (fromTable) setRules(groupRules(this->group()));  // 0x735B60 -> 0x6451C0 -> 0x79FF60
    swapRagdollGroup(body_.keyframed());                 // 0x7A0320 (the body's vt+0x100)
}

u32 PhysicsShape::group() const {
    // 0x7A03B0's vt+0x38: the entry's group bits shifted down until nothing's left (0x735B60)
    u64 groupBits = entryOf(body_, entry_).group;
    u32 highestBit = 0;
    while ((groupBits >>= 1) != 0) highestBit++;

    return highestBit;
}

void PhysicsShape::swapRagdollGroup(bool keyframed) {
    // 0x7A0320
    const u32 currentGroup = group();
    if (currentGroup == kRagdollGroup) {
        if (keyframed) setGroup(kKeyframedRagdollGroup, true);
    } else if (currentGroup == kKeyframedRagdollGroup && !keyframed) {
        setGroup(kRagdollGroup, true);
    }
}

void PhysicsShape::setRules(u64 rules) {
    entryOf(body_, entry_).rules = rules;  // 0x87B6B0
    refresh(body_);
}

void PhysicsShape::setLocalGroup(u32 group) {
    entryOf(body_, entry_).localGroup = 1u << (group & kGroupShiftMask);  // 0x87B390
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
    LyN::MotionLibrary::ShapeEntry& entry = entryOf(body_, entry_);
    if (detects() == on) return;

    entry.flags = u8(on ? entry.flags | LyN::MotionLibrary::ShapeEntry::Detects
                        : entry.flags & ~LyN::MotionLibrary::ShapeEntry::Detects);
    refresh(body_);

    // Switching it on makes its body ignore what it overlaps (0x726080, only with the .mtn flag 0x800)
    if (on) body_.ignoreOverlappedBodies();
}

bool PhysicsShape::detects() const {
    const u8 flags = body_.library().entries()[entry_].flags;
    return (flags & LyN::MotionLibrary::ShapeEntry::Collidable) && (flags & LyN::MotionLibrary::ShapeEntry::Detects);
}

void PhysicsShape::setReports(bool on) {
    // 0x7A01E0 -> 0x87B2C0: the entry's bit 0x8, then +0x6E bit 0 when no entry reports
    LyN::MotionLibrary::ShapeEntry& entry = entryOf(body_, entry_);
    if (bool(entry.flags & LyN::MotionLibrary::ShapeEntry::Reports) == on) return;

    entry.flags = u8(on ? entry.flags | LyN::MotionLibrary::ShapeEntry::Reports
                        : entry.flags & ~LyN::MotionLibrary::ShapeEntry::Reports);
    refresh(body_);
}

void PhysicsShape::setFlag10(bool on) {
    // 0x7A0040 -> 0x87B330: the entry's bit 0x10 and the body's +0x6C bit 0 (the world's event 4 / 5:
    // the CCD pass, MotionLibrary/Queries/Sweeps.h, casts the bodies with the bit)
    LyN::MotionLibrary::ShapeEntry& entry = entryOf(body_, entry_);
    if (bool(entry.flags & LyN::MotionLibrary::ShapeEntry::Flag10) == on) return;

    entry.flags = u8(on ? entry.flags | LyN::MotionLibrary::ShapeEntry::Flag10
                        : entry.flags & ~LyN::MotionLibrary::ShapeEntry::Flag10);
    body_.library().updateCcd();
}

LyN::MotionLibrary::Constraint& Joint::addLibrary(PhysicsBody& base, PhysicsBody& attached,
                                                  std::unique_ptr<LyN::MotionLibrary::Constraint> libraryJoint) {
    LyN::MotionLibrary::Entity* baseEntity = base.library().entity();
    LyN::MotionLibrary::Entity* attachedEntity = attached.library().entity();
    if (attachedEntity != baseEntity) return baseEntity->world()->addConstraint(std::move(libraryJoint));
    return baseEntity->addConstraint(std::move(libraryJoint));
}

std::unique_ptr<Joint> Joint::pointToPoint(PhysicsBody& base, PhysicsBody& attached, Gear::Vec3 anchorBase,
                                           Gear::Vec3 anchorAttached) {
    // 0x72B1E0
    LyN::MotionLibrary::Constraint& libraryJoint =
        addLibrary(base, attached,
                   std::make_unique<LyN::MotionLibrary::PointToPoint>(base.library(), &attached.library(), anchorBase,
                                                                      anchorAttached));
    auto joint = std::make_unique<Joint>(libraryJoint, base, attached);

    if (&base.entity() == &attached.entity()) attached.parentJoint = joint.get();
    return joint;
}

namespace {

// 0x890C60 on the library joint's body A (the library's setters end with it)
void wakeA(LyN::MotionLibrary::Constraint& constraint) {
    if (LyN::MotionLibrary::World* libraryWorld = constraint.bodyA->world()) libraryWorld->wakeBody(*constraint.bodyA);
}

}  // namespace

f32 motorGain(f32 strength) {
    // 0x72AC60: clamped = (s − 0 ≥ 0) ? s : 0, then (1 − s ≥ 0) ? clamped : 1
    f32 clamped = (strength - 0.0f >= 0.0f) ? strength : 0.0f;
    if (!(1.0f - strength >= 0.0f)) clamped = 1.0f;
    return LyN::CRuntime::libm_sse2_powf(kMotorGainBase, kMotorGainExponentPerStrength * clamped) - 1.0f;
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

void Joint::setSphericalTarget(const Gear::Mat4& matrix) {
    // 0x72B840: only with the motor on; the matrix's 3x3 (0x79F8A0) into the description (0x87C800)
    auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
    if (!spherical.desc.motorOn) return;

    for (int row = 0; row < 3; row++)
        spherical.desc.target.row[row] = {matrix.m[4 * row], matrix.m[4 * row + 1], matrix.m[4 * row + 2]};
    wakeA(spherical);
}

void Joint::setHingeTarget(f32 target) {
    // 0x72B680: only when the mode isn't 0 (0x87C670 -> 0x8F0DB0)
    auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
    if (hinge.desc.motorMode == 0) return;

    hinge.desc.motorTarget = target;
    wakeA(hinge);
}

void Joint::setStrength(f32 strength) {
    // 0x7297B0: 0x72B5E0 for a hinge, 0x72B790 for a spherical joint: the gain into the
    // description (0x87C6A0 / 0x87C8A0, a wake of A), the motor applied, the strength into the
    // constraint's info (+0x68 / +0x8C: MtnConstraint::strength)
    if (link &&
        (kind() == LyN::MotionLibrary::Constraint::kHinge || kind() == LyN::MotionLibrary::Constraint::kSpherical))
        link->strength = strength;

    if (kind() == LyN::MotionLibrary::Constraint::kHinge) {
        hingeStrength_ = strength;
        auto& hinge = static_cast<LyN::MotionLibrary::Hinge&>(*library_);
        hinge.desc.maxForce = motorGain(strength);
        wakeA(hinge);
        applyHingeMotor();
    } else if (kind() == LyN::MotionLibrary::Constraint::kSpherical) {
        sphericalStrength_ = strength;
        auto& spherical = static_cast<LyN::MotionLibrary::Spherical&>(*library_);
        spherical.desc.maxForce = motorGain(strength);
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
Gear::Vec3 centreOf(const LyN::MotionLibrary::Aabb& box) {
    return {(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};
}

// 0x478EA0, SQRTSS
f32 norm3(Gear::Vec3 vector) { return std::sqrt((vector.x * vector.x + vector.y * vector.y) + vector.z * vector.z); }

// A world ray (world 0, the mask, "any hit": maxHits 0) through the physics interface; whether
// it hit (result vt+0x10): the library's ray on MOTION's bodies (formats/motion_library.md 9.2;
// front faces only, so "there and back" can disagree on a mesh's one side)
bool worldRayHits(physics::Interface& queries, Gear::Vec3 origin, Gear::Vec3 delta, u32 mask) {
    physics::Ray* ray = queries.rayNew();
    ray->set(&origin, &delta);
    ray->commit();
    physics::QueryParams* params = queries.queryParamsNew();
    params->queryMaskSet(mask, 0);
    params->commit();
    physics::Result* result = queries.castRayWorld(0, queries.worldGet(0), ray, 0, params);  // 0x5CFDB0(0, 0, 0)
    queries.queriesRun(0);
    const bool hit = result && result->hasHit();
    queries.resultRelease(result);
    queries.queryParamsRelease(params);
    queries.rayRelease(ray);

    return hit;
}

// The ray against the child body itself (0x72E2F0 -> physics::Interface vt+0x80 on the entity,
// mask 0x20000): its last hit on the body. [I] The library's ray against an entity isn't
// reimplemented: the body's spheres and capsules whose query flags have the mask's bit, at its
// physics pose (Physics/CapsuleCast.h: no hit from inside, so none from the body's own centre)
bool bodyRayHit(PhysicsBody& body, Gear::Vec3 origin, Gear::Vec3 delta, Gear::Vec3& hit) {
    bool any = false;
    const LyN::MotionLibrary::Transform bodyFrame = body.library().transform();
    for (auto& shape : body.shapes()) {
        const LyN::MotionLibrary::ShapeEntry& entry = body.library().entries()[shape->entry()];
        if (!(entry.queryFlags & kBodyRayQueryBit) || !entry.shape) continue;

        const LyN::MotionLibrary::Transform shapeFrame = entry.transformIn(bodyFrame);
        Gear::Vec3 segmentStart = shapeFrame.t;
        Gear::Vec3 segmentEnd = shapeFrame.t;
        f32 reach = 0;

        if (entry.shape->type() == LyN::MotionLibrary::Shape::kSphere) {
            reach = static_cast<const LyN::MotionLibrary::ShapeSphere&>(*entry.shape).radius;
        } else if (entry.shape->type() == LyN::MotionLibrary::Shape::kCapsule) {
            const auto& capsule = static_cast<const LyN::MotionLibrary::ShapeCapsule&>(*entry.shape);
            reach = capsule.radius;
            segmentStart = {shapeFrame.t.x - shapeFrame.y.x * capsule.halfLength,
                            shapeFrame.t.y - shapeFrame.y.y * capsule.halfLength,
                            shapeFrame.t.z - shapeFrame.y.z * capsule.halfLength};
            segmentEnd = {shapeFrame.t.x + shapeFrame.y.x * capsule.halfLength,
                          shapeFrame.t.y + shapeFrame.y.y * capsule.halfLength,
                          shapeFrame.t.z + shapeFrame.y.z * capsule.halfLength};
        } else {
            continue;
        }

        LyN::Physics::CapsuleContact contact;
        if (!LyN::Physics::raySegment(origin, delta, segmentStart, segmentEnd, reach, contact)) continue;

        hit = contact.onCapsule;
        any = true;
    }

    return any;
}

}  // namespace

void PhysicsEntity::extract() {
    // vt+0x44 (0x72D030): 0x72CFB0(0.5 (0xC946C8), one way)
    extractTree(kExtractPushFactor, false);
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

// 0x72D060, one routine: it stays whole (-ffp-contract=off), about 70 lines
void PhysicsEntity::extractFrom(u32 index, bool clear, Gear::Vec3 reference, f32 factor, bool twoWay) {
    // 0x72D060: this body's box centre (vt+0x1C, 0x7255A0), the reference when it's clear
    PhysicsBody& body = *bodies_[index];
    const Gear::Vec3 centre = centreOf(body.library().proxy.aabb);
    if (clear) reference = centre;

    const Body* data = body.motionBody ? &body.motionBody->data() : nullptr;
    const u32 childCount = data ? u32(data->children.size()) : 0;  // vt+0x158 (0x7256F0)
    physics::Interface* queries = Physics::instance() ? Physics::instance()->queries : nullptr;

    for (u32 i = 0; i < childCount; i++) {
        const u32 childIndex = data->children[i];  // vt+0x15C (0x725690)
        if (childIndex >= bodies_.size()) continue;

        PhysicsBody& child = *bodies_[childIndex];
        const Gear::Vec3 childCentre = centreOf(child.library().proxy.aabb);
        bool ok = clear;

        if (clear && !child.isStatic() && !child.keyframed() && queries) {
            const Gear::Vec3 offset{childCentre.x - centre.x, childCentre.y - centre.y, childCentre.z - centre.z};
            const f32 distance = norm3(offset);
            if (distance != 0.0f) {
                Gear::Vec3 push{};
                if (0.0f < factor) {
                    // The child's half diagonal (0x72DEE0) along the offset, from its centre
                    const LyN::MotionLibrary::Aabb& box = child.library().proxy.aabb;
                    const f32 half =
                        norm3({box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z}) * 0.5f;
                    const f32 scale = half / distance;
                    const Gear::Vec3 direction{offset.x * scale, offset.y * scale, offset.z * scale};
                    Gear::Vec3 hit;

                    if (bodyRayHit(child, childCentre, direction, hit))
                        push = {(hit.x - childCentre.x) * factor, (hit.y - childCentre.y) * factor,
                                (hit.z - childCentre.z) * factor};
                }

                const Gear::Vec3 end{childCentre.x + push.x, childCentre.y + push.y, childCentre.z + push.z};
                const Gear::Vec3 delta{end.x - centre.x, end.y - centre.y, end.z - centre.z};

                // The world from this body's centre to the child's (mask 2: the LD surfaces); both
                // ways agreeing, or one way clear
                const bool there = worldRayHits(*queries, centre, delta, kLdSurfaceQueryMask);
                if (!twoWay) {
                    ok = !there;
                } else {
                    const bool back = worldRayHits(*queries, end, {-delta.x, -delta.y, -delta.z}, kLdSurfaceQueryMask);
                    ok = there == back;
                }
            }
        }

        if (!ok) {
            // Moved by the offset from its centre to the reference (vt+0x84, vt+0x80)
            const Gear::Vec3 position = child.position();
            child.setPosition({position.x + (reference.x - childCentre.x), position.y + (reference.y - childCentre.y),
                               position.z + (reference.z - childCentre.z)});
        }

        extractFrom(childIndex, ok, reference, factor, twoWay);
    }
}

}  // namespace LyN::Motion
