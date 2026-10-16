#include "tools/motion_overlap.h"

#include <cstdio>
#include <memory>

#include "mot/body.h"
#include "mot/entity.h"
#include "mot/material.h"
#include "mot/queries/world_query.h"
#include "mot/shapes/shape_box.h"
#include "mot/shapes/shape_capsule.h"
#include "mot/shapes/shape_sphere.h"
#include "mot/world.h"

namespace tools {

int motionOverlapCheck() {
    mot::World world("overlap check");
    mot::Entity entity("shapes");
    mot::Body body(mot::Body::Static);
    mot::Transform at;
    body.addShape(std::make_unique<mot::ShapeSphere>(0.5f), at);
    at.t = {3, 0, 0};
    body.addShape(std::make_unique<mot::ShapeBox>(core::Vec3{0.5f, 0.5f, 0.5f}), at);
    at.t = {6, 0, 0};
    body.addShape(std::make_unique<mot::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);
    int failures = 0;
    auto check = [&](const char* name, const mot::QueryResult& result, bool hit, size_t count) {
        const bool ok = result.hit == hit && result.hits.size() == count;
        std::printf("overlap %s: hit %d count %zu %s\n", name, int(result.hit), result.hits.size(), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };
    mot::QueryFilter filter;
    check("sphere tangent", mot::overlapSphereWorld(world, {1, 0, 0}, 0.5f, 16, filter), true, 1);
    check("sphere outside", mot::overlapSphereWorld(world, {1.01f, 0, 0}, 0.5f, 16, filter), false, 0);
    check("box corner outside", mot::overlapSphereWorld(world, {3.9f, .9f, 0}, 0.5f, 16, filter), false, 0);
    check("box face", mot::overlapSphereWorld(world, {3.8f, 0, 0}, 0.5f, 16, filter), true, 1);
    check("capsule end", mot::overlapSphereWorld(world, {6, 1.7f, 0}, 0.5f, 16, filter), true, 1);
    check("multi shape", mot::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), true, 3);
    check("limit", mot::overlapSphereWorld(world, {3, 0, 0}, 4, 2, filter), true, 2);
    check("any", mot::overlapSphereWorld(world, {3, 0, 0}, 4, 0, filter), true, 0);
    filter.any = 0;
    check("mask", mot::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.any = ~0ull;
    filter.materialAny = 0;
    check("material", mot::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.materialAny = ~0u;
    filter.ignored.push_back(&entity);
    check("ignored", mot::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    world.removeEntity(entity);
    entity.removeBody(body);
    return failures ? 1 : 0;
}

}  // namespace tools
