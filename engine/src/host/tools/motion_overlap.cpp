#include "tools/motion_overlap.h"

#include <cstdio>
#include <memory>
#include <vector>

#include "mot/body.h"
#include "mot/entity.h"
#include "mot/material.h"
#include "mot/queries/world_query.h"
#include "mot/shapes/mesh_data.h"
#include "mot/shapes/shape_box.h"
#include "mot/shapes/shape_capsule.h"
#include "mot/shapes/shape_mesh.h"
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
    filter.ignored.clear();

    // The box queries (0x881160 -> 0x880AC0, physics::Interface vt+0xB4): the same shapes, the box at
    // `at` with half extents `h` (the engine's queries are axis-aligned)
    auto boxAt = [&](core::Vec3 at, core::Vec3 h, u32 max = 16) {
        mot::Transform frame;
        frame.t = at;
        return mot::overlapBoxWorld(world, frame, h, max, filter);
    };
    check("box on sphere", boxAt({1.2f, 0, 0}, {0.5f, 0.5f, 0.5f}), false, 0);
    check("box touching sphere", boxAt({1.0f, 0, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box on box", boxAt({3.9f, 0, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box beside box", boxAt({4.2f, 0, 0}, {0.1f, 0.5f, 0.5f}), false, 0);
    check("box on capsule", boxAt({6, 1.7f, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box over all three", boxAt({3, 0, 0}, {4, 1, 1}), true, 3);
    check("box limit", boxAt({3, 0, 0}, {4, 1, 1}, 2), true, 2);
    check("box any", boxAt({3, 0, 0}, {4, 1, 1}, 0), true, 0);
    filter.any = 0;
    check("box mask", boxAt({3, 0, 0}, {4, 1, 1}), false, 0);
    filter.any = ~0ull;
    filter.ignored.push_back(&entity);
    check("box ignored", boxAt({3, 0, 0}, {4, 1, 1}), false, 0);
    filter.ignored.clear();
    // Against a given list of bodies (vt+0xB0, 0x8812B0): only that body, whatever else is in the world
    {
        mot::Transform frame;
        frame.t = {3, 0, 0};
        const std::vector<mot::Body*> list{&body};
        check("box on its body", mot::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), true, 0);
        frame.t = {30, 0, 0};
        check("box off its body", mot::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), false, 0);
    }

    // A mesh (the box-mesh pair, 0x908860 -> 0x91EE90): a square of two triangles in the mesh's z = 0
    // plane, the body turned a quarter (the plane at x = 20) and the mesh scaled (2, 2, 1)
    {
        mot::Entity meshEntity("mesh");
        mot::Body meshBody(mot::Body::Static);
        std::vector<core::Vec3> points = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
        auto data = std::make_shared<mot::MeshData>(points, std::vector<u16>{0, 1, 2, 0, 2, 3});
        auto mesh = std::make_unique<mot::ShapeMesh>(data);
        mesh->scale = {2, 2, 1};
        mot::Material tagged;
        tagged.queriesFlags = 0x2;
        mesh->triangleMaterials = {&tagged};
        mesh->triangleMaterial = {0, 0};
        meshBody.addShape(std::move(mesh), mot::Transform{});
        mot::Transform turned;
        turned.x = {0, 0, 1};
        turned.y = {0, 1, 0};
        turned.z = {-1, 0, 0};
        turned.t = {20, 0, 0};
        meshBody.setTransform(turned);
        meshEntity.addBody(meshBody);
        world.addEntity(meshEntity);
        check("mesh crossed", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), true, 1);
        check("mesh beside", boxAt({20.3f, 0, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh past its edge", boxAt({20.0f, 2.3f, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh at its corner", boxAt({20.0f, 1.9f, 1.9f}, {0.25f, 0.25f, 0.25f}), true, 1);
        // The sphere-mesh pair (0x91CF20, the sphere-then-mesh order's wrapper at 0x908DC9): the same
        // plane, the sphere's centre against the nearest point of a triangle (0x8CB7D0)
        auto sphereAt = [&](core::Vec3 at, f32 radius) { return mot::overlapSphereWorld(world, at, radius, 16, filter); };
        check("mesh sphere crossed", sphereAt({20.2f, 0, 0}, 0.25f), true, 1);
        check("mesh sphere beside", sphereAt({20.3f, 0, 0}, 0.25f), false, 0);
        check("mesh sphere behind", sphereAt({19.8f, 0, 0}, 0.25f), true, 1);
        check("mesh sphere past its edge", sphereAt({20.0f, 2.3f, 0}, 0.25f), false, 0);
        check("mesh sphere at its corner", sphereAt({20.0f, 2.1f, 2.1f}, 0.25f), true, 1);
        check("mesh sphere off its corner", sphereAt({20.0f, 2.2f, 2.2f}, 0.25f), false, 0);
        filter.materialAny = 0x1;
        check("mesh material masked", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh sphere material masked", sphereAt({20.2f, 0, 0}, 0.25f), false, 0);
        filter.materialAny = 0x2;
        filter.materialAll = 0x2;
        check("mesh material kept", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), true, 1);
        check("mesh sphere material kept", sphereAt({20.2f, 0, 0}, 0.25f), true, 1);
        filter.materialAny = ~0u;
        filter.materialAll = 0;
        world.removeEntity(meshEntity);
        meshEntity.removeBody(meshBody);
    }
    world.removeEntity(entity);
    entity.removeBody(body);
    return failures ? 1 : 0;
}

}  // namespace tools
