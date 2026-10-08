#include "physics/queries.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "cob/cob.h"
#include "motion/collision_group.h"
#include "motion/joint.h"
#include "motion/mtn/modifier.h"
#include "motion/physics.h"
#include "motion/physics_body.h"
#include "motion/physics_entity.h"
#include "motion/physics_world.h"
#include "motion/world.h"
#include "mth/matrix.h"
#include "mth/trmatrix.h"
#include "obj/game_object.h"
#include "physics/capsule_cast.h"
#include "skl/modifier.h"
#include "wor/objects.h"

// The worlds are tags: world 0 is the one the rays can hit.
struct physics::zd_World {
    i32 index = 0;
};

namespace physics {

namespace {
zd_World g_worlds[2] = {{0}, {1}};  // "Physics Main World", "Physics Zde World"
}

struct Queries::Ray final : zd_Ray {
    void zd_Set(const core::Vec3* o, const core::Vec3* d) override {
        // 0x645E00: the origin, the length (+0x1C: the square root of 0x478EA0's squared length)
        // and the unit direction; the delta is kept whole here
        origin = *o;
        delta = *d;
        length = std::sqrt((d->x * d->x + d->y * d->y) + d->z * d->z);
    }
    void zd_Commit() override {}
    f32 zd_LengthGet() const override { return length; }
    core::Vec3 origin, delta;
    f32 length = 0;
};

struct Queries::Sweep final : zd_SphereSweep {
    void zd_Set(f32 r, const core::Vec3* o, const core::Vec3* d) override {
        radius = r;
        origin = *o;
        delta = *d;
    }
    void zd_Commit() override {}
    f32 radius = 0;
    core::Vec3 origin, delta;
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
    }
    void zd_QueryMaskSet(u32 low, u32 high) override { mask = u64(low) | (u64(high) << 32); }
    std::vector<u32> ignored;
    std::vector<const zd_OBJ*> ignoredObjects;
    u64 mask = motion::kDefaultQueryMask;  // +0x10 (0x6400A0)
};

struct Queries::Hit final : zd_CastHit {
    // [I] The surface and game material of the MOTION stand-in's hit on the same segment
    // (motion/world.h), 0 when it hits nothing; a level collision object isn't a run-time object:
    // none. A hit of a run-time object's body: that object, its body's kind and index, its shape's
    // sound id and game material (docs/deviations.md T37)
    u32 zd_MaterialGet() const override { return material; }
    u32 zd_GameMaterialGet() const override { return gameMaterial; }
    zd_OBJ* zd_ObjectGet() const override { return object; }
    u8 zd_BodyKindGet() const override { return kind; }
    u8 zd_ShapePartGet() const override { return part; }
    const void* zd_ShapeGet() const override { return reinterpret_cast<const void*>(shape); }
    // [I] A level object's hit (its collision object or its static MOTION mesh) is a static body's;
    // a run-time object's body (at its bone, T37) is taken as keyframed: the bone-linked bodies
    // follow the animation
    bool zd_BodyStaticGet() const override { return level; }
    bool zd_BodyKeyframedGet() const override { return !level; }
    bool level = false;
    u32 material = 0;
    u32 gameMaterial = 0;
    zd_OBJ* object = nullptr;
    u8 kind = 0, part = 0;
    uintptr_t shape = 0;
};

// [I] MOTION isn't simulated (T37): a run-time object's MOTION component answers with its bodies
// as the capsule sweep sees them: a bone-linked body at its bone, the others at the object; their
// collision has nothing to switch.
struct Queries::Body final : zd_Body {
    // [I] Static when the .mtn body is (nothing simulated)
    bool zd_StaticIs() const override { return modifier->file().bodies[index].type == motion::Body::Static; }
    void zd_CollisionSet(bool) override {}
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
    const motion::Modifier* modifier = nullptr;
    size_t index = 0;
};

