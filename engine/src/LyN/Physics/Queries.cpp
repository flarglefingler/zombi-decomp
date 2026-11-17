#include "Physics/Queries.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/DebugSwitches.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/WorldQuery.h"
#include "Motion/HitSurface.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Math/matrix.h"
#include "Math/Trmatrix.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"

// Queries (source): physics.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Queries.cpp                        physics
//   CapsuleCast.cpp                    (no class of its own)

namespace LyN::Physics {}  // namespace LyN::Physics

// The worlds are tags: the MOTION manager's worlds by index.
struct physics::World {
    i32 index = 0;
};

namespace LyN::Physics {

namespace {
::physics::World g_worlds[2] = {{0}, {1}};  // "Physics Main World", "Physics Zde World"
}

struct Queries::RayImplementation final : ::physics::Ray {
    void set(const Gear::Vec3* o, const Gear::Vec3* d) override {
        // 0x645E00: the origin, the length (+0x1C: SQRTSS of 0x478EA0's (x² + y²) + z²) and the
        // unit direction (+0x10: the delta times 1 / the length)
#pragma clang fp contract(off)
        origin = *o;
        delta = *d;
        length = std::sqrt((d->x * d->x + d->y * d->y) + d->z * d->z);
        const f32 inv = 1.0f / length;
        dir = {d->x * inv, d->y * inv, d->z * inv};
    }

    // vt+0x10 (0x733FF0): the descriptor the cast copies (+0x24 the origin, +0x30 the direction,
    // +0x3C the length): the same values here
    void commit() override {}
    f32 lengthGet() const override { return length; }
    Gear::Vec3 origin, delta, dir;
    f32 length = 0;
};

struct Queries::Sweep final : ::physics::SphereSweep {
    void set(f32 r, const Gear::Vec3* o, const Gear::Vec3* d) override {
        // 0x645F20: the radius (+4), the centre (+8), the length (+0x20: SQRTSS of 0x478EA0's
        // (x² + y²) + z²) and the unit direction (+0x14: the delta times 1 / the length)
#pragma clang fp contract(off)
        radius = r;
        origin = *o;
        length = std::sqrt((d->x * d->x + d->y * d->y) + d->z * d->z);
        const f32 inv = 1.0f / length;
        dir = {d->x * inv, d->y * inv, d->z * inv};
    }

    // vt+0x10: the descriptor 0x87DCB0 copies (the same values here)
    void commit() override {}
    f32 radius = 0, length = 0;
    Gear::Vec3 origin, dir;
};

struct Queries::SphereImplementation final : ::physics::Sphere {
    void set(const Gear::Vec3* c, f32 r) override {
        centre = *c;
        radius = r;
    }

    void commit() override {}  // 0x7340A0: descriptor copies the same centre/radius
    Gear::Vec3 centre;
    f32 radius = 0;
};

struct Queries::BoxImplementation final : ::physics::Box {
    void set(const Gear::Mat4* m, const Gear::Vec3* h) override {
        // 0x645BE0: the matrix copied whole (0x476350) and the half extents (+0x44)
        frame = *m;
        halfExtents = *h;
    }

    // vt+0xC (0x733EC0): the descriptor's matrix without its w lanes (0x79FA10) and half extents
    void commit() override {}
    Gear::Mat4 frame = Gear::Mat4::identity();  // 0x6477B0: the identity and zero half extents
    Gear::Vec3 halfExtents;
};

struct Queries::Capsule final : ::physics::CapsuleSweep {
    void set(const Gear::Vec3* a, f32 r, f32 h, const Gear::Vec3* c, const Gear::Vec3* d, f32 l) override {
        axis = *a;
        radius = r;
        halfLength = h;
        centre = *c;
        direction = *d;
        length = l;
    }

    void commit() override {}
    Gear::Vec3 axis, centre, direction;
    f32 radius = 0, halfLength = 0, length = 0;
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
        const LyN::Objects::GameObject& o = *LyN::Objects::GameObject::from(object);
        for (size_t i = 0; i < o.modifierCount(LyN::Motion::kComponent); i++)
            if (const auto* m = dynamic_cast<const LyN::Motion::Modifier*>(o.modifier(LyN::Motion::kComponent, i)))
                if (LyN::Motion::PhysicsEntity* e = m->entity()) entities.push_back(&e->library());
    }

