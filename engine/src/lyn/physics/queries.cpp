#include "physics/queries.h"

#include <algorithm>
#include <cmath>

#include "gear/debug_switches.h"
#include "mot/body.h"
#include "mot/queries/world_query.h"
#include "motion/collision_group.h"
#include "motion/hit_surface.h"
#include "motion/joint.h"
#include "motion/mtn/modifier.h"
#include "motion/physics.h"
#include "motion/physics_body.h"
#include "motion/physics_entity.h"
#include "motion/physics_shape.h"
#include "motion/physics_world.h"
#include "mth/matrix.h"
#include "mth/trmatrix.h"
#include "obj/game_object.h"
#include "skl/modifier.h"
#include "wor/objects.h"

// The worlds are tags: the MOTION manager's worlds by index.
struct physics::zd_World {
    i32 index = 0;
};

namespace physics {

namespace {
zd_World g_worlds[2] = {{0}, {1}};  // "Physics Main World", "Physics Zde World"
}

struct Queries::Ray final : zd_Ray {
    void zd_Set(const core::Vec3* o, const core::Vec3* d) override {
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
    void zd_Commit() override {}
    f32 zd_LengthGet() const override { return length; }
    core::Vec3 origin, delta, dir;
    f32 length = 0;
};

struct Queries::Sweep final : zd_SphereSweep {
    void zd_Set(f32 r, const core::Vec3* o, const core::Vec3* d) override {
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
    void zd_Commit() override {}
    f32 radius = 0, length = 0;
    core::Vec3 origin, dir;
};

struct Queries::Sphere final : zd_Sphere {
    void zd_Set(const core::Vec3* c, f32 r) override {
        centre = *c;
        radius = r;
    }

    void zd_Commit() override {}  // 0x7340A0: descriptor copies the same centre/radius
    core::Vec3 centre;
    f32 radius = 0;
};

struct Queries::Box final : zd_Box {
    void zd_Set(const core::Mat4* m, const core::Vec3* h) override {
        // 0x645BE0: the matrix copied whole (0x476350) and the half extents (+0x44)
        frame = *m;
        halfExtents = *h;
    }

    // vt+0xC (0x733EC0): the descriptor's matrix without its w lanes (0x79FA10) and half extents
    void zd_Commit() override {}
    core::Mat4 frame = core::Mat4::identity();  // 0x6477B0: the identity and zero half extents
    core::Vec3 halfExtents;
};

struct Queries::Capsule final : zd_CapsuleSweep {
    void zd_Set(const core::Vec3* a, f32 r, f32 h, const core::Vec3* c, const core::Vec3* d, f32 l) override {
        axis = *a;
        radius = r;
        halfLength = h;
        centre = *c;
        direction = *d;
        length = l;
    }

    void zd_Commit() override {}
    core::Vec3 axis, centre, direction;
    f32 radius = 0, halfLength = 0, length = 0;
};

struct Queries::Params final : zd_QueryParams {
    void zd_Commit() override {}

    // [I] The objects' bodies are MOTION's; the collision objects the casts hit here stand in for
    // them, so an ignored object's collision objects are left out (by its key), and its own MOTION
    // bodies (by the object)
    void zd_IgnoreObject(zd_OBJ* object) override {
        if (!object) return;
        ignored.push_back(obj::GameObject::from(object)->key());
        ignoredObjects.push_back(object);

        // 0x732740: each of the object's MOTION components' (class 0x44, by rank) entity (+0x40),
        // whose library entity (+8) the commit's filter holds (0x733D30 -> 0x735340)
        const obj::GameObject& o = *obj::GameObject::from(object);
        for (size_t i = 0; i < o.modifierCount(motion::kComponent); i++)
            if (const auto* m = dynamic_cast<const motion::Modifier*>(o.modifier(motion::kComponent, i)))
                if (motion::PhysicsEntity* e = m->entity()) entities.push_back(&e->library());
    }

    void zd_QueryMaskSet(u32 low, u32 high) override { mask = u64(low) | (u64(high) << 32); }
    void zd_QueryAllMaskSet(u32 low, u32 high) override { all = u64(low) | (u64(high) << 32); }
    void zd_Reset() override {
        // 0x647690
        flags = 0;
        mask = motion::kDefaultQueryMask;
        all = 0;
        ignored.clear();
        ignoredObjects.clear();
        entities.clear();
    }

