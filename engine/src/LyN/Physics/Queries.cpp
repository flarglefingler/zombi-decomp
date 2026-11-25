#include "Physics/Queries.h"

#include <algorithm>
#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/WorldQuery.h"
#include "Motion/HitSurface.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Math/Matrices.h"
#include "Math/Vectors.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// The engine's physics::Interface: the queries the gamecode makes of the physics library, and the ray helpers.
//   The descriptors  Ray, SphereSweep, Sphere, Box, CapsuleSweep and QueryParams as the gamecode fills them (0x645E00,
//                    0x645F20, 0x645BE0, 0x647690, 0x732740), and the results and hits they give back (0x7348A0).
//   The casts        a ray, a sphere or capsule sweep and the overlaps are queued in their context and run by the
//                    MOTION library when the context's queries run (vt+0xFC, 0x8D2760); a library hit becomes the
//                    engine's (libraryHitSet).
//   The rest         the MOTION entities and bodies (vt+0x2C), joints, the ragdoll cap (vt+0x10C), the ballistic
//                    solve (vt+0x108) and the worlds' gravity and disabled pairs.
// Was: Queries.cpp (the physics::Interface queries: rays, sphere and capsule sweeps).
// Docs: docs/formats/physics.md (the engine's queries), docs/formats/motion_library.md 9 (the library's casts),
// docs/deviations.md T22 and T37.

// The worlds are tags: the MOTION manager's worlds by index.
struct physics::World {
    i32 index = 0;
};

namespace LyN::Physics {

namespace {

// The two worlds the manager makes: index 0 "Physics Main World", index 1 "Physics Zde World"
// (Motion/PhysicsWorld.h)
constexpr i32 kWorldCount = 2;
::physics::World worldTags[kWorldCount] = {{0}, {1}};

// The engine's gravity (0, 0, -20) without the manager (0x877B90)
constexpr f32 kEngineGravityZ = -20.0f;

// The .mtn body's linked entity type (m_linkedEntityType, +0x2C): 0 the object, 1 a skeleton bone
constexpr u32 kLinkedEntityBone = 1;

// The move mode moveModeGet answers for a body nothing simulates: 1, keyframed
constexpr u32 kMoveModeKeyframed = 1;

// The mask of a cast without params: any shape (any -1, 0xD42790: 0x733560, 0x7336A0)
constexpr u64 kAnyMask = ~0ull;

// The descriptors' mask setters take the low and the high 32 bits
constexpr int kHighWordShift = 32;

// The params' library filter (0x733D30 at the params' +0x48), or 0xD42790's without params (any
// −1: 0x733560, 0x7336A0)
template <class P>
void filterOf(const P* params, u64& mask, u64& all, u32& flags,
              std::vector<const LyN::MotionLibrary::Entity*>& entities) {
    mask = params ? params->mask : kAnyMask;
    all = params ? params->all : 0ull;
    flags = params ? params->flags : 0u;
    if (params) entities = params->entities;
}

}  // namespace

struct Queries::RayImplementation final : ::physics::Ray {
    void set(const Gear::Vec3* newOrigin, const Gear::Vec3* newDelta) override {
        // 0x645E00: the origin, the length (+0x1C: SQRTSS of 0x478EA0's (x² + y²) + z²) and the
        // unit direction (+0x10: the delta times 1 / the length)
#pragma clang fp contract(off)
        origin = *newOrigin;
        delta = *newDelta;
        length = std::sqrt((newDelta->x * newDelta->x + newDelta->y * newDelta->y) + newDelta->z * newDelta->z);
        const f32 inverseLength = 1.0f / length;
        dir = {newDelta->x * inverseLength, newDelta->y * inverseLength, newDelta->z * inverseLength};
    }

    // vt+0x10 (0x733FF0): the descriptor the cast copies (+0x24 the origin, +0x30 the direction,
    // +0x3C the length): the same values here
    void commit() override {}
    f32 lengthGet() const override { return length; }
    Gear::Vec3 origin;
    Gear::Vec3 delta;
    Gear::Vec3 dir;
    f32 length = 0;
};

struct Queries::Sweep final : ::physics::SphereSweep {
    void set(f32 newRadius, const Gear::Vec3* newOrigin, const Gear::Vec3* newDelta) override {
        // 0x645F20: the radius (+4), the centre (+8), the length (+0x20: SQRTSS of 0x478EA0's
        // (x² + y²) + z²) and the unit direction (+0x14: the delta times 1 / the length)
#pragma clang fp contract(off)
        radius = newRadius;
        origin = *newOrigin;
        length = std::sqrt((newDelta->x * newDelta->x + newDelta->y * newDelta->y) + newDelta->z * newDelta->z);
        const f32 inverseLength = 1.0f / length;
        dir = {newDelta->x * inverseLength, newDelta->y * inverseLength, newDelta->z * inverseLength};
    }

