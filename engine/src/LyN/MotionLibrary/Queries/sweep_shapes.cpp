#include "MotionLibrary/Queries/sweep_shapes.h"

#include "MotionLibrary/Queries/sweep_convex.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

namespace {

// The shapes as their sweeps' A sides, in their own frames: a sphere its centre (0x8C6B37), a box
// the identity frame and its half extents (0x8BA8E0), a capsule its axis from (0, h, 0) to
// (0, −h, 0) (0x8BAE50), a hull the identity frame and the hull (0x8BB2B0)
template <class B>
bool sweepConvexShape(Vec3 dir, f32 length, const Shape& s, const B& b, f32 rB, ShapeHits* hits) {
    switch (s.type()) {
        case Shape::kSphere: {
            const Gjk::PointSide a{V4{}};
            return sweepConvex(dir, length, a, static_cast<const ShapeSphere&>(s).radius, s.hitMaterial(), b, rB, hits);
        }
        case Shape::kBox: {
            const Vec3 he = static_cast<const ShapeBox&>(s).halfExtents;
            const Gjk::BoxSide a{Frame{}, V4{he.x, he.y, he.z, 0.0f}};
            return sweepConvex(dir, length, a, 0.0f, s.hitMaterial(), b, rB, hits);
        }
        case Shape::kCapsule: {
            const auto& c = static_cast<const ShapeCapsule&>(s);
            const Gjk::SegmentSide a{V4{0.0f, c.halfLength, 0.0f, 0.0f}, V4{0.0f, -c.halfLength, 0.0f, 0.0f}};
            return sweepConvex(dir, length, a, c.radius, s.hitMaterial(), b, rB, hits);
        }
        case Shape::kConvex: {
            const Gjk::HullSide a{Frame{}, &static_cast<const ShapeConvex&>(s)};
            return sweepConvex(dir, length, a, 0.0f, s.hitMaterial(), b, rB, hits);
        }
        default:
            return false;
    }
}

}  // namespace

bool sweepSphereShape(const QueryRecord& q, const Shape& s, V4 centre, f32 radius, ShapeHits* hits) {
    // 0x8C6AF0, by the type less 2 (0x8C6C48's table)
    if (hits) hits->clear();
    if (s.type() == Shape::kTriMesh) return sweepSphereMesh(q, static_cast<const ShapeMesh&>(s), centre, radius, hits);
    const Gjk::PointSide b{centre};

    return sweepConvexShape(q.sphere.dir, q.sphere.length, s, b, radius, hits);
}

bool sweepCapsuleShape(const QueryRecord& q, const Shape& s, V4 p0, V4 p1, f32 radius, ShapeHits* hits) {
    // 0x8C6D50, by the type less 2 (0x8C6EA8's table)
    if (hits) hits->clear();
    if (s.type() == Shape::kTriMesh) return sweepCapsuleMesh(q, static_cast<const ShapeMesh&>(s), p0, p1, radius, hits);
    const Gjk::SegmentSide b{p0, p1};

    return sweepConvexShape(q.capsule.dir, q.capsule.length, s, b, radius, hits);
}

}  // namespace LyN::MotionLibrary
