#include "MotionLibrary/Collision/collide_triangle_sphere.h"

#include "MotionLibrary/Collision/closest_point_triangle.h"

namespace LyN::MotionLibrary {

u32 collideTriangleSphere(V4 centre, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh, u32 key, Contact& out) {
    const V4 q = closestPointOnTriangle(centre, a, b, c);
    const V4 d = centre - q;
    const V4 dist2 = dot4(d, d);
    const f32 r2 = radius * radius;

    if (r2 < dist2.x && r2 < dist2.y && r2 < dist2.z) return 0;

    // The direction from the triangle to the centre, or the face's normal when the centre is on it
    const V4 face = cross4(b - c, c - a);
    V4 n = selectLess(-dist2, V4::splat(0.0f), d, face);
    n = (V4::splat(1.0f) / sqrt4(dot4(n, n))) * n;
    const V4 e = centre - n * V4::splat(radius);  // the sphere's deepest point
    const V4 gap = e - q;
    const f32 depth = sqrt4(dot4(gap, gap)).x;

    out.normal = mulRows(mesh.rotation(), n).xyz();
    out.separation = -depth;
    out.pointA = mesh.apply(q).xyz();
    out.featureId = 0;
    out.pointB = mesh.apply(e).xyz();
    out.key = key;

    return 1;
}

}  // namespace LyN::MotionLibrary