struct Queries::Entity final : zd_Entity {
    u32 zd_BodyCountGet() const override { return u32(bodies.size()); }
    zd_Body* zd_BodyGet(u32 i) override { return i < bodies.size() ? &bodies[i] : nullptr; }
    // [I] The effectors aren't simulated (no ragdoll is ever started: the cap is 0, vt+0x10C), nor
    // the contact analysis
    void zd_Command(i32, f32) override {}
    bool zd_ContactAnalyzeGet() const override { return false; }
    u32 zd_ContactStateGet() const override { return 0; }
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
    // 0x645530: DAT_00D32700 (the manager's option, 5)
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
    i32 context = 0;
    zd_World* world = nullptr;
    core::Vec3 origin, delta;
    f32 radius = -1;  // a sphere sweep's; −1 for a ray
    i32 maxHits = 0;
    u64 mask = 0;
    std::vector<u32> ignored;
    Result* result = nullptr;
    // A capsule sweep's (`capsule` set): its axis, half-length, centre, unit direction and length
    bool capsule = false;
    core::Vec3 axis;
    f32 halfLength = 0, length = 0;
    std::vector<const zd_OBJ*> ignoredObjects;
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

zd_Result* Queries::zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits, zd_QueryParams* params) {
    auto* result = new Result;
    const Ray& r = *static_cast<Ray*>(ray);
    const Params* p = static_cast<Params*>(params);
    Cast c;
    c.context = context;
    c.world = world;
    c.origin = r.origin;
    c.delta = r.delta;
    c.maxHits = maxHits;
    c.mask = p ? p->mask : motion::kDefaultQueryMask;
    if (p) {
        c.ignored = p->ignored;
        c.ignoredObjects = p->ignoredObjects;
    }
    c.result = result;
    queued_.push_back(std::move(c));
    return result;
}

zd_Result* Queries::zd_CastSphereSweepWorld(i32 context, zd_World* world, zd_SphereSweep* sweep, i32 maxHits,
                                            zd_QueryParams* params) {
    auto* result = new Result;
    const Sweep& s = *static_cast<Sweep*>(sweep);
    const Params* p = static_cast<Params*>(params);
    Cast c;
    c.context = context;
    c.world = world;
    c.origin = s.origin;
    c.delta = s.delta;
    c.radius = s.radius;
    c.maxHits = maxHits;
    c.mask = p ? p->mask : motion::kDefaultQueryMask;
    if (p) c.ignored = p->ignored;
    c.result = result;
    queued_.push_back(std::move(c));
    return result;
}

zd_Result* Queries::zd_CastCapsuleSweepWorld(i32 context, zd_World* world, zd_CapsuleSweep* sweep, i32 maxHits,
                                             zd_QueryParams* params) {
    auto* result = new Result;
    const Capsule& s = *static_cast<Capsule*>(sweep);
    const Params* p = static_cast<Params*>(params);
    Cast c;
    c.context = context;
    c.world = world;
    c.capsule = true;
    c.origin = s.centre;
    c.axis = s.axis;
    c.halfLength = s.halfLength;
    c.radius = s.radius;
    c.delta = s.direction * s.length;
    c.length = s.length;
    c.maxHits = maxHits;
    c.mask = p ? p->mask : motion::kDefaultQueryMask;
    if (p) {
        c.ignored = p->ignored;
        c.ignoredObjects = p->ignoredObjects;
    }
    c.result = result;
    queued_.push_back(std::move(c));
    return result;
}

