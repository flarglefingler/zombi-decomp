#include "MotionLibrary/Collision/gjk_hull.h"

#include "MotionLibrary/Shapes/ShapeConvex.h"

namespace LyN::MotionLibrary {

namespace {

// The hull's vertex furthest along −d: −d into the hull's frame (each row's products summed
// (y + x) + z), the support map's vertex (0x8F6920 -> 0x8F6720), into the world
struct HullSide {
    const Frame& frame;
    const ShapeConvex& hull;

    V4 vertex(u32 i) const { return frame.apply(V4::from(hull.points[i])); }
    u32 along(V4 dir) const {
        const V4 local = rowDots(frame.rotation(), -dir);
        return hull.supportMap.support(hull.points.data(), u32(hull.points.size()), local.xyz());
    }
};

// 0x89ED50's supports
struct HullPointSupport {
    HullSide hull;
    V4 point;

    GjkPoint first() const { return {0, 0, hull.vertex(0), point}; }
    GjkPoint along(V4 dir) const {
        // 0x89EF78
        const u32 i = hull.along(dir);
        return {i, 0, hull.vertex(i), point};
    }
};

// 0x8A1220's supports
struct HullSegmentSupport {
    HullSide hull;
    const V4* segment;

    GjkPoint first() const { return {0, 0, hull.vertex(0), segment[0]}; }
    GjkPoint along(V4 dir) const {
        // 0x8A145D
        const u32 i = hull.along(dir);
        const u32 end = 0.0f < dot3(segment[1] - segment[0], dir) ? 1u : 0u;
        return {i, end, hull.vertex(i), segment[end]};
    }
};

}  // namespace

GjkResult gjkHullPoint(const Frame& frame, const ShapeConvex& hull, V4 point, i32 maxIterations) {
    // 0x89ED50
    return runGjk(HullPointSupport{{frame, hull}, point}, maxIterations);
}

GjkResult gjkHullSegment(const Frame& frame, const ShapeConvex& hull, const V4 segment[2], i32 maxIterations) {
    // 0x8A1220
    return runGjk(HullSegmentSupport{{frame, hull}, segment}, maxIterations);
}

}  // namespace LyN::MotionLibrary
