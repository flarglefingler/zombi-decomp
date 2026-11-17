#include "Render/DebugCollision.h"

#include <cmath>
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/MotWorld.h"

namespace Host::Render {

std::vector<CollisionVertex> dynamicCollisionVertices(const LyN::MotionLibrary::World& world) {
    std::vector<CollisionVertex> vertices;
    for (const auto* entity : world.entities())
        for (const auto* body : entity->bodies()) {
            if (body->isStatic()) continue; // static level geometry already comes from COB
            for (const auto& entry : body->entries()) {
                if (!entry.shape) continue;
                const auto transform = entry.transformIn(body->transform());
                u8 color[4]{255, 210, 65, 255};
                if (!body->enabled() || !(entry.flags & LyN::MotionLibrary::ShapeEntry::Collidable))
                    color[0] = color[1] = color[2] = 128;
                else if (body->keyframed())
                    color[0] = 90, color[1] = 210, color[2] = 255;
                auto tri = [&](Gear::Vec3 a, Gear::Vec3 b, Gear::Vec3 c) {
                    for (auto p : {a, b, c}) {
                        p = transform.apply(p);
                        vertices.push_back({{p.x, p.y, p.z}, {color[0], color[1], color[2], color[3]}});
                    }
                };

                const auto& shape = *entry.shape;
                switch (shape.type()) {
                    case LyN::MotionLibrary::Shape::kBox: {
                        const auto h = static_cast<const LyN::MotionLibrary::ShapeBox&>(shape).halfExtents;
                        Gear::Vec3 corners[8];
                        for (u32 i = 0; i < 8; ++i)
                            corners[i] = {i & 1 ? h.x : -h.x, i & 2 ? h.y : -h.y, i & 4 ? h.z : -h.z};
                        constexpr u32 faces[][4]{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                                 {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
                        for (const auto& f : faces) {
                            tri(corners[f[0]], corners[f[1]], corners[f[2]]);
                            tri(corners[f[0]], corners[f[2]], corners[f[3]]);
                        }

                        break;
                    }
                    case LyN::MotionLibrary::Shape::kConvex: {
                        const auto& hull = static_cast<const LyN::MotionLibrary::ShapeConvex&>(shape);
                        for (const auto& t : hull.triangles)
                            tri(hull.points[t.v[0]], hull.points[t.v[1]], hull.points[t.v[2]]);
                        break;
                    }
                    case LyN::MotionLibrary::Shape::kTriMesh: {
                        const auto& mesh = static_cast<const LyN::MotionLibrary::ShapeMesh&>(shape);
                        if (mesh.data)
                            for (const auto& t : mesh.data->triangles()) {
                                const auto& p = mesh.data->points();
                                tri(LyN::MotionLibrary::mul(p[t[0]], mesh.scale),
                                    LyN::MotionLibrary::mul(p[t[1]], mesh.scale),
                                    LyN::MotionLibrary::mul(p[t[2]], mesh.scale));
                            }

                        break;
                    }
                    case LyN::MotionLibrary::Shape::kSphere:
                    case LyN::MotionLibrary::Shape::kCapsule: {
                        const bool capsule = shape.type() == LyN::MotionLibrary::Shape::kCapsule;
                        const f32 radius = capsule ? static_cast<const LyN::MotionLibrary::ShapeCapsule&>(shape).radius
                                                   : static_cast<const LyN::MotionLibrary::ShapeSphere&>(shape).radius;
                        const f32 halfLength =
                            capsule ? static_cast<const LyN::MotionLibrary::ShapeCapsule&>(shape).halfLength : 0;

                        // Display tessellation only. Capsule cylinder axis is local Y (shape_capsule.h).
                        constexpr int sides = 12, rings = 4;
                        constexpr f32 pi = 3.14159265358979323846f;
                        auto point = [&](int half, int ring, int side) {
                            const f32 a = ring * (pi * .5f / rings), b = side * (2 * pi / sides);
                            const f32 r = radius * std::cos(a);
                            return Gear::Vec3{r * std::cos(b), half * (halfLength + radius * std::sin(a)),
                                              r * std::sin(b)};
                        };

                        for (int side = 0; side < sides; ++side) {
                            if (capsule) {
                                tri(point(-1, 0, side), point(1, 0, side), point(1, 0, side + 1));
                                tri(point(-1, 0, side), point(1, 0, side + 1), point(-1, 0, side + 1));
                            }

                            for (int half : {-1, 1})
                                for (int ring = 0; ring < rings; ++ring) {
                                    tri(point(half, ring, side), point(half, ring + 1, side),
                                        point(half, ring, side + 1));
                                    if (ring + 1 < rings)
                                        tri(point(half, ring, side + 1), point(half, ring + 1, side),
                                            point(half, ring + 1, side + 1));
                                }
                        }

                        break;
                    }
                }
            }
        }

    return vertices;
}
}  // namespace Host::Render