    // vt+0x10: the descriptor 0x87DCB0 copies (the same values here)
    void commit() override {}
    f32 radius = 0;
    f32 length = 0;
    Gear::Vec3 origin;
    Gear::Vec3 dir;
};

struct Queries::SphereImplementation final : ::physics::Sphere {
    void set(const Gear::Vec3* newCentre, f32 newRadius) override {
        centre = *newCentre;
        radius = newRadius;
    }

    void commit() override {}  // 0x7340A0: descriptor copies the same centre/radius
    Gear::Vec3 centre;
    f32 radius = 0;
};

struct Queries::BoxImplementation final : ::physics::Box {
    void set(const Gear::Mat4* newFrame, const Gear::Vec3* newHalfExtents) override {
        // 0x645BE0: the matrix copied whole (0x476350) and the half extents (+0x44)
        frame = *newFrame;
        halfExtents = *newHalfExtents;
    }

    // vt+0xC (0x733EC0): the descriptor's matrix without its w lanes (0x79FA10) and half extents
    void commit() override {}
    Gear::Mat4 frame = Gear::Mat4::identity();  // 0x6477B0: the identity and zero half extents
    Gear::Vec3 halfExtents;
};

struct Queries::Capsule final : ::physics::CapsuleSweep {
    void set(const Gear::Vec3* newAxis, f32 newRadius, f32 newHalfLength, const Gear::Vec3* newCentre,
             const Gear::Vec3* newDirection, f32 newLength) override {
        axis = *newAxis;
        radius = newRadius;
        halfLength = newHalfLength;
        centre = *newCentre;
        direction = *newDirection;
        length = newLength;
    }

    void commit() override {}
    Gear::Vec3 axis;
    Gear::Vec3 centre;
    Gear::Vec3 direction;
    f32 radius = 0;
    f32 halfLength = 0;
    f32 length = 0;
};

struct Queries::Params final : ::physics::QueryParams {
    void commit() override {}

    // [I] The objects' bodies are MOTION's; the collision objects the casts hit here stand in for
    // them, so an ignored object's collision objects are left out (by its key), and its own MOTION
    // bodies (by the object)
    void ignoreObject(OBJ* object) override {
        if (!object) return;
        ignored.push_back(LyN::Objects::GameObject::from(object)->key());
        ignoredObjects.push_back(object);

        // 0x732740: each of the object's MOTION components' (class 0x44, by rank) entity (+0x40),
        // whose library entity (+8) the commit's filter holds (0x733D30 -> 0x735340)
        const LyN::Objects::GameObject& gameObject = *LyN::Objects::GameObject::from(object);
        for (size_t i = 0; i < gameObject.modifierCount(LyN::Motion::kComponent); i++) {
            const auto* motionModifier =
                dynamic_cast<const LyN::Motion::Modifier*>(gameObject.modifier(LyN::Motion::kComponent, i));
            if (motionModifier) {
                if (LyN::Motion::PhysicsEntity* entity = motionModifier->entity())
                    entities.push_back(&entity->library());
            }
        }
    }

    void queryMaskSet(u32 low, u32 high) override { mask = u64(low) | (u64(high) << kHighWordShift); }
    void queryAllMaskSet(u32 low, u32 high) override { all = u64(low) | (u64(high) << kHighWordShift); }
    void reset() override {
        // 0x647690
        flags = 0;
        mask = LyN::Motion::kDefaultQueryMask;
        all = 0;
        ignored.clear();
        ignoredObjects.clear();
        entities.clear();
    }

    void queryFlagsAdd(u32 bits) override { flags |= bits; }
    std::vector<u32> ignored;
    std::vector<const OBJ*> ignoredObjects;
    std::vector<const LyN::MotionLibrary::Entity*> entities;
    u32 flags = 0;                              // +0x08
    u64 mask = LyN::Motion::kDefaultQueryMask;  // +0x10 (0x6400A0)
    u64 all = 0;                                // +0x18
};

struct Queries::Hit final : ::physics::CastHit {
    // 0x7348A0's hit: its surface (vt+0xC), game material (vt+0x10), object (vt+0x14), body kind
    // and part, and its +8 (the body wrapper) the gamecode tells hits apart by
    u32 materialGet() const override { return material; }
    u32 gameMaterialGet() const override { return gameMaterial; }
    OBJ* objectGet() const override { return object; }
    u8 bodyKindGet() const override { return kind; }
    u8 shapePartGet() const override { return part; }
    const void* shapeGet() const override { return body; }
    u64 shapeQueryFlagsGet() const override {
        // 0x7A0570: the library shape's query flags (the body's entry the hit is on)
        return body && entry < body->library().entries().size() ? body->library().entries()[entry].queryFlags : 0;
    }

