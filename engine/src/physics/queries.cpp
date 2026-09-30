#include "physics/queries.h"

#include <algorithm>

#include "cob/cob.h"
#include "motion/collision_group.h"
#include "motion/world.h"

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

struct Queries::Params final : zd_QueryParams {
    void zd_Commit() override {}
    // (the objects' bodies are MOTION's; the collision objects rays hit here belong to none, nor do
    // the level's static bodies the surfaces come from)
    void zd_IgnoreObject(zd_OBJ* object) override { ignored.push_back(object); }
    std::vector<zd_OBJ*> ignored;
    u64 mask = motion::kDefaultQueryMask;  // +0x10 (0x6400A0)
};

struct Queries::Hit final : zd_CastHit {
    // [I] The surface of the MOTION stand-in's hit on the same segment (motion/world.h), 0 when it
    // hits nothing; the object: the level's objects aren't run-time objects, so none.
    u32 zd_MaterialGet() const override { return material; }
    zd_OBJ* zd_ObjectGet() const override { return nullptr; }
    u32 material = 0;
};

struct Queries::Result final : zd_Result {
    i32 zd_CountGet() const override { return i32(hits.size()); }
    const zd_CastHit* zd_HitGet(i32 i) const override {
        return i >= 0 && size_t(i) < hits.size() ? &hits[size_t(i)] : nullptr;
    }
    std::vector<Hit> hits;
};

struct Queries::Cast {
    i32 context = 0;
    zd_World* world = nullptr;
    core::Vec3 origin, delta;
    i32 maxHits = 0;
    u64 mask = 0;
    Result* result = nullptr;
};

Queries::Queries() = default;
Queries::~Queries() = default;

zd_World* Queries::zd_WorldGet(i32 index) { return index >= 0 && index < 2 ? &g_worlds[index] : nullptr; }

zd_Result* Queries::zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits, zd_QueryParams* params) {
    auto* result = new Result;
    const Ray& r = *static_cast<Ray*>(ray);
    const u64 mask = params ? static_cast<Params*>(params)->mask : motion::kDefaultQueryMask;
    queued_.push_back({context, world, r.origin, r.delta, maxHits, mask, result});
    return result;
}

void Queries::zd_QueriesRun(i32 context) {
    for (const Cast& c : queued_) {
        if (c.context != context || !c.world || c.world->index != 0 || !collision_ || c.maxHits < 1) continue;
        cob::World::RayHit hit;
        if (!collision_->rayCast(c.origin, c.delta, hit)) continue;
        Hit h;
        h.position = hit.point;
        h.normal = hit.normal;
        motion::World::Hit m;
        if (motion_ && motion_->rayCast(c.origin, c.delta, c.mask, m)) h.material = m.soundMaterial;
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
zd_QueryParams* Queries::zd_QueryParamsNew() { return new Params; }
void Queries::zd_QueryParamsRelease(zd_QueryParams* params) { delete static_cast<Params*>(params); }

}  // namespace physics