    void queryMaskSet(u32 low, u32 high) override { mask = u64(low) | (u64(high) << 32); }
    void queryAllMaskSet(u32 low, u32 high) override { all = u64(low) | (u64(high) << 32); }
    void reset() override {
        // 0x647690
        flags = 0;
        mask = LyN::Motion::kDefaultQueryMask;
        all = 0;
        ignored.clear();
        ignoredObjects.clear();
        entities.clear();
    }

    void queryFlagsAdd(u32 f) override { flags |= f; }
    std::vector<u32> ignored;
    std::vector<const OBJ*> ignoredObjects;
    std::vector<const LyN::MotionLibrary::Entity*> entities;
    u32 flags = 0;                         // +0x08
    u64 mask = LyN::Motion::kDefaultQueryMask;  // +0x10 (0x6400A0)
    u64 all = 0;                           // +0x18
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

    // The hit's body wrapper (+8): its vt+0xC (0x726450) and vt+0x100 (0x7261E0)
    bool bodyStaticGet() const override { return body && body->isStatic(); }
    bool bodyKeyframedGet() const override { return body && body->keyframed(); }
    ::physics::Body* bodyGet() const override { return body; }
    LyN::Motion::PhysicsBody* body = nullptr;
    u32 material = 0;
    u32 gameMaterial = 0;
    OBJ* object = nullptr;
    u8 kind = 0, part = 0;
};

// [I] MOTION isn't simulated (T37): a run-time object's MOTION component answers with its bodies
// as the capsule sweep sees them: a bone-linked body at its bone, the others at the object; their
// collision has nothing to switch.
struct Queries::BodyImplementation final : ::physics::Body {
    // [I] Static when the .mtn body is (nothing simulated)
    bool staticIs() const override { return modifier->file().bodies[index].type == LyN::Motion::Body::kStatic; }
    void collisionSet(bool) override {}
    void queryFlagsSet(u64) override {} // Query-only fallback has no library shapes.
    void positionGet(Gear::Vec3* out) const override {
        const LyN::Objects::GameObject* o = modifier->owner();
        if (!o) {
            *out = {};
            return;
        }

        const Gear::Mat4& m = o->matrix;
        *out = {m.m[12], m.m[13], m.m[14]};
        const LyN::Motion::Body& b = modifier->file().bodies[index];
        auto* skeleton = static_cast<LyN::Skeleton::Modifier*>(o->modifier(LyN::Skeleton::kComponent, 0));
        if (b.linkedEntityType != 1 || !skeleton || skeleton->skeleton().find(b.boneChannel) < 0) return;
        const Gear::Mat4 w = LyN::Math::mul(skeleton->bone(b.boneChannel), m);
        *out = {w.m[12], w.m[13], w.m[14]};
    }

    void localCenterOfMassGet(Gear::Vec3* out) const override {
        // [I] T204/T37: legacy no-MOTION wrapper uses the stored local COM.
        *out = staticIs() ? Gear::Vec3{} : modifier->file().bodies[index].localCenterOfMass;
    }

    void worldCenterOfMassGet(Gear::Vec3* out) const override { positionGet(out); }  // existing no-MOTION T37