    // The hit's body wrapper (+8): its vt+0xC (0x726450) and vt+0x100 (0x7261E0)
    bool bodyStaticGet() const override { return body && body->isStatic(); }
    bool bodyKeyframedGet() const override { return body && body->keyframed(); }
    ::physics::Body* bodyGet() const override { return body; }
    LyN::Motion::PhysicsBody* body = nullptr;
    u32 material = 0;
    u32 gameMaterial = 0;
    OBJ* object = nullptr;
    u32 entry = 0;  // +0x10: the shape's index on its body
    u8 kind = 0;
    u8 part = 0;
};

// [I] MOTION isn't simulated (T37): a run-time object's MOTION component answers with its bodies
// as the capsule sweep sees them: a bone-linked body at its bone, the others at the object; their
// collision has nothing to switch.
struct Queries::BodyImplementation final : ::physics::Body {
    // [I] Static when the .mtn body is (nothing simulated)
    bool staticIs() const override { return modifier->file().bodies[index].type == LyN::Motion::Body::kStatic; }
    void collisionSet(bool) override {}
    void queryFlagsSet(u64) override {}  // Query-only fallback has no library shapes.
    void positionGet(Gear::Vec3* out) const override {
        const LyN::Objects::GameObject* owner = modifier->owner();
        if (!owner) {
            *out = {};
            return;
        }

        const Gear::Mat4& ownerMatrix = owner->matrix;
        *out = {ownerMatrix.m[12], ownerMatrix.m[13], ownerMatrix.m[14]};  // the matrix's translation row
        const LyN::Motion::Body& body = modifier->file().bodies[index];
        auto* skeleton = static_cast<LyN::Skeleton::Modifier*>(owner->modifier(LyN::Skeleton::kComponent, 0));
        if (body.linkedEntityType != kLinkedEntityBone || !skeleton || skeleton->skeleton().find(body.boneChannel) < 0)
            return;

        const Gear::Mat4 boneMatrix = LyN::Math::mul(skeleton->bone(body.boneChannel), ownerMatrix);
        *out = {boneMatrix.m[12], boneMatrix.m[13], boneMatrix.m[14]};
    }

    void localCenterOfMassGet(Gear::Vec3* out) const override {
        // [I] T204/T37: legacy no-MOTION wrapper uses the stored local COM.
        *out = staticIs() ? Gear::Vec3{} : modifier->file().bodies[index].localCenterOfMass;
    }

    void worldCenterOfMassGet(Gear::Vec3* out) const override { positionGet(out); }  // existing no-MOTION T37

    // [I] A bone-linked body's frame is its bone's (the .mtn's bodies' own frames aren't read), the
    // others' the object's
    void matrixGet(Gear::Mat4* out) const override {
        const LyN::Objects::GameObject* owner = modifier->owner();
        if (!owner) {
            *out = Gear::Mat4::identity();
            return;
        }

        *out = owner->matrix;
        const LyN::Motion::Body& body = modifier->file().bodies[index];
        auto* skeleton = static_cast<LyN::Skeleton::Modifier*>(owner->modifier(LyN::Skeleton::kComponent, 0));
        if (body.linkedEntityType != kLinkedEntityBone || !skeleton || skeleton->skeleton().find(body.boneChannel) < 0)
            return;

        *out = LyN::Math::mul(skeleton->bone(body.boneChannel), owner->matrix);
    }

    // [I] Nothing simulated: an impulse does nothing, every body awake, enabled, keyframed (mode
    // 1), no zone
    void impulseApply(const Gear::Vec3*, bool, bool) override {}
    void impulseApplyAt(const Gear::Vec3*, const Gear::Vec3*, bool, bool, bool) override {}
    void matrixSet(const Gear::Mat4*) override {}
    void boxGet(Gear::Vec3 minMax[2]) const override {
        positionGet(&minMax[0]);
        minMax[1] = minMax[0];
    }