    void zd_QueryFlagsAdd(u32 f) override { flags |= f; }
    std::vector<u32> ignored;
    std::vector<const zd_OBJ*> ignoredObjects;
    std::vector<const mot::Entity*> entities;
    u32 flags = 0;                         // +0x08
    u64 mask = motion::kDefaultQueryMask;  // +0x10 (0x6400A0)
    u64 all = 0;                           // +0x18
};

struct Queries::Hit final : zd_CastHit {
    // 0x7348A0's hit: its surface (vt+0xC), game material (vt+0x10), object (vt+0x14), body kind
    // and part, and its +8 (the body wrapper) the gamecode tells hits apart by
    u32 zd_MaterialGet() const override { return material; }
    u32 zd_GameMaterialGet() const override { return gameMaterial; }
    zd_OBJ* zd_ObjectGet() const override { return object; }
    u8 zd_BodyKindGet() const override { return kind; }
    u8 zd_ShapePartGet() const override { return part; }
    const void* zd_ShapeGet() const override { return body; }

    // The hit's body wrapper (+8): its vt+0xC (0x726450) and vt+0x100 (0x7261E0)
    bool zd_BodyStaticGet() const override { return body && body->isStatic(); }
    bool zd_BodyKeyframedGet() const override { return body && body->keyframed(); }
    zd_Body* zd_BodyGet() const override { return body; }
    motion::PhysicsBody* body = nullptr;
    u32 material = 0;
    u32 gameMaterial = 0;
    zd_OBJ* object = nullptr;
    u8 kind = 0, part = 0;
};

// [I] MOTION isn't simulated (T37): a run-time object's MOTION component answers with its bodies
// as the capsule sweep sees them: a bone-linked body at its bone, the others at the object; their
// collision has nothing to switch.
struct Queries::Body final : zd_Body {
    // [I] Static when the .mtn body is (nothing simulated)
    bool zd_StaticIs() const override { return modifier->file().bodies[index].type == motion::Body::Static; }
    void zd_CollisionSet(bool) override {}
    void zd_QueryFlagsSet(u64) override {} // Query-only fallback has no library shapes.
    void zd_PositionGet(core::Vec3* out) const override {
        const obj::GameObject* o = modifier->owner();
        if (!o) {
            *out = {};
            return;
        }

        const core::Mat4& m = o->matrix;
        *out = {m.m[12], m.m[13], m.m[14]};
        const motion::Body& b = modifier->file().bodies[index];
        auto* skeleton = static_cast<skl::Modifier*>(o->modifier(skl::kComponent, 0));
        if (b.linkedEntityType != 1 || !skeleton || skeleton->skeleton().find(b.boneChannel) < 0) return;
        const core::Mat4 w = mth::mul(skeleton->bone(b.boneChannel), m);
        *out = {w.m[12], w.m[13], w.m[14]};
    }

    void zd_LocalCenterOfMassGet(core::Vec3* out) const override {
        // [I] T204/T37: legacy no-MOTION wrapper uses the stored local COM.
        *out = zd_StaticIs() ? core::Vec3{} : modifier->file().bodies[index].localCenterOfMass;
    }

    void zd_WorldCenterOfMassGet(core::Vec3* out) const override { zd_PositionGet(out); }  // existing no-MOTION T37

    // [I] A bone-linked body's frame is its bone's (the .mtn's bodies' own frames aren't read), the
    // others' the object's
    void zd_MatrixGet(core::Mat4* out) const override {
        const obj::GameObject* o = modifier->owner();
        if (!o) {
            *out = core::Mat4::identity();
            return;
        }

        *out = o->matrix;
        const motion::Body& b = modifier->file().bodies[index];
        auto* skeleton = static_cast<skl::Modifier*>(o->modifier(skl::kComponent, 0));
        if (b.linkedEntityType != 1 || !skeleton || skeleton->skeleton().find(b.boneChannel) < 0) return;
        *out = mth::mul(skeleton->bone(b.boneChannel), o->matrix);
    }

    // [I] Nothing simulated: an impulse does nothing, every body awake, enabled, keyframed (mode
    // 1), no zone
    void zd_ImpulseApply(const core::Vec3*, bool, bool) override {}
    void zd_ImpulseApplyAt(const core::Vec3*, const core::Vec3*, bool, bool, bool) override {}
    void zd_MatrixSet(const core::Mat4*) override {}
    void zd_BoxGet(core::Vec3 minMax[2]) const override {
        zd_PositionGet(&minMax[0]);
        minMax[1] = minMax[0];
    }

