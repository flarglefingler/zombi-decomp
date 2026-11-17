#include "MotionLibrary/Collision/CollideSphere.h"

#include <cmath>
#include <bit>

#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

// CollideSphere (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_sphere_sphere.cpp          (no class of its own)
//   collide_sphere_box.cpp             (no class of its own)
//   collide_sphere_capsule.cpp         (no class of its own)
//   collide_sphere_hull.cpp            (no class of its own)

namespace LyN::MotionLibrary {

u32 collideSphereSphere(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& a = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& b = static_cast<const ShapeSphere&>(*pair.shapeB);
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);  // 0x925E20
    const f32 sum = b.radius + a.radius;
    const V4 pa = fa.t, pb = fb.t;
    const V4 d = pb - pa;
    const V4 d2 = dot4(d, d);

    // The test is on the squared distance against the squared sum, so overlapping or touching
    if (!(d2.x <= sum * sum)) return 0;
    const V4 length = sqrt4(d2);
    const f32 threshold = sum * 0.5f * 1e-05f;
    V4 n{0, 0, 1, 0};  // 0xD25170 when the centres coincide
    V4 onA = pa, onB = pb;

    if (threshold < length.x) {
        n = d / length;
        onA = pa + n * V4::splat(a.radius);
        onB = pb - n * V4::splat(b.radius);
    }

    Contact& k = out[0];
    k.normal = n.xyz();

    // MINPS(length − sum, 0): +0 for a separation that is not below zero
    k.separation = min4(length - V4::splat(sum), V4{}).x;
    k.pointA = onA.xyz();
    k.featureId = 0;
    k.pointB = onB.xyz();
    k.key = 0xFFFF0000u;

    return 1;
}

namespace {

// 0x925F60: the box's point nearest c, (((T + c0·r0) + c1·r1) + c2·r2), each ci its axis's
// projection of c − T ((y + x) + z) clamped by MINPS(·, h) then MAXPS(·, −h)
V4 closestOnBox(const Frame& f, V4 h, V4 c) {
    const V4 d = c - f.t;
    auto clamp = [](f32 v, f32 hi) {
        const f32 m = v < hi ? v : hi;  // MINPS
        return m > -hi ? m : -hi;       // MAXPS
    };

    V4 q = f.t;
    q = q + V4::splat(clamp(dot3(d, f.r0), h.x)) * f.r0;
    q = q + V4::splat(clamp(dot3(d, f.r1), h.y)) * f.r1;
    q = q + V4::splat(clamp(dot3(d, f.r2), h.z)) * f.r2;

    return q;
}

}  // namespace

u32 collideSphereBox(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const Frame fs = masked(pair.frameA), fb = masked(pair.frameB);
    const V4 h = V4::from(box.halfExtents);
    const V4 c = fs.t;
    const V4 q = closestOnBox(fb, h, c);
    const V4 v = q - c;
    const V4 d2 = dot4(v, v);
    const V4 r = V4::splat(sphere.radius);

    if (!(d2.x <= r.x * r.x)) return 0;
    Contact& k = out[0];
    if (1e-4f < d2.x) {
        // 0x926166: the centre outside the box
        const V4 len = sqrt4(d2);
        const V4 n = v / len;
        const V4 s = len - r;

        k.normal = n.xyz();
        k.separation = s.x;
        k.pointA = (q - n * s).xyz();
        k.pointB = q.xyz();
    } else {
        // 0x9261CF: inside: the face of least depth (the first of equals: x before y, x and y
        // before z)
        const V4 l = rowDots(fb.rotation(), c - fb.t);
        const f32 dx = h.x - std::abs(l.x), dy = h.y - std::abs(l.y), dz = h.z - std::abs(l.z);
        u32 axis;

        if (dx < dy)
            axis = dx < dz ? 0 : 2;
        else
            axis = dy < dz ? 1 : 2;
        static const V4 kAxes[3] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};  // 0xD25130, 0xD25160, 0xD25170
        const f32 depth = axis == 0 ? dx : (axis == 1 ? dy : dz);
        const f32 la = axis == 0 ? l.x : (axis == 1 ? l.y : l.z);
        const V4 e = la < 0.0f ? -kAxes[axis] : kAxes[axis];
        const V4 w = mulRows(fb.rotation(), e);

        k.normal = (-w).xyz();
        k.separation = -(r.x + depth);
        k.pointA = (c - r * w).xyz();
        k.pointB = (V4::splat(depth) * w + c).xyz();
    }

    k.featureId = 0;
    k.key = 0xFFFF0000u;
    return 1;
}

u32 collideSphereCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame fs = masked(pair.frameA), fc = masked(pair.frameB);  // 0x926A40
    const V4 zero{};
    const V4 one = V4::splat(1.0f);  // 0xD25210
    const f32 rs = sphere.radius, rc = capsule.radius;
    const f32 h = capsule.halfLength;
    const f32 low = -h, span = h + h;

    // The segment: p0 = (0, −h, 0) and d = (0, 2h, 0) through the frame, each as the exe adds the
    // zero products of the other two rows
    const V4 p0 = ((fc.r2 * zero + fc.r0 * zero) + fc.t) + V4::splat(low) * fc.r1;
    const V4 d = (fc.r2 * zero + V4::splat(span) * fc.r1) + fc.r0 * zero;
    const V4 c = fs.t;
    const V4 along = (c - p0) * d;
    const V4 numerator = along.sumYXZ();
    const V4 denominator = (d * d).sumYXZ();
    V4 t = numerator / denominator;

    t = max4(min4(t, one), zero);
    const V4 q = t * d + p0;
    const V4 toAxis = q - c;
    const V4 d2 = dot4(toAxis, toAxis);
    const f32 sum = rs + rc;

    if (!(d2.x < sum * sum)) return 0;
    const f32 threshold = sum * 1e-05f * 0.5f;
    V4 n;
    f32 separation = 0.0f;

    if (std::fabs(d2.x - 0.0f) <= threshold) {
        // The centre on the axis: a vector perpendicular to it (0x90A130), no separation
        const V4 p = perpendicular(d);
        n = (one / sqrt4(dot4(p, p))) * p;
    } else {
        separation = (sqrt4(d2) - V4::splat(sum)).x;
        n = (one / sqrt4(dot4(toAxis, toAxis))) * toAxis;
    }

    Contact& k = out[0];
    k.normal = n.xyz();
    k.separation = separation;
    k.pointA = (n * V4::splat(rs) + c).xyz();
    k.featureId = 0;
    k.pointB = (q - n * V4::splat(rc)).xyz();
    k.key = 0xFFFF0000u;

    return 1;
}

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
