#include "MotionLibrary/Shapes/Convex/mass_properties.h"

#include <cmath>

namespace LyN::MotionLibrary {

Vec3 vertexAverage(const Vec3* p, u16 count) {
    // 0x8F87B0 (the sum four points a turn, in order all the same)
    f32 sx = 0.0f, sy = 0.0f, sz = 0.0f;
    for (u32 i = 0; i < count; i++) {
        sx = p[i].x + sx;
        sy = p[i].y + sy;
        sz = p[i].z + sz;
    }

    const f32 inv = 1.0f / f32(count);
    return {inv * sx, sy * inv, sz * inv};
}

f32 vertexDiameter(const Vec3* p, u16 count) {
    // 0x8F8970: over each pair once
    f32 best = 0.0f;
    for (u32 i = 0; i < count; i++)
        for (u32 j = i + 1; j < count; j++) {
            const f32 dx = p[i].x - p[j].x, dy = p[i].y - p[j].y, dz = p[i].z - p[j].z;
            const f32 d2 = (dx * dx + dy * dy) + dz * dz;
            if (d2 > best) best = d2;
        }

    return std::sqrt(best);
}

namespace {

// One axis' terms of a triangle with corners a, b, c along it: their sum s, the quadratic
// q = (a² + ab + b²) + (a + b + c)·c, the cubic (a²·a + (a² + ab + b²)·b) + q·c, and each corner
// v's weight (s + v)·v + q for the product with the next axis
struct AxisTerms {
    f32 s, q, cubic, wa, wb, wc;
};

AxisTerms axisTerms(f32 a, f32 b, f32 c) {
    AxisTerms t;
    const f32 ab = a + b;
    t.s = ab + c;
    const f32 t1 = ab * b + a * a;
    t.q = t.s * c + t1;
    t.cubic = ((a * a) * a + t1 * b) + t.q * c;
    t.wa = (t.s + a) * a + t.q;
    t.wb = (t.s + b) * b + t.q;
    t.wc = (t.s + c) * c + t.q;

    return t;
}

}  // namespace

HullMass hullMass(const Vec3* p, const HullTriangle* triangles, u32 count, Vec3 average) {
    // 0x8F8C30: each triangle's normal (b − a) × (c − a), unnormalised, turned away from the
    // vertices' average; the sums of the volume's and the first and second moments' integrands;
    // then the volume (×1/6), the centre (×1/24, over the volume) and the inertia about it (the
    // squares ×1/60, the products ×1/120, moved to the centre)
    f32 v = 0, cx = 0, cy = 0, cz = 0, xx = 0, yy = 0, zz = 0, xy = 0, yz = 0, zx = 0;
    for (u32 i = 0; i < count; i++) {
        const HullTriangle& t = triangles[i];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        Vec3 n = LyN::MotionLibrary::cross(e1, e2);
        const f32 side = ((a.y - average.y) * n.y + (a.x - average.x) * n.x) + (a.z - average.z) * n.z;

        if (0.0f > side) n = {-n.x, -n.y, -n.z};
        const AxisTerms X = axisTerms(a.x, b.x, c.x), Y = axisTerms(a.y, b.y, c.y), Z = axisTerms(a.z, b.z, c.z);
        v = n.x * X.s + v;
        cx = n.x * X.q + cx;
        cy = n.y * Y.q + cy;
        cz = n.z * Z.q + cz;
        xx = X.cubic * n.x + xx;
        yy = Y.cubic * n.y + yy;
        zz = Z.cubic * n.z + zz;
        xy = ((X.wa * a.y + X.wb * b.y) + X.wc * c.y) * n.x + xy;
        yz = ((Y.wa * a.z + Y.wb * b.z) + Y.wc * c.z) * n.y + yz;
        zx = ((Z.wa * a.x + Z.wb * b.x) + Z.wc * c.x) * n.z + zx;
    }

    HullMass m;
    const f32 volume = v * 0.16666667f;
    const f32 mx = cx * 0.041666668f, my = cy * 0.041666668f, mz = cz * 0.041666668f;
    const f32 sxx = xx * 0.016666668f, syy = yy * 0.016666668f, szz = zz * 0.016666668f;
    const f32 pxy = xy * 0.008333334f, pyz = yz * 0.008333334f, pzx = zx * 0.008333334f;
    const f32 inv = 1.0f / volume;
    const Vec3 g{inv * mx, my * inv, mz * inv};

    m.volume = volume;
    m.centre = g;
    const f32 i01 = -(pxy - (g.x * volume) * g.y);
    const f32 i12 = -(pyz - (g.y * volume) * g.z);
    const f32 i20 = -(pzx - (g.z * volume) * g.x);

    m.inertia.row[0] = {(szz + syy) - (g.z * g.z + g.y * g.y) * volume, i01, i20};
    m.inertia.row[1] = {i01, (szz + sxx) - (g.x * g.x + g.z * g.z) * volume, i12};
    m.inertia.row[2] = {i20, i12, (syy + sxx) - (g.y * g.y + g.x * g.x) * volume};
    return m;
}

}  // namespace LyN::MotionLibrary