void Queries::capsuleCast(const Cast& c) {
    // [I] The library's capsule cast stand-in (docs/deviations.md T37): each shape's first contact
    // with the capsule (its segment, centre ± axis × half-length, and its radius) moving along
    // delta, nearest first, at most maxHits
    const core::Vec3 p0 = c.origin - c.axis * c.halfLength, p1 = c.origin + c.axis * c.halfLength;
    std::vector<Hit>& out = c.result->hits;
    auto distanceOf = [&](f32 time) { return time * c.length; };
    // The level's collision objects (T8): one hit per instance, its nearest triangle's contact
    if (collision_) {
        const core::Vec3 e0 = p0 + c.delta, e1 = p1 + c.delta;
        const f32 r = c.radius;
        const core::Vec3 lo{std::min({p0.x, p1.x, e0.x, e1.x}) - r, std::min({p0.y, p1.y, e0.y, e1.y}) - r,
                            std::min({p0.z, p1.z, e0.z, e1.z}) - r};
        const core::Vec3 hi{std::max({p0.x, p1.x, e0.x, e1.x}) + r, std::max({p0.y, p1.y, e0.y, e1.y}) + r,
                            std::max({p0.z, p1.z, e0.z, e1.z}) + r};
        std::vector<const cob::Instance*> candidates;
        collision_->query(lo, hi, candidates);
        for (const cob::Instance* inst : candidates) {
            if (!inst->active || !(inst->cob.mdfFlags & 2) || inst->cob.type != 0 || !inst->geometry) continue;
            if (std::find(c.ignored.begin(), c.ignored.end(), inst->objectKey) != c.ignored.end()) continue;
            const cob::Geometry& g = *inst->geometry;
            bool found = false;
            zd_CapsuleContact best;
            core::Vec3 bestNormal;
            for (const cob::Geometry::Element& el : g.elements)
                for (const auto& t : el.triangles) {
                    const core::Vec3 a = mth::mulPoint(inst->matrix, g.points[t[0]]);
                    const core::Vec3 b = mth::mulPoint(inst->matrix, g.points[t[1]]);
                    const core::Vec3 cc = mth::mulPoint(inst->matrix, g.points[t[2]]);
                    if (std::max({a.x, b.x, cc.x}) < lo.x || std::min({a.x, b.x, cc.x}) > hi.x ||
                        std::max({a.y, b.y, cc.y}) < lo.y || std::min({a.y, b.y, cc.y}) > hi.y ||
                        std::max({a.z, b.z, cc.z}) < lo.z || std::min({a.z, b.z, cc.z}) > hi.z)
                        continue;
                    const core::Vec3 n = core::cross(b - a, cc - a);
                    if (core::dot(n, n) == 0.0f) continue;
                    zd_CapsuleContact k;
                    if (!zd_SweepTriangle(p0, p1, c.delta, a, b, cc, r, k)) continue;
                    if (found && !(k.time < best.time)) continue;
                    best = k;
                    bestNormal = core::normalize(n);
                    found = true;
                }
            if (!found) continue;
            Hit h;
            h.level = true;
            h.position = best.onTarget;
            const core::Vec3 d = best.onCapsule - best.onTarget;
            h.normal = core::dot(d, d) > 0.0f ? core::normalize(d) : bestNormal;
            h.distance = distanceOf(best.time);
            h.shape = reinterpret_cast<uintptr_t>(inst);
            // [I] The physics world's static meshes, which the COBs stand in for here, can lie a few
            // centimetres off them (the Safe House's concrete pillar's face 4.6 cm in front of its
            // COB's): the contact is moved along its normal onto the MOTION mesh triangle a probe
            // finds there (10 cm either side), whose surface it takes (motionSurface); its distance
            // is kept (docs/deviations.md T37 (1))
            core::Vec3 onMesh;
            if (motionSurface(h, h.position + h.normal * 0.1f, h.normal * -0.2f, c.mask, &onMesh)) h.position = onMesh;
            out.push_back(h);
        }
    }
    // The run-time objects' bodies (bodyShapesEach): each capsule or sphere's first contact
    bodyShapesEach(c, [&](const obj::GameObject& o, size_t mi, size_t bi, size_t si, const motion::Shape& s, core::Vec3 q0,
                          core::Vec3 q1) {
        zd_CapsuleContact k;
        if (!zd_SweepSegment(p0, p1, c.delta, q0, q1, c.radius + s.radius, k)) return;
        Hit h;
        const core::Vec3 d = k.onCapsule - k.onTarget;
        const core::Vec3 n = core::dot(d, d) > 0.0f ? core::normalize(d) : core::Vec3{0, 0, 1};
        h.position = k.onTarget + n * s.radius;
        h.normal = n;
        h.distance = distanceOf(k.time);
        bodyHitSet(h, o, mi, bi, si, s);
        out.push_back(h);
    });
    std::stable_sort(out.begin(), out.end(), [](const Hit& a, const Hit& b) { return a.distance < b.distance; });
    if (out.size() > size_t(std::max(0, c.maxHits))) out.resize(size_t(std::max(0, c.maxHits)));
}

