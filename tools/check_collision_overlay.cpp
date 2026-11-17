// Host debug geometry checks; link against the built engine/core libraries (docs/engine.md, Debug environment variables).
#include <cassert>
#include <cmath>
#include <cstdio>
#include "Render/DebugCollision.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/MotWorld.h"

static void check(std::unique_ptr<mot::Shape> shape) {
    assert(shape);
    mot::World world("debug test");
    mot::Entity entity("prop");
    mot::RigidBody body;
    mot::Transform local;
    local.t = {2, 3, 4};
    body.setKeyframed(true); // permits the mesh's collision shape as well
    body.addShape(std::move(shape), local);
    body.entries()[0].flags |= mot::ShapeEntry::Collidable;
    mot::Transform frame;
    frame.x = {0, 1, 0}; frame.y = {-1, 0, 0}; frame.t = {10, 20, 30};
    body.setTransform(frame);
    entity.addBody(body);
    world.addEntity(entity);
    const auto vertices = render::dynamicCollisionVertices(world);
    assert(!vertices.empty() && vertices.size() % 3 == 0);
    core::Vec3 min{1e30f, 1e30f, 1e30f}, max{-1e30f, -1e30f, -1e30f};
    for (const auto& v : vertices) {
        min.x = std::min(min.x, v.position[0]); min.y = std::min(min.y, v.position[1]); min.z = std::min(min.z, v.position[2]);
        max.x = std::max(max.x, v.position[0]); max.y = std::max(max.y, v.position[1]); max.z = std::max(max.z, v.position[2]);
        assert(v.color[0] == 90 && v.color[1] == 210); // keyframed
    }
    const auto& entry = body.entries()[0];
    const auto bounds = entry.shape->aabb(entry.transformIn(frame));
    assert(core::length(min - bounds.min) < .0001f && core::length(max - bounds.max) < .0001f);
    frame.t.x += 7;
    body.setTransform(frame);
    const auto moved = render::dynamicCollisionVertices(world);
    assert(moved.size() == vertices.size());
    for (size_t i = 0; i < moved.size(); ++i) {
        assert(std::fabs(moved[i].position[0] - vertices[i].position[0] - 7) < .0001f);
        assert(moved[i].position[1] == vertices[i].position[1] && moved[i].position[2] == vertices[i].position[2]);
    }
    body.setEnabled(false);
    assert(render::dynamicCollisionVertices(world).front().color[0] == 128);
    world.removeEntity(entity);
    assert(render::dynamicCollisionVertices(world).empty());
    entity.removeBody(body);
}

int main() {
    check(std::make_unique<mot::ShapeBox>(core::Vec3{1, 2, 3}));
    check(std::make_unique<mot::ShapeSphere>(.5f));
    check(std::make_unique<mot::ShapeCapsule>(2, .5f));
    std::vector<core::Vec3> points;
    for (int i = 0; i < 8; ++i) points.push_back({i & 1 ? 1.f : -1.f, i & 2 ? 2.f : -2.f, i & 4 ? 3.f : -3.f});
    check(mot::ShapeConvex::build(points.data(), points.size(), .001f));
    std::vector<u16> indices{0,2,3,0,3,1,4,5,7,4,7,6,0,1,5,0,5,4,2,6,7,2,7,3,0,4,6,0,6,2,1,3,7,1,7,5};
    auto mesh = std::make_unique<mot::ShapeMesh>(std::make_shared<mot::MeshData>(points, indices));
    mesh->scale = {2, 3, 4};
    check(std::move(mesh));
    std::puts("PASS: five shape types, local/body transforms, live movement, disabled bodies, removal");
}