    void zd_LinearVelocitySet(const core::Vec3*, bool) override {}
    void zd_LinearVelocityGet(core::Vec3* out) const override { *out = {}; }
    void zd_AngularVelocitySet(const core::Vec3*, bool) override {}
    void zd_AngularVelocityGet(core::Vec3* out) const override { *out = {}; }
    void zd_LinearDampingSet(f32) override {}
    void zd_AngularDampingSet(f32) override {}
    u32 zd_ContactCountGet() const override { return 0; }
    const zd_Contact* zd_ContactGet(u32) const override { return nullptr; }
    void zd_SleepingLinearVelocitySet(f32) override {}
    void zd_SleepingAngularVelocitySet(f32) override {}
    void zd_SleepingStillDurationSet(f32) override {}
    bool zd_IsAsleep() const override { return false; }
    void zd_EnableSet(bool) override {}
    bool zd_IsEnabled() const override { return true; }
    bool zd_IsRepulsiveZone() const override { return false; }
    u32 zd_MoveModeGet() const override { return 1; }
    zd_Body* zd_FloatingZoneGet() const override { return nullptr; }
    const motion::Modifier* modifier = nullptr;
    size_t index = 0;
};

struct Queries::Entity final : zd_Entity {
    u32 zd_BodyCountGet() const override { return u32(bodies.size()); }
    zd_Body* zd_BodyGet(u32 i) override { return i < bodies.size() ? &bodies[i] : nullptr; }

    // [I] No MOTION run: nothing to place
    void zd_ResetBodiesToTargets() override {}

    // [I] The effectors aren't simulated (no ragdoll is ever started: the cap is 0, vt+0x10C), nor
    // the contact analysis
    void zd_Command(i32, f32) override {}
    bool zd_ContactAnalyzeGet() const override { return false; }
    u32 zd_ContactStateGet() const override { return 0; }
    void zd_ContactNormalGet(core::Vec3* out) const override { *out = {}; }
    std::vector<Body> bodies;
};

zd_Joint* Queries::zd_PointToPointCreate(const char*, zd_Body* a, zd_Body* b, const core::Vec3* anchorA,
                                         const core::Vec3* anchorB) {
    // 0x643C40 -> 0x72B1E0 (the name only the library's debug name). [I] Between MOTION's bodies
    // only: the stand-ins' (no MOTION run) get none
    auto* x = dynamic_cast<motion::PhysicsBody*>(a);
    auto* y = dynamic_cast<motion::PhysicsBody*>(b);
    if (!x || !y) return nullptr;

    return motion::Joint::pointToPoint(*x, *y, *anchorA, *anchorB).release();
}

void Queries::zd_JointRelease(zd_Joint* joint) {
    // 0x6445E0 -> 0x72B540: the wrapper's destructor (0x72AC30)
    delete static_cast<motion::Joint*>(joint);
}

u32 Queries::zd_RagdollMaxCountGet() const {
    // 0x645530: DAT_00D32700 (the manager's option, 5; the exe's /RagdollMaxCount:n sets it, or 0 without
    // a number: 0x5FEA10; ZD_EXE_FLAGS="/RagdollMaxCount:n")
    if (const i32 flag = core::debugExeFlag("ragdollmaxcount"); flag != -2) return flag >= 0 ? u32(flag) : 0;
    const motion::Physics* p = motion::Physics::instance();

    return p ? p->ragdollMaxCount : 0;
}

zd_Entity* Queries::zd_EntityGet(zd_MDF* m) {
    const auto* motion = m ? dynamic_cast<const motion::Modifier*>(obj::Modifier::from(m)) : nullptr;
    if (!motion) return nullptr;

    // 0x645300: the modifier's entity (+0x40) when it has made one (MOTION runs)
    if (motion->entity()) return motion->entity();
    std::unique_ptr<Entity>& e = entities_[motion];
    if (!e) {
        e = std::make_unique<Entity>();
        e->bodies.resize(motion->file().bodies.size());
        for (size_t i = 0; i < e->bodies.size(); i++) {
            e->bodies[i].modifier = motion;
            e->bodies[i].index = i;
        }
    }

    return e.get();
}

struct Queries::Result final : zd_Result {
    bool zd_HasHit() const override { return hit; }
    i32 zd_CountGet() const override { return i32(hits.size()); }
    bool hit = false;
    const zd_CastHit* zd_HitGet(i32 i) const override {
        return i >= 0 && size_t(i) < hits.size() ? &hits[size_t(i)] : nullptr;
    }

