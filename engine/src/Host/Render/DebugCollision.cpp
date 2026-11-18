// The debug view of the live MOTION shapes (Renderer::setDynamicCollision, ZD_SHOW_COLLISION): the triangles of every
// dynamic body's shapes (boxes, convex hulls, triangle meshes, spheres and capsules), already in world space, coloured
// by what the body is (yellow dynamic, blue keyframed, grey disabled or not collidable). The static level geometry is
// drawn from COB instead, so a static body is left out. It is ours (the game has no such view); the vertices go to
// zd/debug/collision.metal through Render/Metal/Debug.mm.
#include "Render/DebugCollision.h"

#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/Shapes/Shapes.h"

namespace Host::Render {

namespace {

// The colours of the bodies' triangles (red, green, blue, alpha)
constexpr u8 kDynamicRed = 255;
constexpr u8 kDynamicGreen = 210;
constexpr u8 kDynamicBlue = 65;
constexpr u8 kOpaque = 255;
constexpr u8 kInactiveGrey = 128;  // a disabled body, or a shape that does not collide
constexpr u8 kKeyframedRed = 90;
constexpr u8 kKeyframedGreen = 210;
constexpr u8 kKeyframedBlue = 255;

// A box has 8 corners (bit 0 of the index is x's sign, bit 1 y's, bit 2 z's)
constexpr u32 kBoxCorners = 8;

// The tessellation of a sphere and of a capsule's caps: sides around the axis, rings from the equator to the pole
constexpr int kRoundSides = 12;
constexpr int kRoundRings = 4;

}  // namespace

std::vector<CollisionVertex> dynamicCollisionVertices(const LyN::MotionLibrary::World& world) {
    std::vector<CollisionVertex> vertices;
    for (const auto* entity : world.entities()) {
        for (const auto* body : entity->bodies()) {
            if (body->isStatic()) continue;  // static level geometry already comes from COB
            for (const auto& entry : body->entries()) {
                if (!entry.shape) continue;
                const auto transform = entry.transformIn(body->transform());
                u8 color[4]{kDynamicRed, kDynamicGreen, kDynamicBlue, kOpaque};
                if (!body->enabled() || !(entry.flags & LyN::MotionLibrary::ShapeEntry::Collidable)) {
                    color[0] = kInactiveGrey;
                    color[1] = kInactiveGrey;
                    color[2] = kInactiveGrey;
                } else if (body->keyframed()) {
                    color[0] = kKeyframedRed;
                    color[1] = kKeyframedGreen;
                    color[2] = kKeyframedBlue;
                }

                auto addTriangle = [&](Gear::Vec3 first, Gear::Vec3 second, Gear::Vec3 third) {
                    for (auto point : {first, second, third}) {
                        point = transform.apply(point);
                        vertices.push_back({{point.x, point.y, point.z}, {color[0], color[1], color[2], color[3]}});
                    }
                };

                const auto& shape = *entry.shape;
                switch (shape.type()) {
                    case LyN::MotionLibrary::Shape::kBox: {
                        const auto halfExtents = static_cast<const LyN::MotionLibrary::ShapeBox&>(shape).halfExtents;
                        Gear::Vec3 corners[kBoxCorners];
                        for (u32 i = 0; i < kBoxCorners; ++i) {
                            corners[i] = {i & 1 ? halfExtents.x : -halfExtents.x,
                                          i & 2 ? halfExtents.y : -halfExtents.y,
                                          i & 4 ? halfExtents.z : -halfExtents.z};
                        }

                        // The six faces, each as four corner indexes, drawn as two triangles
                        constexpr u32 faces[][4]{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4},
                                                 {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
                        for (const auto& face : faces) {
                            addTriangle(corners[face[0]], corners[face[1]], corners[face[2]]);
                            addTriangle(corners[face[0]], corners[face[2]], corners[face[3]]);
                        }

                        break;
                    }
                    case LyN::MotionLibrary::Shape::kConvex: {
                        const auto& hull = static_cast<const LyN::MotionLibrary::ShapeConvex&>(shape);
                        for (const auto& triangle : hull.triangles) {
                            addTriangle(hull.points[triangle.v[0]], hull.points[triangle.v[1]],
                                        hull.points[triangle.v[2]]);
                        }

                        break;
                    }
                    case LyN::MotionLibrary::Shape::kTriMesh: {
                        const auto& mesh = static_cast<const LyN::MotionLibrary::ShapeMesh&>(shape);
                        if (mesh.data) {
                            for (const auto& triangle : mesh.data->triangles()) {
                                const auto& points = mesh.data->points();
                                addTriangle(LyN::MotionLibrary::mul(points[triangle[0]], mesh.scale),
                                            LyN::MotionLibrary::mul(points[triangle[1]], mesh.scale),
                                            LyN::MotionLibrary::mul(points[triangle[2]], mesh.scale));
                            }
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

                        // Display tessellation only. Capsule cylinder axis is local Y (Shapes.h).
                        constexpr int sides = kRoundSides;
                        constexpr int rings = kRoundRings;
                        constexpr f32 pi = 3.14159265358979323846f;

                        auto point = [&](int half, int ring, int side) {
                            const f32 latitude = ring * (pi * .5f / rings), longitude = side * (2 * pi / sides);
                            const f32 ringRadius = radius * std::cos(latitude);
                            return Gear::Vec3{ringRadius * std::cos(longitude),
                                              half * (halfLength + radius * std::sin(latitude)),
                                              ringRadius * std::sin(longitude)};
                        };

                        for (int side = 0; side < sides; ++side) {
                            if (capsule) {
                                addTriangle(point(-1, 0, side), point(1, 0, side), point(1, 0, side + 1));
                                addTriangle(point(-1, 0, side), point(1, 0, side + 1), point(-1, 0, side + 1));
                            }

                            for (int half : {-1, 1}) {
                                for (int ring = 0; ring < rings; ++ring) {
                                    addTriangle(point(half, ring, side), point(half, ring + 1, side),
                                                point(half, ring, side + 1));
                                    if (ring + 1 < rings) {
                                        addTriangle(point(half, ring, side + 1), point(half, ring + 1, side),
                                                    point(half, ring + 1, side + 1));
                                    }
                                }
                            }
                        }

                        break;
                    }
                }
            }
        }
    }

    return vertices;
}

}  // namespace Host::Render