    // [I] A bone-linked body's frame is its bone's (the .mtn's bodies' own frames aren't read), the
    // others' the object's
    void matrixGet(Gear::Mat4* out) const override {
        const LyN::Objects::GameObject* o = modifier->owner();
        if (!o) {
            *out = Gear::Mat4::identity();
            return;
        }

        *out = o->matrix;
        const LyN::Motion::Body& b = modifier->file().bodies[index];
        auto* skeleton = static_cast<LyN::Skeleton::Modifier*>(o->modifier(LyN::Skeleton::kComponent, 0));
        if (b.linkedEntityType != 1 || !skeleton || skeleton->skeleton().find(b.boneChannel) < 0) return;
        *out = LyN::Math::mul(skeleton->bone(b.boneChannel), o->matrix);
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
    u32 moveModeGet() const override { return 1; }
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

::physics::Joint* Queries::pointToPointCreate(const char*, ::physics::Body* a, ::physics::Body* b,
                                              const Gear::Vec3* anchorA, const Gear::Vec3* anchorB) {
    // 0x643C40 -> 0x72B1E0 (the name only the library's debug name). [I] Between MOTION's bodies
    // only: the stand-ins' (no MOTION run) get none
    auto* x = dynamic_cast<LyN::Motion::PhysicsBody*>(a);
    auto* y = dynamic_cast<LyN::Motion::PhysicsBody*>(b);
    if (!x || !y) return nullptr;

    return LyN::Motion::Joint::pointToPoint(*x, *y, *anchorA, *anchorB).release();
}

void Queries::jointRelease(::physics::Joint* joint) {
    // 0x6445E0 -> 0x72B540: the wrapper's destructor (0x72AC30)
    delete static_cast<LyN::Motion::Joint*>(joint);
}

u32 Queries::ragdollMaxCountGet() const {
    // 0x645530: DAT_00D32700 (the manager's option, 5; the exe's /RagdollMaxCount:n sets it, or 0 without
    // a number: 0x5FEA10; ZD_EXE_FLAGS="/RagdollMaxCount:n")
    if (const i32 flag = Gear::debugExeFlag("ragdollmaxcount"); flag != -2) return flag >= 0 ? u32(flag) : 0;
    const LyN::Motion::Physics* p = LyN::Motion::Physics::instance();

    return p ? p->ragdollMaxCount : 0;
}

::physics::Entity* Queries::entityGet(MDF* m) {
    const auto* motion = m ? dynamic_cast<const LyN::Motion::Modifier*>(LyN::Objects::Modifier::from(m)) : nullptr;
    if (!motion) return nullptr;

    // 0x645300: the modifier's entity (+0x40) when it has made one (MOTION runs)
    if (motion->entity()) return motion->entity();
    std::unique_ptr<EntityImplementation>& e = entities_[motion];
    if (!e) {
        e = std::make_unique<EntityImplementation>();
        e->bodies.resize(motion->file().bodies.size());
        for (size_t i = 0; i < e->bodies.size(); i++) {
            e->bodies[i].modifier = motion;
            e->bodies[i].index = i;
        }
    }

    return e.get();
}

struct Queries::ResultImplementation final : ::physics::Result {
    bool hasHit() const override { return hit; }
    i32 countGet() const override { return i32(hits.size()); }
    bool hit = false;
    const ::physics::CastHit* hitGet(i32 i) const override {
        return i >= 0 && size_t(i) < hits.size() ? &hits[size_t(i)] : nullptr;
    }

    std::vector<Hit> hits;
};

struct Queries::Cast {
    enum Kind { kRay, kSphere, kCapsule, kOverlapSphere, kOverlapBox, kOverlapBoxBodies } kind = kRay;
    i32 context = 0;
    ::physics::World* world = nullptr;
    i32 maxHits = 0;
    ResultImplementation* result = nullptr;

    // The library's filter: the params' any-mask and all-mask, flags and ignored MOTION entities
    // (0x733D30)
    u64 mask = 0, all = 0;
    u32 flags = 0;
    std::vector<const LyN::MotionLibrary::Entity*> entities;

    // The descriptor as the record pushes copy it (0x87D990 a ray, 0x87DCB0 a sphere, 0x87D810 a
    // capsule): the origin (a sweep's centre), the unit direction and the length; a sweep's
    // radius, a capsule's axis and half length
    Gear::Vec3 origin, dir, axis;
    f32 length = 0, radius = 0, halfLength = 0;

    // A box overlap's frame (rows X, Y, Z, T) and half extents, and for the body list (vt+0xB0,
    // 0x732A80) the library bodies behind the wrappers
    Gear::Mat4 frame = Gear::Mat4::identity();
    Gear::Vec3 halfExtents;
    std::vector<LyN::MotionLibrary::Body*> bodies;
};

Queries::Queries() = default;
Queries::~Queries() = default;

::physics::World* Queries::worldGet(i32 index) { return index >= 0 && index < 2 ? &g_worlds[index] : nullptr; }

bool Queries::ballisticVelocityGet(f32 v, Gear::Vec3 from, Gear::Vec3 to, f32 g, Gear::Vec3* out) const {
    // 0x643050, in its order
#pragma clang fp contract(off)
    const Gear::Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    const f32 a = 0.25f * g * g;
    const f32 b = -(to.z - from.z) * g - v * v;
    const f32 c = d.x * d.x + d.y * d.y + d.z * d.z;  // 0x478EA0
    const f32 disc = b * b - 4.0f * a * c;

    if (!(0.0f < disc)) return false;
    const f32 t1 = (-b - std::sqrt(disc)) / (2.0f * a);
    const f32 t2 = (-b + std::sqrt(disc)) / (2.0f * a);
    const f32 tt = 0.0f < t1 ? t1 : t2;  // the shorter flight first

    if (!(0.0f < tt)) return false;
    const f32 t = std::sqrt(tt);
    *out = {(to.x - from.x) / (t * v) * v, (to.y - from.y) / (t * v) * v,
            ((to.z - from.z) - 0.5f * g * t * t) / (t * v) * v};

    return true;
}

void Queries::worldGravityGet(::physics::World* world, Gear::Vec3* out) {
    // The world's vt+0x2C (0x7312E0 -> 0x877B60): the library world's description's. [I] Without
    // the manager (the tools that don't run MOTION), the engine's (0, 0, −20) (0x877B90)
    LyN::Motion::Physics* p = LyN::Motion::Physics::instance();
    if (p && world && u32(world->index) < p->worldCount()) {
        *out = p->world(u32(world->index)).library().desc().gravity;
        return;
    }

    *out = {0.0f, 0.0f, -20.0f};
}

void Queries::worldCollisionsOff(::physics::World* world, ::physics::Entity* a, ::physics::Entity* b, bool flag) {
    // The world's vt+0xC (0x730950). [I] Nothing without the manager (no bodies to keep apart)
    LyN::Motion::Physics* p = LyN::Motion::Physics::instance();
    auto* ea = dynamic_cast<LyN::Motion::PhysicsEntity*>(a);
    auto* eb = dynamic_cast<LyN::Motion::PhysicsEntity*>(b);

    if (!p || !world || u32(world->index) >= p->worldCount() || !ea || !eb) return;
    p->world(u32(world->index)).disablePairs(*ea, *eb, flag);
}

void Queries::worldBodyCollisionsOff(::physics::World* world, ::physics::Body* a, ::physics::Entity* b, bool flag) {
    // The world's vt+0x10 (0x7308E0). [I] Nothing without the manager
    LyN::Motion::Physics* p = LyN::Motion::Physics::instance();
    auto* ba = dynamic_cast<LyN::Motion::PhysicsBody*>(a);
    auto* eb = dynamic_cast<LyN::Motion::PhysicsEntity*>(b);

    if (!p || !world || u32(world->index) >= p->worldCount() || !ba || !eb) return;
    p->world(u32(world->index)).disablePairs(*ba, *eb, flag);
}

namespace {

// The params' library filter (0x733D30 at the params' +0x48), or 0xD42790's without params (any
// −1: 0x733560, 0x7336A0)
template <class P>
void filterOf(const P* p, u64& mask, u64& all, u32& flags, std::vector<const LyN::MotionLibrary::Entity*>& entities) {
    mask = p ? p->mask : ~0ull;
    all = p ? p->all : 0ull;
    flags = p ? p->flags : 0u;
    if (p) entities = p->entities;
}

}  // namespace

::physics::Result* Queries::castRayWorld(i32 context, ::physics::World* world, ::physics::Ray* ray, i32 maxHits,
                                         ::physics::QueryParams* params) {
    // 0x7336A0 -> 0x87E790 -> 0x87D990
    auto* result = new ResultImplementation;
    const RayImplementation& r = *static_cast<RayImplementation*>(ray);
    Cast c;

    c.kind = Cast::kRay;
    c.context = context;
    c.world = world;
    c.origin = r.origin;
    c.dir = r.dir;
    c.length = r.length;
    c.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

::physics::Result* Queries::castSphereSweepWorld(i32 context, ::physics::World* world, ::physics::SphereSweep* sweep,
                                                 i32 maxHits, ::physics::QueryParams* params) {
    // vt+0x8C -> 0x87E790 -> 0x87DCB0
    auto* result = new ResultImplementation;
    const Sweep& s = *static_cast<Sweep*>(sweep);
    Cast c;

    c.kind = Cast::kSphere;
    c.context = context;
    c.world = world;
    c.origin = s.origin;
    c.dir = s.dir;
    c.length = s.length;
    c.radius = s.radius;
    c.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

::physics::Sphere* Queries::sphereNew() { return new SphereImplementation; }
void Queries::sphereRelease(::physics::Sphere* sphere) { delete static_cast<SphereImplementation*>(sphere); }

::physics::Result* Queries::overlapSphereWorld(i32 context, ::physics::World* world, ::physics::Sphere* sphere,
                                               i32 maxHits, ::physics::QueryParams* params) {
    // 0x644430 -> 0x733C00 -> 0x881160 / 0x880EA0, run with its context.
    auto* result = new ResultImplementation;
    const SphereImplementation& s = *static_cast<SphereImplementation*>(sphere);
    Cast c;

    c.kind = Cast::kOverlapSphere;
    c.context = context;
    c.world = world;
    c.origin = s.centre;
    c.radius = s.radius;
    c.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

::physics::Result* Queries::overlapBoxWorld(i32 context, ::physics::World* world, ::physics::Box* box, i32 maxHits,
                                            ::physics::QueryParams* params) {
    // vt+0xB4 (0x732F30) -> 0x881160 -> 0x880AC0, run with its context
    auto* result = new ResultImplementation;
    const BoxImplementation& b = *static_cast<BoxImplementation*>(box);
    Cast c;

    c.kind = Cast::kOverlapBox;
    c.context = context;
    c.world = world;
    c.frame = b.frame;
    c.halfExtents = b.halfExtents;
    c.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

::physics::Result* Queries::overlapBoxBodies(i32 context, ::physics::Body* const* bodies, u32 bodyCount,
                                             ::physics::Box* box, i32 maxHits, ::physics::QueryParams* params) {
    // vt+0xB0 (0x732DB0) -> 0x8812B0 -> 0x880AC0: 0x732A80 takes each wrapper's library body
    auto* result = new ResultImplementation;
    const BoxImplementation& b = *static_cast<BoxImplementation*>(box);
    Cast c;

    c.kind = Cast::kOverlapBoxBodies;
    c.context = context;
    c.frame = b.frame;
    c.halfExtents = b.halfExtents;
    c.maxHits = maxHits;
    for (u32 i = 0; i < bodyCount; i++)
        if (auto* wrapper = dynamic_cast<LyN::Motion::PhysicsBody*>(bodies[i])) c.bodies.push_back(&wrapper->library());
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

::physics::Box* Queries::boxNew() { return new BoxImplementation; }
void Queries::boxRelease(::physics::Box* box) { delete static_cast<BoxImplementation*>(box); }

::physics::Result* Queries::castCapsuleSweepWorld(i32 context, ::physics::World* world, ::physics::CapsuleSweep* sweep,
                                                  i32 maxHits, ::physics::QueryParams* params) {
    // vt+0x94 (0x7331B0) -> 0x87E790 -> 0x87D810
    auto* result = new ResultImplementation;
    const Capsule& s = *static_cast<Capsule*>(sweep);
    Cast c;

    c.kind = Cast::kCapsule;
    c.context = context;
    c.world = world;
    c.origin = s.centre;
    c.axis = s.axis;
    c.halfLength = s.halfLength;
    c.radius = s.radius;
    c.dir = s.direction;
    c.length = s.length;
    c.maxHits = maxHits;
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

OBJ* Queries::levelObjectOf(const LyN::Motion::Modifier& m) {
    if (!objects_) return nullptr;
    const u32 key = m.objectKey();

    // A level object the world runs (one with a gamecode instance), else a stand-in of it
    for (const auto& up : objects_->all())
        if (up->level && !up->destroyed && up->key() == key) return up.get();
    std::unique_ptr<LyN::Objects::GameObject>& o = levelObjectsByKey_[key];
    if (!o) {
        o = std::make_unique<LyN::Objects::GameObject>(*objects_, key, false);
        o->matrix = m.objectMatrix();
        o->initMatrix = o->matrix;
    }

    return o.get();
}

void Queries::libraryCast(const Cast& c) {
    // The library's cast (0x87E790, run by the context: MotionLibrary/Queries/WorldQuery.h) against the
    // world's bodies, the params' filter, at most maxHits hits (casts nearest first, overlaps
    // in discovery order); each library hit into
    // the engine's (0x7348A0): its entity (+4), body wrapper (+8), shape wrapper (+0xC), entry
    // (+0x10), triangle (+0x14), position, normal and distance
    LyN::Motion::Physics* p = LyN::Motion::Physics::instance();
    const bool bodyList = c.kind == Cast::kOverlapBoxBodies;
    if (!p || (!bodyList && (!c.world || u32(c.world->index) >= p->worldCount()))) return;
    const LyN::MotionLibrary::World& world = p->world(bodyList ? 0u : u32(c.world->index)).library();
    LyN::MotionLibrary::QueryFilter f;
    f.any = c.mask;
    f.all = c.all;
    f.ignored = c.entities;
    f.flags = c.flags;
    const u32 maxHits = u32(std::max(0, c.maxHits));
    LyN::MotionLibrary::QueryResult r;

    if (c.kind == Cast::kRay)
        r = LyN::MotionLibrary::castRayWorld(world, c.origin, c.dir, c.length, maxHits, f);
    else if (c.kind == Cast::kSphere)
        r = LyN::MotionLibrary::castSphereWorld(
            world, LyN::MotionLibrary::sphereDescriptor(c.origin, c.radius, c.dir, c.length), maxHits, f);
    else if (c.kind == Cast::kOverlapSphere)
        r = LyN::MotionLibrary::overlapSphereWorld(world, c.origin, c.radius, maxHits, f);
    else if (c.kind == Cast::kOverlapBox)
        r = LyN::MotionLibrary::overlapBoxWorld(world, LyN::MotionLibrary::Transform::fromMat4(c.frame), c.halfExtents,
                                                maxHits, f);
    else if (c.kind == Cast::kOverlapBoxBodies)
        r = LyN::MotionLibrary::overlapBoxBodies(c.bodies, LyN::MotionLibrary::Transform::fromMat4(c.frame),
                                                 c.halfExtents, maxHits, f);
    else
        r = LyN::MotionLibrary::castCapsuleWorld(
            world, LyN::MotionLibrary::capsuleDescriptor(c.origin, c.axis, c.halfLength, c.radius, c.dir, c.length),
            maxHits, f);
    c.result->hit = r.hit;
    for (const LyN::MotionLibrary::QueryHit& q : r.hits) {
        auto* body = static_cast<LyN::Motion::PhysicsBody*>(q.body->userData);
        Hit h;
        h.position = q.position;
        h.normal = q.normal;
        h.distance = q.distance;
        if (body) libraryHitSet(h, *body, q.entry, q.subIndex);
        c.result->hits.push_back(h);
    }
}

void Queries::libraryHitSet(Hit& h, LyN::Motion::PhysicsBody& body, u32 entry, u32 triangle) {
    h.body = &body;

    // hit vt+0xC (0x7347D0 -> 0x645540) and vt+0x10 (0x7346F0 -> 0x645210)
    h.material = LyN::Motion::hitSurface(body, entry, triangle);
    h.gameMaterial = LyN::Motion::hitGameMaterial(body, entry, triangle);

    // vt+0x14 (0x734760): the entity's MTN modifier's object (+0x20); a level MOTION component the
    // engine's world doesn't run has none [I]: the level object the world runs, else a stand-in of
    // it (docs/deviations.md T22)
    const LyN::Motion::Modifier* m = body.entity().owner;
    h.object = m && m->owner() ? const_cast<LyN::Objects::GameObject*>(m->owner()) : (m ? levelObjectOf(*m) : nullptr);

    // The entity's vt+0xC (0x72DE40 -> 0x7510C0): its modifier's rank among its object's MTNs; the
    // body wrapper's vt+8 (0x725990): its index in its entity
    u8 rank = 0;
    if (m && m->owner())
        for (size_t i = 0; i < m->owner()->modifierCount(LyN::Motion::kComponent); i++)
            if (m->owner()->modifier(LyN::Motion::kComponent, i) == m) rank = u8(i);
    h.kind = rank;
    h.part = u8(body.index());
}

void Queries::queriesRun(i32 context) {
    // vt+0xFC (0x8D2760): the context's queued casts, in the order they were queued
    for (const Cast& c : queued_)
        if (c.context == context && (c.world || c.kind == Cast::kOverlapBoxBodies) && c.maxHits >= 0) libraryCast(c);
    std::erase_if(queued_, [&](const Cast& c) { return c.context == context; });
}

void Queries::resultRelease(::physics::Result* result) {
    std::erase_if(queued_, [&](const Cast& c) { return c.result == result; });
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

namespace LyN::Physics {

namespace {

f32 clamp01(f32 v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

f32 lengthOf(Gear::Vec3 v) { return std::sqrt(Gear::dot(v, v)); }

}  // namespace

f32 segmentSegment(Gear::Vec3 p0, Gear::Vec3 p1, Gear::Vec3 q0, Gear::Vec3 q1, Gear::Vec3& cp, Gear::Vec3& cq) {
    const Gear::Vec3 d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
    const f32 a = Gear::dot(d1, d1), e = Gear::dot(d2, d2), f = Gear::dot(d2, r);
    f32 s = 0.0f, t = 0.0f;
    const f32 eps = 1e-12f;

    if (a <= eps && e <= eps) {
        s = t = 0.0f;
    } else if (a <= eps) {
        s = 0.0f;
        t = clamp01(f / e);
    } else {
        const f32 c = Gear::dot(d1, r);
        if (e <= eps) {
            t = 0.0f;
            s = clamp01(-c / a);
        } else {
            const f32 b = Gear::dot(d1, d2);
            const f32 denom = a * e - b * b;
            s = denom != 0.0f ? clamp01((b * f - c * e) / denom) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = clamp01(-c / a);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = clamp01((b - c) / a);
            }
        }
    }

    cp = p0 + d1 * s;
    cq = q0 + d2 * t;
    return lengthOf(cp - cq);
}

bool raySegment(Gear::Vec3 origin, Gear::Vec3 delta, Gear::Vec3 q0, Gear::Vec3 q1, f32 reach, CapsuleContact& out) {
    auto contact = [&](f32 t) {
        out.time = t;
        out.onCapsule = origin + delta * t;
        Gear::Vec3 cp;
        segmentSegment(out.onCapsule, out.onCapsule, q0, q1, cp, out.onTarget);

        return true;
    };

    // A ray that starts inside the shape doesn't hit it (the library's rays against a sphere, box
    // or hull, docs/formats/motion_library.md 9.3; [I] its ray–capsule isn't decoded: the same)
    Gear::Vec3 cp, cq;
    if (segmentSegment(origin, origin, q0, q1, cp, cq) < reach) return false;
    const f32 r2 = reach * reach, nn = Gear::dot(delta, delta);
    if (nn <= 0.0f) return false;
    f32 best = 2.0f;

    // The cylinder round q0q1, where the crossing projects inside the segment
    const Gear::Vec3 d = q1 - q0, m = origin - q0;
    const f32 dd = Gear::dot(d, d);
    if (0.0f < dd) {
        const f32 md = Gear::dot(m, d), nd = Gear::dot(delta, d), mn = Gear::dot(m, delta);
        const f32 a = dd * nn - nd * nd, b = dd * mn - nd * md, c = dd * (Gear::dot(m, m) - r2) - md * md;
        if (0.0f < a) {
            const f32 disc = b * b - a * c;
            if (0.0f <= disc) {
                const f32 t = (-b - std::sqrt(disc)) / a;
                const f32 s = md + t * nd;
                if (0.0f <= t && t <= 1.0f && 0.0f <= s && s <= dd) best = t;
            }
        }
    }

    // The end spheres
    for (const Gear::Vec3& centre : {q0, q1}) {
        const Gear::Vec3 k = origin - centre;
        const f32 b = Gear::dot(k, delta), c = Gear::dot(k, k) - r2;
        const f32 disc = b * b - nn * c;

        if (disc < 0.0f) continue;
        const f32 t = (-b - std::sqrt(disc)) / nn;
        if (0.0f <= t && t <= 1.0f && t < best) best = t;
    }

    if (1.0f < best) return false;
    return contact(best);
}

}  // namespace LyN::Physics