    void linearVelocitySet(const Gear::Vec3*, bool) override {}
    void linearVelocityGet(Gear::Vec3* out) const override { *out = {}; }
    void angularVelocitySet(const Gear::Vec3*, bool) override {}
    void angularVelocityGet(Gear::Vec3* out) const override { *out = {}; }
    void linearDampingSet(f32) override {}
    void angularDampingSet(f32) override {}
    u32 contactCountGet() const override { return 0; }
    const ::physics::Contact* contactGet(u32) const override { return nullptr; }
    void sleepingLinearVelocitySet(f32) override {}
    void sleepingAngularVelocitySet(f32) override {}
    void sleepingStillDurationSet(f32) override {}
    bool isAsleep() const override { return false; }
    void enableSet(bool) override {}
    bool isEnabled() const override { return true; }
    bool isRepulsiveZone() const override { return false; }
    u32 moveModeGet() const override { return kMoveModeKeyframed; }
    ::physics::Body* floatingZoneGet() const override { return nullptr; }
    const LyN::Motion::Modifier* modifier = nullptr;
    size_t index = 0;
};

struct Queries::EntityImplementation final : ::physics::Entity {
    u32 bodyCountGet() const override { return u32(bodies.size()); }
    ::physics::Body* bodyGet(u32 i) override { return i < bodies.size() ? &bodies[i] : nullptr; }

    // [I] No MOTION run: nothing to place
    void resetBodiesToTargets() override {}

    // [I] The effectors aren't simulated (no ragdoll is ever started: the cap is 0, vt+0x10C), nor
    // the contact analysis
    void command(i32, f32) override {}
    bool contactAnalyzeGet() const override { return false; }
    u32 contactStateGet() const override { return 0; }
    void contactNormalGet(Gear::Vec3* out) const override { *out = {}; }
    std::vector<BodyImplementation> bodies;
};

::physics::Joint* Queries::pointToPointCreate(const char*, ::physics::Body* bodyA, ::physics::Body* bodyB,
                                              const Gear::Vec3* anchorA, const Gear::Vec3* anchorB) {
    // 0x643C40 -> 0x72B1E0 (the name only the library's debug name). [I] Between MOTION's bodies
    // only: the stand-ins' (no MOTION run) get none
    auto* motionBodyA = dynamic_cast<LyN::Motion::PhysicsBody*>(bodyA);
    auto* motionBodyB = dynamic_cast<LyN::Motion::PhysicsBody*>(bodyB);
    if (!motionBodyA || !motionBodyB) return nullptr;

    return LyN::Motion::Joint::pointToPoint(*motionBodyA, *motionBodyB, *anchorA, *anchorB).release();
}

void Queries::jointRelease(::physics::Joint* joint) {
    // 0x6445E0 -> 0x72B540: the wrapper's destructor (0x72AC30)
    delete static_cast<LyN::Motion::Joint*>(joint);
}

u32 Queries::ragdollMaxCountGet() const {
    // 0x645530: DAT_00D32700 (the manager's option, 5; the exe's /RagdollMaxCount:n sets it, or 0 without a number:
    // 0x5FEA10, which the host passes to the manager, Host/Tools/Play/PlayerSession.cpp)
    const LyN::Motion::Physics* manager = LyN::Motion::Physics::instance();

    return manager ? manager->ragdollMaxCount : 0;
}

::physics::Entity* Queries::entityGet(MDF* motionHandle) {
    const auto* motion =
        motionHandle ? dynamic_cast<const LyN::Motion::Modifier*>(LyN::Objects::Modifier::from(motionHandle)) : nullptr;
    if (!motion) return nullptr;

    // 0x645300: the modifier's entity (+0x40) when it has made one (MOTION runs)
    if (motion->entity()) return motion->entity();
    std::unique_ptr<EntityImplementation>& standIn = entities_[motion];
    if (!standIn) {
        standIn = std::make_unique<EntityImplementation>();
        standIn->bodies.resize(motion->file().bodies.size());
        for (size_t i = 0; i < standIn->bodies.size(); i++) {
            standIn->bodies[i].modifier = motion;
            standIn->bodies[i].index = i;
        }
    }

    return standIn.get();
}

struct Queries::ResultImplementation final : ::physics::Result {
    bool hasHit() const override { return hit; }
    i32 countGet() const override { return i32(hits.size()); }
    const ::physics::CastHit* hitGet(i32 i) const override {
        return i >= 0 && size_t(i) < hits.size() ? &hits[size_t(i)] : nullptr;
    }

    bool hit = false;
    std::vector<Hit> hits;
};

struct Queries::Cast {
    enum Kind { kRay, kRayBodies, kSphere, kCapsule, kOverlapSphere, kOverlapBox, kOverlapBoxBodies } kind = kRay;
    i32 context = 0;
    ::physics::World* world = nullptr;
    i32 maxHits = 0;
    ResultImplementation* result = nullptr;

    // The library's filter: the params' any-mask and all-mask, flags and ignored MOTION entities
    // (0x733D30)
    u64 mask = 0;
    u64 all = 0;
    u32 flags = 0;
    std::vector<const LyN::MotionLibrary::Entity*> entities;

