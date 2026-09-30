#include "physics/queries.h"

#include <algorithm>

#include "cob/cob.h"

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
    // (the objects' bodies are MOTION's; the collision objects rays hit here belong to none)
    void zd_IgnoreObject(zd_OBJ* object) override { ignored.push_back(object); }
    std::vector<zd_OBJ*> ignored;
};

struct Queries::Result final : zd_Result {
    i32 zd_CountGet() const override { return i32(hits.size()); }
    const zd_CastHit* zd_HitGet(i32 i) const override {
        return i >= 0 && size_t(i) < hits.size() ? &hits[size_t(i)] : nullptr;
    }
    std::vector<zd_CastHit> hits;
};

struct Queries::Cast {
    i32 context = 0;
    zd_World* world = nullptr;
    core::Vec3 origin, delta;
    i32 maxHits = 0;
    Result* result = nullptr;
};

Queries::Queries() = default;
Queries::~Queries() = default;

zd_World* Queries::zd_WorldGet(i32 index) { return index >= 0 && index < 2 ? &g_worlds[index] : nullptr; }

zd_Result* Queries::zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits, zd_QueryParams*) {
    auto* result = new Result;
    const Ray& r = *static_cast<Ray*>(ray);
    queued_.push_back({context, world, r.origin, r.delta, maxHits, result});
    return result;
}

void Queries::zd_QueriesRun(i32 context) {
    for (const Cast& c : queued_) {
        if (c.context != context || !c.world || c.world->index != 0 || !collision_ || c.maxHits < 1) continue;
        cob::World::RayHit hit;
        if (collision_->rayCast(c.origin, c.delta, hit)) c.result->hits.push_back({hit.point, hit.normal});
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