    std::vector<Hit> hits;
};

struct Queries::Cast {
    enum Kind { Ray, Sphere, Capsule, OverlapSphere, OverlapBox, OverlapBoxBodies } kind = Ray;
    i32 context = 0;
    zd_World* world = nullptr;
    i32 maxHits = 0;
    Result* result = nullptr;

    // The library's filter: the params' any-mask and all-mask, flags and ignored MOTION entities
    // (0x733D30)
    u64 mask = 0, all = 0;
    u32 flags = 0;
    std::vector<const mot::Entity*> entities;

    // The descriptor as the record pushes copy it (0x87D990 a ray, 0x87DCB0 a sphere, 0x87D810 a
    // capsule): the origin (a sweep's centre), the unit direction and the length; a sweep's
    // radius, a capsule's axis and half length
    core::Vec3 origin, dir, axis;
    f32 length = 0, radius = 0, halfLength = 0;

    // A box overlap's frame (rows X, Y, Z, T) and half extents, and for the body list (vt+0xB0,
    // 0x732A80) the library bodies behind the wrappers
    core::Mat4 frame = core::Mat4::identity();
    core::Vec3 halfExtents;
    std::vector<mot::Body*> bodies;
};

Queries::Queries() = default;
Queries::~Queries() = default;

zd_World* Queries::zd_WorldGet(i32 index) { return index >= 0 && index < 2 ? &g_worlds[index] : nullptr; }

bool Queries::zd_BallisticVelocityGet(f32 v, core::Vec3 from, core::Vec3 to, f32 g, core::Vec3* out) const {
    // 0x643050, in its order
#pragma clang fp contract(off)
    const core::Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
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

void Queries::zd_WorldGravityGet(zd_World* world, core::Vec3* out) {
    // The world's vt+0x2C (0x7312E0 -> 0x877B60): the library world's description's. [I] Without
    // the manager (the tools that don't run MOTION), the engine's (0, 0, −20) (0x877B90)
    motion::Physics* p = motion::Physics::instance();
    if (p && world && u32(world->index) < p->worldCount()) {
        *out = p->world(u32(world->index)).library().desc().gravity;
        return;
    }

    *out = {0.0f, 0.0f, -20.0f};
}

void Queries::zd_WorldCollisionsOff(zd_World* world, zd_Entity* a, zd_Entity* b, bool flag) {
    // The world's vt+0xC (0x730950). [I] Nothing without the manager (no bodies to keep apart)
    motion::Physics* p = motion::Physics::instance();
    auto* ea = dynamic_cast<motion::PhysicsEntity*>(a);
    auto* eb = dynamic_cast<motion::PhysicsEntity*>(b);

    if (!p || !world || u32(world->index) >= p->worldCount() || !ea || !eb) return;
    p->world(u32(world->index)).disablePairs(*ea, *eb, flag);
}

void Queries::zd_WorldBodyCollisionsOff(zd_World* world, zd_Body* a, zd_Entity* b, bool flag) {
    // The world's vt+0x10 (0x7308E0). [I] Nothing without the manager
    motion::Physics* p = motion::Physics::instance();
    auto* ba = dynamic_cast<motion::PhysicsBody*>(a);
    auto* eb = dynamic_cast<motion::PhysicsEntity*>(b);

    if (!p || !world || u32(world->index) >= p->worldCount() || !ba || !eb) return;
    p->world(u32(world->index)).disablePairs(*ba, *eb, flag);
}

namespace {

// The params' library filter (0x733D30 at the params' +0x48), or 0xD42790's without params (any
// −1: 0x733560, 0x7336A0)
template <class P>
void filterOf(const P* p, u64& mask, u64& all, u32& flags, std::vector<const mot::Entity*>& entities) {
    mask = p ? p->mask : ~0ull;
    all = p ? p->all : 0ull;
    flags = p ? p->flags : 0u;
    if (p) entities = p->entities;
}

}  // namespace

zd_Result* Queries::zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits, zd_QueryParams* params) {
    // 0x7336A0 -> 0x87E790 -> 0x87D990
    auto* result = new Result;
    const Ray& r = *static_cast<Ray*>(ray);
    Cast c;

    c.kind = Cast::Ray;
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

zd_Result* Queries::zd_CastSphereSweepWorld(i32 context, zd_World* world, zd_SphereSweep* sweep, i32 maxHits,
                                            zd_QueryParams* params) {
    // vt+0x8C -> 0x87E790 -> 0x87DCB0
    auto* result = new Result;
    const Sweep& s = *static_cast<Sweep*>(sweep);
    Cast c;

    c.kind = Cast::Sphere;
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

zd_Sphere* Queries::zd_SphereNew() { return new Sphere; }
void Queries::zd_SphereRelease(zd_Sphere* sphere) { delete static_cast<Sphere*>(sphere); }

zd_Result* Queries::zd_OverlapSphereWorld(i32 context, zd_World* world, zd_Sphere* sphere, i32 maxHits,
                                          zd_QueryParams* params) {
    // 0x644430 -> 0x733C00 -> 0x881160 / 0x880EA0, run with its context.
    auto* result = new Result;
    const Sphere& s = *static_cast<Sphere*>(sphere);
    Cast c;

    c.kind = Cast::OverlapSphere;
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

zd_Result* Queries::zd_OverlapBoxWorld(i32 context, zd_World* world, zd_Box* box, i32 maxHits, zd_QueryParams* params) {
    // vt+0xB4 (0x732F30) -> 0x881160 -> 0x880AC0, run with its context
    auto* result = new Result;
    const Box& b = *static_cast<Box*>(box);
    Cast c;

    c.kind = Cast::OverlapBox;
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

zd_Result* Queries::zd_OverlapBoxBodies(i32 context, zd_Body* const* bodies, u32 bodyCount, zd_Box* box, i32 maxHits,
                                        zd_QueryParams* params) {
    // vt+0xB0 (0x732DB0) -> 0x8812B0 -> 0x880AC0: 0x732A80 takes each wrapper's library body
    auto* result = new Result;
    const Box& b = *static_cast<Box*>(box);
    Cast c;

    c.kind = Cast::OverlapBoxBodies;
    c.context = context;
    c.frame = b.frame;
    c.halfExtents = b.halfExtents;
    c.maxHits = maxHits;
    for (u32 i = 0; i < bodyCount; i++)
        if (auto* wrapper = dynamic_cast<motion::PhysicsBody*>(bodies[i])) c.bodies.push_back(&wrapper->library());
    filterOf(static_cast<Params*>(params), c.mask, c.all, c.flags, c.entities);
    c.result = result;
    queued_.push_back(std::move(c));

    return result;
}

zd_Box* Queries::zd_BoxNew() { return new Box; }
void Queries::zd_BoxRelease(zd_Box* box) { delete static_cast<Box*>(box); }

zd_Result* Queries::zd_CastCapsuleSweepWorld(i32 context, zd_World* world, zd_CapsuleSweep* sweep, i32 maxHits,
                                             zd_QueryParams* params) {
    // vt+0x94 (0x7331B0) -> 0x87E790 -> 0x87D810
    auto* result = new Result;
    const Capsule& s = *static_cast<Capsule*>(sweep);
    Cast c;

    c.kind = Cast::Capsule;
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

zd_OBJ* Queries::levelObjectOf(const motion::Modifier& m) {
    if (!objects_) return nullptr;
    const u32 key = m.objectKey();

    // A level object the world runs (one with a gamecode instance), else a stand-in of it
    for (const auto& up : objects_->all())
        if (up->zd_level && !up->destroyed && up->key() == key) return up.get();
    std::unique_ptr<obj::GameObject>& o = levelObjectsByKey_[key];
    if (!o) {
        o = std::make_unique<obj::GameObject>(*objects_, key, false);
        o->matrix = m.objectMatrix();
        o->initMatrix = o->matrix;
    }

    return o.get();
}

void Queries::libraryCast(const Cast& c) {
    // The library's cast (0x87E790, run by the context: mot/queries/world_query.h) against the
    // world's bodies, the params' filter, at most maxHits hits (casts nearest first, overlaps
    // in discovery order); each library hit into
    // the engine's (0x7348A0): its entity (+4), body wrapper (+8), shape wrapper (+0xC), entry
    // (+0x10), triangle (+0x14), position, normal and distance
    motion::Physics* p = motion::Physics::instance();
    const bool bodyList = c.kind == Cast::OverlapBoxBodies;
    if (!p || (!bodyList && (!c.world || u32(c.world->index) >= p->worldCount()))) return;
    const mot::World& world = p->world(bodyList ? 0u : u32(c.world->index)).library();
    mot::QueryFilter f;
    f.any = c.mask;
    f.all = c.all;
    f.ignored = c.entities;
    f.flags = c.flags;
    const u32 maxHits = u32(std::max(0, c.maxHits));
    mot::QueryResult r;

    if (c.kind == Cast::Ray)
        r = mot::castRayWorld(world, c.origin, c.dir, c.length, maxHits, f);
    else if (c.kind == Cast::Sphere)
        r = mot::castSphereWorld(world, mot::sphereDescriptor(c.origin, c.radius, c.dir, c.length), maxHits, f);
    else if (c.kind == Cast::OverlapSphere)
        r = mot::overlapSphereWorld(world, c.origin, c.radius, maxHits, f);
    else if (c.kind == Cast::OverlapBox)
        r = mot::overlapBoxWorld(world, mot::Transform::fromMat4(c.frame), c.halfExtents, maxHits, f);
    else if (c.kind == Cast::OverlapBoxBodies)
        r = mot::overlapBoxBodies(c.bodies, mot::Transform::fromMat4(c.frame), c.halfExtents, maxHits, f);
    else
        r = mot::castCapsuleWorld(
            world, mot::capsuleDescriptor(c.origin, c.axis, c.halfLength, c.radius, c.dir, c.length), maxHits, f);
    c.result->hit = r.hit;
    for (const mot::QueryHit& q : r.hits) {
        auto* body = static_cast<motion::PhysicsBody*>(q.body->userData);
        Hit h;
        h.position = q.position;
        h.normal = q.normal;
        h.distance = q.distance;
        if (body) libraryHitSet(h, *body, q.entry, q.subIndex);
        c.result->hits.push_back(h);
    }
}

void Queries::libraryHitSet(Hit& h, motion::PhysicsBody& body, u32 entry, u32 triangle) {
    h.body = &body;

    // hit vt+0xC (0x7347D0 -> 0x645540) and vt+0x10 (0x7346F0 -> 0x645210)
    h.material = motion::hitSurface(body, entry, triangle);
    h.gameMaterial = motion::hitGameMaterial(body, entry, triangle);

    // vt+0x14 (0x734760): the entity's MTN modifier's object (+0x20); a level MOTION component the
    // engine's world doesn't run has none [I]: the level object the world runs, else a stand-in of
    // it (docs/deviations.md T22)
    const motion::Modifier* m = body.entity().owner;
    h.object = m && m->owner() ? const_cast<obj::GameObject*>(m->owner()) : (m ? levelObjectOf(*m) : nullptr);

    // The entity's vt+0xC (0x72DE40 -> 0x7510C0): its modifier's rank among its object's MTNs; the
    // body wrapper's vt+8 (0x725990): its index in its entity
    u8 rank = 0;
    if (m && m->owner())
        for (size_t i = 0; i < m->owner()->modifierCount(motion::kComponent); i++)
            if (m->owner()->modifier(motion::kComponent, i) == m) rank = u8(i);
    h.kind = rank;
    h.part = u8(body.index());
}

void Queries::zd_QueriesRun(i32 context) {
    // vt+0xFC (0x8D2760): the context's queued casts, in the order they were queued
    for (const Cast& c : queued_)
        if (c.context == context && (c.world || c.kind == Cast::OverlapBoxBodies) && c.maxHits >= 0) libraryCast(c);
    std::erase_if(queued_, [&](const Cast& c) { return c.context == context; });
}

void Queries::zd_ResultRelease(zd_Result* result) {
    std::erase_if(queued_, [&](const Cast& c) { return c.result == result; });
    delete static_cast<Result*>(result);
}

zd_Ray* Queries::zd_RayNew() { return new Ray; }
void Queries::zd_RayRelease(zd_Ray* ray) { delete static_cast<Ray*>(ray); }
zd_SphereSweep* Queries::zd_SphereSweepNew() { return new Sweep; }
void Queries::zd_SphereSweepRelease(zd_SphereSweep* sweep) { delete static_cast<Sweep*>(sweep); }
zd_CapsuleSweep* Queries::zd_CapsuleSweepNew() { return new Capsule; }
void Queries::zd_CapsuleSweepRelease(zd_CapsuleSweep* sweep) { delete static_cast<Capsule*>(sweep); }
zd_QueryParams* Queries::zd_QueryParamsNew() { return new Params; }
void Queries::zd_QueryParamsRelease(zd_QueryParams* params) { delete static_cast<Params*>(params); }

}  // namespace physics