void Queries::bodyShapesEach(const Cast& c, const BodyShapeFn& fn) const {
    // The run-time objects' bone-linked MOTION bodies (m_linkedEntityType 1: a ragdoll's), at their
    // bones (the skeleton's owner matrix through the object's), each shape whose query flags share
    // a bit with the mask (motion/collision_group.h, [I] the library's test); capsules round their
    // shape's Y axis (docs/formats/motion.md 2), spheres: their core segment (a point for a sphere)
    if (!objects_) return;
    for (const auto& up : objects_->all()) {
        const obj::GameObject& o = *up;
        if (o.destroyed || !(o.control & obj::GameObject::kControlApplied)) continue;
        if (std::find(c.ignoredObjects.begin(), c.ignoredObjects.end(), &o) != c.ignoredObjects.end()) continue;
        auto* skeleton = static_cast<skl::Modifier*>(o.modifier(skl::kComponent, 0));
        if (!skeleton) continue;
        for (size_t mi = 0; mi < o.modifierCount(motion::kComponent); mi++) {
            const auto* m = dynamic_cast<const motion::Modifier*>(o.modifier(motion::kComponent, mi));
            if (!m) continue;
            const std::vector<motion::Body>& bodies = m->file().bodies;
            for (size_t bi = 0; bi < bodies.size(); bi++) {
                const motion::Body& body = bodies[bi];
                if (body.linkedEntityType != 1 || skeleton->skeleton().find(body.boneChannel) < 0) continue;
                const core::Mat4 bodyWorld = mth::mul(skeleton->bone(body.boneChannel), o.matrix);
                for (size_t si = 0; si < body.shapes.size(); si++) {
                    const motion::Shape& s = body.shapes[si];
                    if (!(motion::queryFlags(s) & c.mask)) continue;
                    if (s.type != motion::Shape::Capsule && s.type != motion::Shape::Sphere) continue;
                    const core::Mat4 w = mth::mul(s.transform(), bodyWorld);
                    const core::Vec3 centre{w.m[12], w.m[13], w.m[14]};
                    core::Vec3 q0 = centre, q1 = centre;
                    if (s.type == motion::Shape::Capsule) {
                        const core::Vec3 y = core::normalize(core::Vec3{w.m[4], w.m[5], w.m[6]});
                        q0 = centre - y * s.halfLength;
                        q1 = centre + y * s.halfLength;
                    }
                    fn(o, mi, bi, si, s, q0, q1);
                }
            }
        }
    }
}

void Queries::bodyHitSet(Hit& h, const obj::GameObject& o, size_t mi, size_t bi, size_t si, const motion::Shape& s) {
    h.object = const_cast<obj::GameObject*>(&o);
    // [I] The body's kind (its vt+0xC): the index of its MOTION component among the object's, which
    // the paf records' reader picks the component with (0x1025C0A0)
    h.kind = u8(mi & 3);
    h.part = u8(bi);
    h.material = s.soundMaterialId;     // 0x645540: a shape that isn't a mesh, its own (+0x14)
    h.gameMaterial = s.gameMaterialId;  // 0x645210: its own (+0x10)
    h.shape = reinterpret_cast<uintptr_t>(&o) ^ (uintptr_t(mi + 1) << 20) ^ (uintptr_t(bi) << 8) ^ si;
}

zd_OBJ* Queries::levelObjectOf(u32 objectKey) {
    if (!objects_ || !motion_) return nullptr;
    // A level object the world runs (one with a gamecode instance), else a stand-in of it
    for (const auto& up : objects_->all())
        if (up->zd_level && !up->destroyed && up->key() == objectKey) return up.get();
    std::unique_ptr<obj::GameObject>& o = levelObjectsByKey_[objectKey];
    if (!o) {
        o = std::make_unique<obj::GameObject>(*objects_, objectKey, false);
        if (const core::Mat4* m = motion_->objectTransform(objectKey)) o->matrix = *m;
        o->initMatrix = o->matrix;
    }
    return o.get();
}

