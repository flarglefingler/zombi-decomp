#include "MotionLibrary/Collision/closest_point_triangle.h"

namespace LyN::MotionLibrary {

V4 closestPointOnTriangle(V4 p, V4 a, V4 b, V4 c) {
    const V4 ab = b - a, ac = c - a, bc = c - b;
    const V4 ap = a - p, bp = b - p, cp = c - p;  // the vertices relative to p
    const f32 d1 = -dot3(ap, ab);                  // (p − a)·ab
    const f32 e3 = dot3(bp, ab);                   // (b − p)·ab
    const f32 d2 = -dot3(ap, ac);                  // (p − a)·ac
    const f32 e6 = dot3(cp, ac);                   // (c − p)·ac

    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const f32 e1 = -dot3(bp, bc);  // (p − b)·bc
    const f32 e2 = dot3(cp, bc);   // (c − p)·bc
    if (e3 <= 0.0f && e1 <= 0.0f) return b;
    if (e6 <= 0.0f && e2 <= 0.0f) return c;
    const V4 n = cross4(ab, ac);
    const f32 vc = dot3(cross4(ap, bp), n);
    if (vc <= 0.0f && 0.0f <= d1 && 0.0f <= e3) return a + (ab * V4::splat(d1)) / V4::splat(e3 + d1);
    const f32 va = dot3(cross4(bp, cp), n);
    if (va <= 0.0f && 0.0f <= e1 && 0.0f <= e2) return b + (bc * V4::splat(e1)) / V4::splat(e2 + e1);
    const f32 vb = dot3(cross4(cp, ap), n);
    if (vb <= 0.0f && 0.0f <= d2 && 0.0f <= e6) return a + (ac * V4::splat(d2)) / V4::splat(e6 + d2);

    // The face: a, b and c weighed by va, vb and the rest of 1
    const V4 inv = (V4::splat(1.0f) / V4::splat((va + vb) + vc)).masked();
    const V4 v = V4::splat(va) * inv, w = inv * V4::splat(vb);
    const V4 u = (V4::splat(1.0f) - v) - w;

    return (a * v + b * w) + c * u;
}

}  // namespace LyN::MotionLibrary
