#include "mot/collision/collide_sphere_box.h"

#include <cmath>

#include "mot/shapes/shape_box.h"
#include "mot/shapes/shape_sphere.h"

namespace mot {

namespace {

Frame masked(const Frame& f) { return {f.r0.masked(), f.r1.masked(), f.r2.masked(), f.t.masked()}; }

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

}  // namespace mot
