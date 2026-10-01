#include "physics/queries.h"

#include <algorithm>
#include <cmath>

#include "cob/cob.h"
#include "motion/collision_group.h"
#include "motion/world.h"
#include "obj/game_object.h"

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
        origin = *o;
        delta = *d;
    }
    void zd_Commit() override {}
    core::Vec3 origin, delta;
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

struct Queries::Params final : zd_QueryParams {
    void zd_Commit() override {}
    // [I] The objects' bodies are MOTION's; the collision objects the casts hit here stand in for
    // them, so an ignored object's collision objects are left out (by its key)
    void zd_IgnoreObject(zd_OBJ* object) override {
        if (object) ignored.push_back(obj::GameObject::from(object)->key());
    }
    void zd_QueryMaskSet(u32 low, u32 high) override { mask = u64(low) | (u64(high) << 32); }
    std::vector<u32> ignored;
    u64 mask = motion::kDefaultQueryMask;  // +0x10 (0x6400A0)
};

struct Queries::Hit final : zd_CastHit {
    // [I] The surface of the MOTION stand-in's hit on the same segment (motion/world.h), 0 when it
    // hits nothing; the object: the level's collision objects aren't run-time objects, so none.
    u32 zd_MaterialGet() const override { return material; }
    zd_OBJ* zd_ObjectGet() const override { return nullptr; }
    u32 material = 0;
};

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
};

Queries::Queries() = default;
Queries::~Queries() = default;

zd_World* Queries::zd_WorldGet(i32 index) { return index >= 0 && index < 2 ? &g_worlds[index] : nullptr; }

zd_Result* Queries::zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits, zd_QueryParams* params) {
    auto* result = new Result;
    const Ray& r = *static_cast<Ray*>(ray);
    const Params* p = static_cast<Params*>(params);
    queued_.push_back({context, world, r.origin, r.delta, -1.0f, maxHits, p ? p->mask : motion::kDefaultQueryMask,
                       p ? p->ignored : std::vector<u32>{}, result});
    return result;
}

zd_Result* Queries::zd_CastSphereSweepWorld(i32 context, zd_World* world, zd_SphereSweep* sweep, i32 maxHits,
                                            zd_QueryParams* params) {
    auto* result = new Result;
    const Sweep& s = *static_cast<Sweep*>(sweep);
    const Params* p = static_cast<Params*>(params);
    queued_.push_back({context, world, s.origin, s.delta, s.radius, maxHits, p ? p->mask : motion::kDefaultQueryMask,
                       p ? p->ignored : std::vector<u32>{}, result});
    return result;
}

void Queries::zd_QueriesRun(i32 context) {
    for (const Cast& c : queued_) {
        if (c.context != context || !c.world || c.world->index != 0 || !collision_ || c.maxHits < 0) continue;
        cob::World::RayHit hit;
        if (c.radius < 0.0f) {
            // [I] A ray against the COBs stands in for one against MOTION's bodies (T8), whose query
            // flags pick what it sees: the COB of a level object that moves (a door's commode,
            // linked to its run-time object) is passed when the object's MOTION mesh shapes are
            // known and none answers the ray's mask (the commodes' groups 0 and 13 never answer an
            // interaction's mask 1; docs/gpe/commodes.md)
            std::vector<u32> ignored = c.ignored;
            if (motion_)
                for (const cob::Instance& i : collision_->instances) {
                    u64 flags = 0;
                    if (i.zd_followsObject && motion_->objectQueryFlags(i.objectKey, flags) && !(flags & c.mask))
                        ignored.push_back(i.objectKey);
                }
            if (!collision_->rayCast(c.origin, c.delta, hit, &ignored)) continue;
        } else {
            // [I] The sweep's mask isn't tested: the stand-in's collision objects answer every mask
            if (!collision_->sphereCast(c.origin, c.delta, c.radius, hit, &c.ignored)) continue;
        }
        c.result->hit = true;
        if (c.maxHits < 1) continue;  // (room for no hit: whether it hit only)
        Hit h;
        h.position = hit.point;
        h.normal = hit.normal;
        h.distance = hit.fraction * std::sqrt(core::dot(c.delta, c.delta));
        motion::World::Hit m;
        if (c.radius < 0.0f && motion_ && motion_->rayCast(c.origin, c.delta, c.mask, m)) h.material = m.soundMaterial;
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
zd_QueryParams* Queries::zd_QueryParamsNew() { return new Params; }
void Queries::zd_QueryParamsRelease(zd_QueryParams* params) { delete static_cast<Params*>(params); }

}  // namespace physics
