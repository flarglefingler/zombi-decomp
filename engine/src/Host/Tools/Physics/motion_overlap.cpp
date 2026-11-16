#include "Tools/Physics/motion_overlap.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <vector>

#include "MotionLibrary/body.h"
#include "MotionLibrary/Collision/collision_pair.h"
#include "MotionLibrary/Collision/overlap_tests.h"
#include "MotionLibrary/Entity.h"
#include "MotionLibrary/material.h"
#include "MotionLibrary/Queries/world_query.h"
#include "MotionLibrary/Shapes/mesh_data.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/world.h"

namespace Host::Tools {

int motionOverlapCheck() {
    LyN::MotionLibrary::World world("overlap check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body body(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeSphere>(0.5f), at);
    at.t = {3, 0, 0};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(Gear::Vec3{0.5f, 0.5f, 0.5f}), at);
    at.t = {6, 0, 0};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);
    int failures = 0;
    auto check = [&](const char* name, const LyN::MotionLibrary::QueryResult& result, bool hit, size_t count) {
        const bool ok = result.hit == hit && result.hits.size() == count;
        std::printf("overlap %s: hit %d count %zu %s\n", name, int(result.hit), result.hits.size(), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    LyN::MotionLibrary::QueryFilter filter;
    check("sphere tangent", LyN::MotionLibrary::overlapSphereWorld(world, {1, 0, 0}, 0.5f, 16, filter), true, 1);
    check("sphere outside", LyN::MotionLibrary::overlapSphereWorld(world, {1.01f, 0, 0}, 0.5f, 16, filter), false, 0);
    check("box corner outside", LyN::MotionLibrary::overlapSphereWorld(world, {3.9f, .9f, 0}, 0.5f, 16, filter), false,
          0);
    check("box face", LyN::MotionLibrary::overlapSphereWorld(world, {3.8f, 0, 0}, 0.5f, 16, filter), true, 1);
    check("capsule end", LyN::MotionLibrary::overlapSphereWorld(world, {6, 1.7f, 0}, 0.5f, 16, filter), true, 1);
    check("multi shape", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), true, 3);
    check("limit", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 2, filter), true, 2);
    check("any", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 0, filter), true, 0);
    filter.any = 0;
    check("mask", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.any = ~0ull;
    filter.materialAny = 0;
    check("material", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.materialAny = ~0u;
    filter.ignored.push_back(&entity);
    check("ignored", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 16, filter), false, 0);
    filter.ignored.clear();

    // The box queries (0x881160 -> 0x880AC0, physics::Interface vt+0xB4): the same shapes, the box at
    // `at` with half extents `h` (the engine's queries are axis-aligned)
    auto boxAt = [&](Gear::Vec3 at, Gear::Vec3 h, u32 max = 16) {
        LyN::MotionLibrary::Transform frame;
        frame.t = at;
        return LyN::MotionLibrary::overlapBoxWorld(world, frame, h, max, filter);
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
        LyN::MotionLibrary::Transform frame;
        frame.t = {3, 0, 0};
        const std::vector<LyN::MotionLibrary::Body*> list{&body};
        check("box on its body", LyN::MotionLibrary::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), true, 0);
        frame.t = {30, 0, 0};
        check("box off its body", LyN::MotionLibrary::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), false, 0);
    }

    // A mesh (the box-mesh pair, 0x908860 -> 0x91EE90): a square of two triangles in the mesh's z = 0
    // plane, the body turned a quarter (the plane at x = 20) and the mesh scaled (2, 2, 1)
    {
        LyN::MotionLibrary::Entity meshEntity("mesh");
        LyN::MotionLibrary::Body meshBody(LyN::MotionLibrary::Body::kStatic);
        std::vector<Gear::Vec3> points = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
        auto data = std::make_shared<LyN::MotionLibrary::MeshData>(points, std::vector<u16>{0, 1, 2, 0, 2, 3});
        auto mesh = std::make_unique<LyN::MotionLibrary::ShapeMesh>(data);

        mesh->scale = {2, 2, 1};
        LyN::MotionLibrary::Material tagged;
        tagged.queriesFlags = 0x2;
        mesh->triangleMaterials = {&tagged};
        mesh->triangleMaterial = {0, 0};
        meshBody.addShape(std::move(mesh), LyN::MotionLibrary::Transform{});
        LyN::MotionLibrary::Transform turned;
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
        auto sphereAt = [&](Gear::Vec3 at, f32 radius) {
            return LyN::MotionLibrary::overlapSphereWorld(world, at, radius, 16, filter);
        };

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

// The freeze of the user's live play (a burning zombie's ragdoll body whose box is centred at (-311.32, 113.96, NaN), the
// query of PhysicsBody::ignoreOverlappedBodies): the world has capsules, one at that place and one at the origin, and a box
// query is made at a centre with a NaN or infinite lane. MPR's loops (box-capsule, 0x91ACF0) never end on it in the exe
// (every one of its tests is a CMPLEPS / CMPLTPS, false on a NaN, and it has no counter); with deviation 15's guard it
// ends with no overlap, and a finite query at the same places still hits
int motionNonFiniteCheck() {
    LyN::MotionLibrary::World world("non-finite check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body body(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    at.t = {-311.32f, 113.96f, 6.0f};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);
    int failures = 0;
    LyN::MotionLibrary::QueryFilter filter;
    auto query = [&](const char* name, Gear::Vec3 centre, Gear::Vec3 half, bool hit) {
        LyN::MotionLibrary::Transform frame;
        frame.t = centre;
        std::printf("non-finite query %s: ", name);
        std::fflush(stdout);
        const LyN::MotionLibrary::QueryResult result =
            LyN::MotionLibrary::overlapBoxWorld(world, frame, half, 16, filter);
        const bool ok = result.hit == hit;
        std::printf("hit %d %s\n", int(result.hit), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    const f32 nan = std::numeric_limits<f32>::quiet_NaN(), inf = std::numeric_limits<f32>::infinity();
    const Gear::Vec3 half{0.5f, 0.5f, 0.5f};
    query("finite box on the capsule", {0, 0.4f, 0}, half, true);
    query("finite box on the far capsule", {-311.32f, 113.96f, 6.2f}, half, true);
    query("centre z NaN (the freeze's)", {-311.32f, 113.96f, nan}, half, false);
    query("centre z NaN at the capsule", {0, 0, nan}, half, false);
    query("centre x NaN at the capsule", {nan, 0, 0}, half, false);
    query("centre y infinite at the capsule", {0, inf, 0}, half, false);
    query("half extent NaN by the capsule", {0, 0.4f, 0}, {nan, 0.5f, 0.5f}, false);
    query("finite box on the capsule again", {0, 0.4f, 0}, half, true);
    world.removeEntity(entity);
    entity.removeBody(body);

    return failures ? 1 : 0;
}

namespace {

// A repeatable draw (a 64-bit LCG), uniform in [lo, hi)
struct Draw {
    u64 state = 0x2545F4914F6CDD1Dull;
    f32 next(f32 lo, f32 hi) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return lo + f32((state >> 40) & 0xFFFFFF) / 16777216.0f * (hi - lo);
    }
};

// A random frame: the rotation of a unit quaternion drawn from four values, the translation within `reach`
LyN::MotionLibrary::Transform randomFrame(Draw& d, f32 reach) {
    f32 q[4], n = 0;
    do {
        n = 0;
        for (f32& c : q) {
            c = d.next(-1.0f, 1.0f);
            n += c * c;
        }
    } while (n < 0.05f || n > 1.0f);
    const f32 inv = 1.0f / std::sqrt(n), w = q[0] * inv, x = q[1] * inv, y = q[2] * inv, z = q[3] * inv;
    LyN::MotionLibrary::Transform t;
    t.x = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    t.y = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    t.z = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    t.t = {d.next(-reach, reach), d.next(-reach, reach), d.next(-reach, reach)};

    return t;
}

std::unique_ptr<LyN::MotionLibrary::ShapeConvex> randomHull(Draw& d) {
    std::vector<Gear::Vec3> points;
    for (int i = 0; i < 10; i++) points.push_back({d.next(-1.5f, 1.5f), d.next(-1.0f, 1.0f), d.next(-2.0f, 2.0f)});
    return LyN::MotionLibrary::ShapeConvex::build(points.data(), u32(points.size()), 0.03f);
}

}  // namespace

int motionMprSweep() {
    Draw d;
    std::vector<std::unique_ptr<LyN::MotionLibrary::ShapeConvex>> hulls;
    while (hulls.size() < 12)
        if (auto h = randomHull(d)) hulls.push_back(std::move(h));
    LyN::MotionLibrary::ShapeBox box({0.6f, 0.4f, 1.1f});
    LyN::MotionLibrary::ShapeCapsule capsule(0.5f, 0.9f);
    LyN::MotionLibrary::ShapeSphere sphere(0.7f);

    // Which shape each side of a pair kind is: 0 the box, 1 the capsule, 2 the sphere, 3 a hull (the draw's index)
    struct Kind {
        const char* name;
        int a, b;
    };

    const Kind kinds[] = {
        {"box-capsule", 0, 1}, {"box-hull", 0, 3}, {"capsule-hull", 1, 3}, {"sphere-hull", 2, 3}, {"hull-hull", 3, 3}};
    auto shapeOf = [&](int which, int i) -> const LyN::MotionLibrary::Shape* {
        switch (which) {
            case 0:
                return &box;
            case 1:
                return &capsule;
            case 2:
                return &sphere;
            default:
                return hulls[size_t(i) % hulls.size()].get();
        }
    };
    constexpr int kPairs = 6000;
    for (const Kind& kind : kinds) {
        int hits = 0;
        for (int i = 0; i < kPairs; i++) {
            const LyN::MotionLibrary::Transform fa = randomFrame(d, 0.0f), fb = randomFrame(d, 3.0f);
            LyN::MotionLibrary::CollisionPair pair{LyN::MotionLibrary::Frame::from(fa),
                                                   LyN::MotionLibrary::Frame::from(fb),
                                                   shapeOf(kind.a, i),
                                                   shapeOf(kind.b, i * 7 + 3),
                                                   false,
                                                   false};

            if (LyN::MotionLibrary::overlapShapes(pair)) ++hits;
        }

        std::printf("mpr sweep %s: %d pairs, %d overlaps\n", kind.name, kPairs, hits);
    }

    return 0;
}

}  // namespace Host::Tools
