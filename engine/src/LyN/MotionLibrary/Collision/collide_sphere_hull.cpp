#include "MotionLibrary/Collision/collide_sphere_hull.h"

#include <bit>

#include "MotionLibrary/Collision/gjk_hull.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

u32 collideSphereHull(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const Frame fs = masked(pair.frameA), fh = masked(pair.frameB);  // 0x926F30
    const V4 one = V4::splat(1.0f);                                   // 0xD25210
    const V4 r = V4::splat(sphere.radius);
    const V4 c = fs.t;

    // 0x926BC0: the GJK distance from the hull to the centre; none beyond the radius
    const GjkResult g = gjkHullPoint(fh, hull, c, 0x10);
    if (r.x < g.distance.x) return 0;
    Contact& k = out[0];
    k.featureId = 0;
    k.key = 0xFFFF0000u;
    if (std::bit_cast<f32>(0x34000000u) < g.distance.x) {  // 0xCB37A0: FLT_EPSILON
        // 0x926CCA: apart: the normal from the centre to the hull's point
        const V4 d = g.onA - g.onB;
        const V4 n = (one / sqrt4(dot4(d, d))) * d;
        k.normal = n.xyz();
        k.separation = (g.distance - r).x;
        k.pointA = (n * r + c).xyz();
        k.pointB = g.onA.xyz();

        return 1;
    }

    // 0x926D6A: the centre inside: the hull's face it's least deep behind (its plane in the world,
    // the depth −(c·n − d); the first of equals), the normal into that face
    const Polytope& poly = hull.polytope();
    f32 best = std::bit_cast<f32>(0x7F7FFFFFu);  // 0xCB2290: FLT_MAX
    V4 bestN{};

    for (u32 i = 0; i < poly.faceCount; i++) {
        const PolytopeFace& pf = poly.faces[i];
        const V4 n = mulRows(fh.rotation(), V4::from(pf.normal));
        const f32 d = dot3(n, fh.t) + pf.offset;
        const f32 depth = -(dot3(c, n) - d);

        if (depth < best) {
            best = depth;
            bestN = n;
        }
    }

    k.normal = (-bestN).xyz();
    k.separation = -(best + r.x);
    k.pointA = ((-r) * bestN + c).xyz();
    k.pointB = (bestN * V4::splat(best) + c).xyz();

    return 1;
}

}  // namespace LyN::MotionLibrary
