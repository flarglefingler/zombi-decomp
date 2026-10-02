#include "mot/shapes/shape_convex.h"

#include <algorithm>

namespace mot {

Aabb ShapeConvex::aabb(const Transform& w) const {
    // [I] the points' box through the transform (the hull's own 0x8F6450 isn't transcribed)
    if (points.empty()) return {w.t, w.t};
    Aabb b{w.apply(points[0]), w.apply(points[0])};
    for (const Vec3& p : points) {
        const Vec3 q = w.apply(p);
        b.min = {std::min(b.min.x, q.x), std::min(b.min.y, q.y), std::min(b.min.z, q.z)};
        b.max = {std::max(b.max.x, q.x), std::max(b.max.y, q.y), std::max(b.max.z, q.z)};
    }
    return b;
}

}  // namespace mot