zd_OBJ* Queries::levelObjectOf(const cob::Instance& inst) {
    if (!objects_) return nullptr;
    if (inst.zd_followsObject)
        for (const auto& up : objects_->all())
            if (up->zd_level && !up->destroyed && up->key() == inst.objectKey) return up.get();
    std::unique_ptr<obj::GameObject>& o = levelObjects_[&inst];
    if (!o) {
        o = std::make_unique<obj::GameObject>(*objects_, inst.objectKey, false);
        o->matrix = inst.matrix.toMat4();
        o->initMatrix = o->matrix;
    }
    return o.get();
}

bool Queries::motionSurface(Hit& h, core::Vec3 from, core::Vec3 delta, u64 mask, core::Vec3* point) const {
    h.material = 0;
    h.gameMaterial = 0;
    motion::World::Hit m;
    if (!motion_ || !motion_->rayCast(from, delta, mask, m)) return false;
    h.material = m.soundMaterial;      // 0x645540
    h.gameMaterial = m.gameMaterial;   // 0x645280
    if (point) *point = m.point;
    return true;
}

void Queries::rayCast(const Cast& c) {
    // [I] The library's ray (0x7336A0) isn't reimplemented: a stand-in with the hits nearest first,
    // at most maxHits (docs/deviations.md T8, T16, T37):
    std::vector<Hit> out;
    const f32 length = std::sqrt(core::dot(c.delta, c.delta));
    auto ignoredKey = [&](u32 key) { return std::find(c.ignored.begin(), c.ignored.end(), key) != c.ignored.end(); };
    // The level objects whose collision objects follow a run-time object (a door, a commode): their
    // MOTION bodies move with it, so the static stand-in can't place them (their COBs stand in)
    std::vector<u32> moving;
    if (collision_)
        for (const cob::Instance& i : collision_->instances)
            if (i.zd_followsObject) moving.push_back(i.objectKey);
    auto movingKey = [&](u32 key) { return std::find(moving.begin(), moving.end(), key) != moving.end(); };
    // - the level's static MOTION bodies (motion/world.h), when the stand-in holds the whole of an
    //   object's (every shape a mesh it read): every triangle the ray crosses from its front, one hit
    //   each (0x8881A0, docs/formats/motion_library.md 9.3), on the shapes whose query flags answer
    //   the mask (9.2): the bullets' 0x50801 and the default 0x52801 see the render meshes (group 7,
    //   0x55) and pass the LD surfaces (group 0, 0xAA) the DYNs walk on (docs/formats/motion.md
    //   3.1); the hit's point, its triangle's normal, surface and game material; its object the
    //   level object's (levelObjectOf)
    if (motion_) {
        std::vector<motion::World::Hit> hits;
        motion_->rayCastEach(c.origin, c.delta, c.mask,
                             [&](u32 key) { return motion_->objectWhole(key) && !movingKey(key) && !ignoredKey(key); }, hits);
        for (const motion::World::Hit& m : hits) {
            Hit h;
            h.level = true;
            h.position = m.point;
            h.normal = m.normal;
            h.distance = m.fraction * length;
            h.material = m.soundMaterial;
            h.gameMaterial = m.gameMaterial;
            h.object = levelObjectOf(m.objectKey);
            h.shape = reinterpret_cast<uintptr_t>(m.shape);  // (the shape, as the library's +0xC)
            out.push_back(h);
        }
    }
    // - the collision objects stand in for the other bodies (T8): a level object whose MOTION the
    //   stand-in doesn't hold whole (none, or shapes other than meshes), and a level object that
    //   moves; each instance with its nearest front-facing crossing; their query flags pick what it
    //   sees: the COB of a level object that moves (a door's commode, linked to its run-time object)
    //   is passed when the object's MOTION mesh shapes are known and none answers the ray's mask
    //   (the commodes' groups 0 and 13 never answer an interaction's mask 1; docs/gpe/commodes.md).
    //   Of instances crossed at the same distance, the last in the world's order first. Each hit's
    //   surface and game material are those of the first MOTION mesh triangle the ray itself
    //   crosses from the previous COB hit (from the origin for the first; motionSurface, the
    //   capsule sweep's reading); its point stays the COB's [I]; its object the level object's
    //   (levelObjectOf)
    if (collision_) {
        std::vector<u32> ignored = c.ignored;
        if (motion_)
            for (const cob::Instance& i : collision_->instances) {
                u64 flags = 0;
                if (i.zd_followsObject ? motion_->objectQueryFlags(i.objectKey, flags) && !(flags & c.mask)
                                       : motion_->objectWhole(i.objectKey))
                    ignored.push_back(i.objectKey);
            }
        std::vector<cob::World::RayHit> cobs;
        collision_->rayCastEach(c.origin, c.delta, cobs, &ignored);
        std::reverse(cobs.begin(), cobs.end());
        std::stable_sort(cobs.begin(), cobs.end(),
                         [](const cob::World::RayHit& a, const cob::World::RayHit& b) { return a.fraction < b.fraction; });
        f32 from = 0.0f;
        for (const cob::World::RayHit& r : cobs) {
            Hit h;
            h.position = r.point;
            h.normal = r.normal;
            h.distance = r.fraction * length;
            h.object = levelObjectOf(*r.cob);
            h.level = true;
            motionSurface(h, c.origin + c.delta * from, c.delta * (1.0f - from), c.mask, nullptr);
            from = r.fraction;
            out.push_back(h);
        }
    }
    // - the run-time objects' bodies (bodyShapesEach) as the capsule sweep sees them: each capsule
    //   or sphere where the ray first comes within its radius (zd_RaySegment: none for one the ray
    //   starts in, as the library's rays); of a COB and a body at the same distance, the COB first
    //   (the library puts the later-found first: which one it finds first isn't traced)
    bodyShapesEach(c, [&](const obj::GameObject& o, size_t mi, size_t bi, size_t si, const motion::Shape& s, core::Vec3 q0,
                          core::Vec3 q1) {
        zd_CapsuleContact k;
        if (!zd_RaySegment(c.origin, c.delta, q0, q1, s.radius, k)) return;
        Hit h;
        const core::Vec3 d = k.onCapsule - k.onTarget;
        const core::Vec3 n = core::dot(d, d) > 0.0f ? core::normalize(d) : core::Vec3{0, 0, 1};
        h.position = k.onTarget + n * s.radius;
        h.normal = n;
        h.distance = k.time * length;
        bodyHitSet(h, o, mi, bi, si, s);
        out.push_back(h);
    });
    std::stable_sort(out.begin(), out.end(), [](const Hit& a, const Hit& b) { return a.distance < b.distance; });
    c.result->hit = !out.empty();
    // (room for no hit, the zombies' lines of sight: whether it hit only)
    if (out.size() > size_t(std::max(0, c.maxHits))) out.resize(size_t(std::max(0, c.maxHits)));
    c.result->hits = std::move(out);
}

void Queries::zd_QueriesRun(i32 context) {
    for (const Cast& c : queued_) {
        if (c.context != context || !c.world || c.world->index != 0 || c.maxHits < 0) continue;
        if (c.capsule) {
            if (c.maxHits >= 1) capsuleCast(c);
            continue;
        }
        if (c.radius < 0.0f) {
            rayCast(c);
            continue;
        }
        if (!collision_) continue;
        // [I] The sweep's mask isn't tested: the stand-in's collision objects answer every mask
        cob::World::RayHit hit;
        if (!collision_->sphereCast(c.origin, c.delta, c.radius, hit, &c.ignored)) continue;
        c.result->hit = true;
        if (c.maxHits < 1) continue;  // (room for no hit: whether it hit only)
        Hit h;
        h.level = true;
        h.position = hit.point;
        h.normal = hit.normal;
        h.distance = hit.fraction * std::sqrt(core::dot(c.delta, c.delta));
        c.result->hits.push_back(h);
    }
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