    // The descriptor as the record pushes copy it (0x87D990 a ray, 0x87DCB0 a sphere, 0x87D810 a
    // capsule): the origin (a sweep's centre), the unit direction and the length; a sweep's
    // radius, a capsule's axis and half length
    Gear::Vec3 origin;
    Gear::Vec3 dir;
    Gear::Vec3 axis;
    f32 length = 0;
    f32 radius = 0;
    f32 halfLength = 0;

    // A box overlap's frame (rows X, Y, Z, T) and half extents, and for the body list (vt+0xB0,
    // 0x732A80) the library bodies behind the wrappers
    Gear::Mat4 frame = Gear::Mat4::identity();
    Gear::Vec3 halfExtents;
    std::vector<LyN::MotionLibrary::Body*> bodies;
};

Queries::Queries() = default;
Queries::~Queries() = default;

::physics::World* Queries::worldGet(i32 index) {
    return index >= 0 && index < kWorldCount ? &worldTags[index] : nullptr;
}

// vt+0x108 (0x643050): one routine, kept whole: its float expressions are written in the exe's order
bool Queries::ballisticVelocityGet(f32 speed, Gear::Vec3 from, Gear::Vec3 to, f32 gravity, Gear::Vec3* out) const {
    // 0x643050, in its order
#pragma clang fp contract(off)
    const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

    // The flight time's quadratic, in the squared time: a t⁴ + b t² + c = 0
    const f32 quadraticA = 0.25f * gravity * gravity;
    const f32 quadraticB = -(to.z - from.z) * gravity - speed * speed;
    const f32 quadraticC = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;  // 0x478EA0
    const f32 discriminant = quadraticB * quadraticB - 4.0f * quadraticA * quadraticC;

    if (!(0.0f < discriminant)) return false;
    const f32 nearRoot = (-quadraticB - std::sqrt(discriminant)) / (2.0f * quadraticA);
    const f32 farRoot = (-quadraticB + std::sqrt(discriminant)) / (2.0f * quadraticA);
    const f32 flightTimeSquared = 0.0f < nearRoot ? nearRoot : farRoot;  // the shorter flight first

    if (!(0.0f < flightTimeSquared)) return false;
    const f32 flightTime = std::sqrt(flightTimeSquared);
    *out = {(to.x - from.x) / (flightTime * speed) * speed, (to.y - from.y) / (flightTime * speed) * speed,
            ((to.z - from.z) - 0.5f * gravity * flightTime * flightTime) / (flightTime * speed) * speed};

    return true;
}

void Queries::worldGravityGet(::physics::World* world, Gear::Vec3* out) {
    // The world's vt+0x2C (0x7312E0 -> 0x877B60): the library world's description's. [I] Without
    // the manager (the tools that don't run MOTION), the engine's (0, 0, −20) (0x877B90)
    LyN::Motion::Physics* manager = LyN::Motion::Physics::instance();
    if (manager && world && u32(world->index) < manager->worldCount()) {
        *out = manager->world(u32(world->index)).library().desc().gravity;
        return;
    }

    *out = {0.0f, 0.0f, kEngineGravityZ};
}

void Queries::worldCollisionsOff(::physics::World* world, ::physics::Entity* entityA, ::physics::Entity* entityB,
                                 bool flag) {
    // The world's vt+0xC (0x730950). [I] Nothing without the manager (no bodies to keep apart)
    LyN::Motion::Physics* manager = LyN::Motion::Physics::instance();
    auto* motionEntityA = dynamic_cast<LyN::Motion::PhysicsEntity*>(entityA);
    auto* motionEntityB = dynamic_cast<LyN::Motion::PhysicsEntity*>(entityB);

    if (!manager || !world || u32(world->index) >= manager->worldCount() || !motionEntityA || !motionEntityB) return;
    manager->world(u32(world->index)).disablePairs(*motionEntityA, *motionEntityB, flag);
}

void Queries::worldBodyCollisionsOff(::physics::World* world, ::physics::Body* bodyA, ::physics::Entity* entityB,
                                     bool flag) {
    // The world's vt+0x10 (0x7308E0). [I] Nothing without the manager
    LyN::Motion::Physics* manager = LyN::Motion::Physics::instance();
    auto* motionBodyA = dynamic_cast<LyN::Motion::PhysicsBody*>(bodyA);
    auto* motionEntityB = dynamic_cast<LyN::Motion::PhysicsEntity*>(entityB);

    if (!manager || !world || u32(world->index) >= manager->worldCount() || !motionBodyA || !motionEntityB) return;
    manager->world(u32(world->index)).disablePairs(*motionBodyA, *motionEntityB, flag);
}

::physics::Result* Queries::castRayEntities(i32 context, ::physics::Entity* const* entities, u32 entityCount,
                                            ::physics::Ray* ray, i32 maxHits, ::physics::QueryParams* params) {
    // vt+0x80 (0x6442F0) -> 0x733560 -> 0x87E910 -> 0x87D990 with the record kind 2: 0x732380 takes the given
    // entities' library bodies, in their order
    auto* result = new ResultImplementation;
    const RayImplementation& rayImplementation = *static_cast<RayImplementation*>(ray);
    Cast cast;

    cast.kind = Cast::kRayBodies;
    cast.context = context;
    cast.origin = rayImplementation.origin;
    cast.dir = rayImplementation.dir;
    cast.length = rayImplementation.length;
    cast.maxHits = maxHits;
    for (u32 i = 0; i < entityCount; i++) {
        auto* entity = dynamic_cast<LyN::Motion::PhysicsEntity*>(entities[i]);
        if (!entity) continue;

        for (size_t body = 0; body < entity->bodyCount(); body++) cast.bodies.push_back(&entity->body(body).library());
    }

    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

::physics::Result* Queries::castRayWorld(i32 context, ::physics::World* world, ::physics::Ray* ray, i32 maxHits,
                                         ::physics::QueryParams* params) {
    // 0x7336A0 -> 0x87E790 -> 0x87D990
    auto* result = new ResultImplementation;
    const RayImplementation& rayImplementation = *static_cast<RayImplementation*>(ray);
    Cast cast;

    cast.kind = Cast::kRay;
    cast.context = context;
    cast.world = world;
    cast.origin = rayImplementation.origin;
    cast.dir = rayImplementation.dir;
    cast.length = rayImplementation.length;
    cast.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

::physics::Result* Queries::castSphereSweepWorld(i32 context, ::physics::World* world, ::physics::SphereSweep* sweep,
                                                 i32 maxHits, ::physics::QueryParams* params) {
    // vt+0x8C -> 0x87E790 -> 0x87DCB0
    auto* result = new ResultImplementation;
    const Sweep& sphereSweep = *static_cast<Sweep*>(sweep);
    Cast cast;

    cast.kind = Cast::kSphere;
    cast.context = context;
    cast.world = world;
    cast.origin = sphereSweep.origin;
    cast.dir = sphereSweep.dir;
    cast.length = sphereSweep.length;
    cast.radius = sphereSweep.radius;
    cast.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

::physics::Sphere* Queries::sphereNew() { return new SphereImplementation; }
void Queries::sphereRelease(::physics::Sphere* sphere) { delete static_cast<SphereImplementation*>(sphere); }

::physics::Result* Queries::overlapSphereWorld(i32 context, ::physics::World* world, ::physics::Sphere* sphere,
                                               i32 maxHits, ::physics::QueryParams* params) {
    // 0x644430 -> 0x733C00 -> 0x881160 / 0x880EA0, run with its context.
    auto* result = new ResultImplementation;
    const SphereImplementation& sphereImplementation = *static_cast<SphereImplementation*>(sphere);
    Cast cast;

    cast.kind = Cast::kOverlapSphere;
    cast.context = context;
    cast.world = world;
    cast.origin = sphereImplementation.centre;
    cast.radius = sphereImplementation.radius;
    cast.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

::physics::Result* Queries::overlapBoxWorld(i32 context, ::physics::World* world, ::physics::Box* box, i32 maxHits,
                                            ::physics::QueryParams* params) {
    // vt+0xB4 (0x732F30) -> 0x881160 -> 0x880AC0, run with its context
    auto* result = new ResultImplementation;
    const BoxImplementation& boxImplementation = *static_cast<BoxImplementation*>(box);
    Cast cast;

    cast.kind = Cast::kOverlapBox;
    cast.context = context;
    cast.world = world;
    cast.frame = boxImplementation.frame;
    cast.halfExtents = boxImplementation.halfExtents;
    cast.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

::physics::Result* Queries::overlapBoxBodies(i32 context, ::physics::Body* const* bodies, u32 bodyCount,
                                             ::physics::Box* box, i32 maxHits, ::physics::QueryParams* params) {
    // vt+0xB0 (0x732DB0) -> 0x8812B0 -> 0x880AC0: 0x732A80 takes each wrapper's library body
    auto* result = new ResultImplementation;
    const BoxImplementation& boxImplementation = *static_cast<BoxImplementation*>(box);
    Cast cast;

    cast.kind = Cast::kOverlapBoxBodies;
    cast.context = context;
    cast.frame = boxImplementation.frame;
    cast.halfExtents = boxImplementation.halfExtents;
    cast.maxHits = maxHits;
    for (u32 i = 0; i < bodyCount; i++) {
        if (auto* wrapper = dynamic_cast<LyN::Motion::PhysicsBody*>(bodies[i]))
            cast.bodies.push_back(&wrapper->library());
    }

    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

::physics::Box* Queries::boxNew() { return new BoxImplementation; }
void Queries::boxRelease(::physics::Box* box) { delete static_cast<BoxImplementation*>(box); }

::physics::Result* Queries::castCapsuleSweepWorld(i32 context, ::physics::World* world, ::physics::CapsuleSweep* sweep,
                                                  i32 maxHits, ::physics::QueryParams* params) {
    // vt+0x94 (0x7331B0) -> 0x87E790 -> 0x87D810
    auto* result = new ResultImplementation;
    const Capsule& capsuleSweep = *static_cast<Capsule*>(sweep);
    Cast cast;

    cast.kind = Cast::kCapsule;
    cast.context = context;
    cast.world = world;
    cast.origin = capsuleSweep.centre;
    cast.axis = capsuleSweep.axis;
    cast.halfLength = capsuleSweep.halfLength;
    cast.radius = capsuleSweep.radius;
    cast.dir = capsuleSweep.direction;
    cast.length = capsuleSweep.length;
    cast.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), cast.mask, cast.all, cast.flags, cast.entities);
    cast.result = result;
    queued_.push_back(std::move(cast));

    return result;
}

OBJ* Queries::levelObjectOf(const LyN::Motion::Modifier& modifier) {
    if (!objects_) return nullptr;
    const u32 key = modifier.objectKey();

    // A level object the world runs (one with a gamecode instance), else a stand-in of it
    for (const auto& object : objects_->all()) {
        if (object->level && !object->destroyed && object->key() == key) return object.get();
    }

    std::unique_ptr<LyN::Objects::GameObject>& standIn = levelObjectsByKey_[key];
    if (!standIn) {
        standIn = std::make_unique<LyN::Objects::GameObject>(*objects_, key, false);
        standIn->matrix = modifier.objectMatrix();
        standIn->initMatrix = standIn->matrix;
    }

    return standIn.get();
}

void Queries::libraryCast(const Cast& queuedCast) {
    // The library's cast (0x87E790, run by the context: MotionLibrary/Queries/WorldQuery.h) against the
    // world's bodies, the params' filter, at most maxHits hits (casts nearest first, overlaps
    // in discovery order); each library hit into
    // the engine's (0x7348A0): its entity (+4), body wrapper (+8), shape wrapper (+0xC), entry
    // (+0x10), triangle (+0x14), position, normal and distance
    LyN::Motion::Physics* manager = LyN::Motion::Physics::instance();
    const bool bodyList = queuedCast.kind == Cast::kOverlapBoxBodies || queuedCast.kind == Cast::kRayBodies;
    if (!manager || (!bodyList && (!queuedCast.world || u32(queuedCast.world->index) >= manager->worldCount()))) return;
    const LyN::MotionLibrary::World& world = manager->world(bodyList ? 0u : u32(queuedCast.world->index)).library();
    LyN::MotionLibrary::QueryFilter filter;

    filter.any = queuedCast.mask;
    filter.all = queuedCast.all;
    filter.ignored = queuedCast.entities;
    filter.flags = queuedCast.flags;
    const u32 maxHits = u32(std::max(0, queuedCast.maxHits));
    LyN::MotionLibrary::QueryResult libraryResult;

    if (queuedCast.kind == Cast::kRay) {
        libraryResult = LyN::MotionLibrary::castRayWorld(world, queuedCast.origin, queuedCast.dir, queuedCast.length,
                                                         maxHits, filter);
    } else if (queuedCast.kind == Cast::kRayBodies) {
        libraryResult = LyN::MotionLibrary::castRayEntityBodies(queuedCast.bodies, queuedCast.origin, queuedCast.dir,
                                                                queuedCast.length, maxHits, filter);
    } else if (queuedCast.kind == Cast::kSphere) {
        libraryResult = LyN::MotionLibrary::castSphereWorld(
            world,
            LyN::MotionLibrary::sphereDescriptor(queuedCast.origin, queuedCast.radius, queuedCast.dir,
                                                 queuedCast.length),
            maxHits, filter);
    } else if (queuedCast.kind == Cast::kOverlapSphere) {
        libraryResult =
            LyN::MotionLibrary::overlapSphereWorld(world, queuedCast.origin, queuedCast.radius, maxHits, filter);
    } else if (queuedCast.kind == Cast::kOverlapBox) {
        libraryResult = LyN::MotionLibrary::overlapBoxWorld(
            world, LyN::MotionLibrary::Transform::fromMat4(queuedCast.frame), queuedCast.halfExtents, maxHits, filter);
    } else if (queuedCast.kind == Cast::kOverlapBoxBodies) {
        libraryResult = LyN::MotionLibrary::overlapBoxBodies(queuedCast.bodies,
                                                             LyN::MotionLibrary::Transform::fromMat4(queuedCast.frame),
                                                             queuedCast.halfExtents, maxHits, filter);
    } else {
        libraryResult = LyN::MotionLibrary::castCapsuleWorld(
            world,
            LyN::MotionLibrary::capsuleDescriptor(queuedCast.origin, queuedCast.axis, queuedCast.halfLength,
                                                  queuedCast.radius, queuedCast.dir, queuedCast.length),
            maxHits, filter);
    }

    queuedCast.result->hit = libraryResult.hit;
    for (const LyN::MotionLibrary::QueryHit& libraryHit : libraryResult.hits) {
        auto* body = static_cast<LyN::Motion::PhysicsBody*>(libraryHit.body->userData);
        Hit hit;
        hit.position = libraryHit.position;
        hit.normal = libraryHit.normal;
        hit.distance = libraryHit.distance;
        if (body) libraryHitSet(hit, *body, libraryHit.entry, libraryHit.subIndex);
        queuedCast.result->hits.push_back(hit);
    }
}

void Queries::libraryHitSet(Hit& hit, LyN::Motion::PhysicsBody& body, u32 entry, u32 triangle) {
    hit.body = &body;
    hit.entry = entry;

    // hit vt+0xC (0x7347D0 -> 0x645540) and vt+0x10 (0x7346F0 -> 0x645210)
    hit.material = LyN::Motion::hitSurface(body, entry, triangle);
    hit.gameMaterial = LyN::Motion::hitGameMaterial(body, entry, triangle);

    // vt+0x14 (0x734760): the entity's MTN modifier's object (+0x20); a level MOTION component the
    // engine's world doesn't run has none [I]: the level object the world runs, else a stand-in of
    // it (docs/deviations.md T22)
    const LyN::Motion::Modifier* modifier = body.entity().owner;
    if (modifier && modifier->owner())
        hit.object = const_cast<LyN::Objects::GameObject*>(modifier->owner());
    else if (modifier)
        hit.object = levelObjectOf(*modifier);
    else
        hit.object = nullptr;

    // The entity's vt+0xC (0x72DE40 -> 0x7510C0): its modifier's rank among its object's MTNs; the
    // body wrapper's vt+8 (0x725990): its index in its entity
    u8 rank = 0;
    if (modifier && modifier->owner()) {
        for (size_t i = 0; i < modifier->owner()->modifierCount(LyN::Motion::kComponent); i++) {
            if (modifier->owner()->modifier(LyN::Motion::kComponent, i) == modifier) rank = u8(i);
        }
    }

    hit.kind = rank;
    hit.part = u8(body.index());
}

void Queries::queriesRun(i32 context) {
    // vt+0xFC (0x8D2760): the context's queued casts, in the order they were queued
    for (const Cast& queuedCast : queued_) {
        if (queuedCast.context == context &&
            (queuedCast.world || queuedCast.kind == Cast::kOverlapBoxBodies || queuedCast.kind == Cast::kRayBodies) &&
            queuedCast.maxHits >= 0)
            libraryCast(queuedCast);
    }

    std::erase_if(queued_, [&](const Cast& queuedCast) { return queuedCast.context == context; });
}

void Queries::resultRelease(::physics::Result* result) {
    std::erase_if(queued_, [&](const Cast& queuedCast) { return queuedCast.result == result; });
    delete static_cast<ResultImplementation*>(result);
}

::physics::Ray* Queries::rayNew() { return new RayImplementation; }
void Queries::rayRelease(::physics::Ray* ray) { delete static_cast<RayImplementation*>(ray); }
::physics::SphereSweep* Queries::sphereSweepNew() { return new Sweep; }
void Queries::sphereSweepRelease(::physics::SphereSweep* sweep) { delete static_cast<Sweep*>(sweep); }
::physics::CapsuleSweep* Queries::capsuleSweepNew() { return new Capsule; }
void Queries::capsuleSweepRelease(::physics::CapsuleSweep* sweep) { delete static_cast<Capsule*>(sweep); }
::physics::QueryParams* Queries::queryParamsNew() { return new Params; }
void Queries::queryParamsRelease(::physics::QueryParams* params) { delete static_cast<Params*>(params); }

}  // namespace LyN::Physics
