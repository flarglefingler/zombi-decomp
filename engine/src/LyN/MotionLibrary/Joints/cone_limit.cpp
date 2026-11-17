#include "MotionLibrary/Joints/cone_limit.h"

#include <cmath>

#include "CRuntime/Libm.h"
#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kSmall = 9.9999997e-05f;  // 0xD25064, 0xD251D0

// COMISS a, b then JC: a below b, or unordered
bool below(f32 a, f32 b) { return !(a >= b); }

}  // namespace

void ellipseClosestPoint(f32 x, f32 y, f32 a, f32 b, f32& px, f32& py) {
    const f32 x2 = x * x;
    const f32 y2 = y * y;
    const f32 ax = std::fabs(x);
    const f32 a2 = a * a;
    const f32 b2 = b * b;

    if (!below(kSmall, ax)) {
        // On the y axis: the nearest point off the axis when the ellipse is taller and the point
        // inside its evolute, else the vertex (0, ±b)
        if (below(a, b)) {
            const f32 invB = 1.0f / b;
            const f32 thr = b - invB * a2;
            if (below(std::fabs(y), thr)) {
                py = (b2 * y) / (b2 - a2);
                f32 u = py * invB;
                u = u * u;
                const f32 s = std::sqrt(std::fabs(1.0f - u)) * a;
                px = below(x, 0.0f) ? -s : s;

                return;
            }
        }

        px = 0.0f;
        py = below(y, 0.0f) ? -b : b;
        return;
    }

    if (!below(kSmall, std::fabs(y))) {
        // On the x axis, likewise
        if (below(b, a)) {
            const f32 invA = 1.0f / a;
            const f32 thr = a - invA * b2;
            if (below(ax, thr)) {
                px = (a2 * x) / (a2 - b2);
                f32 u = px * invA;
                u = u * u;
                const f32 s = std::sqrt(std::fabs(1.0f - u)) * b;
                py = below(y, 0.0f) ? -s : s;

                return;
            }
        }

        py = 0.0f;
        px = below(x, 0.0f) ? -a : a;
        return;
    }

    const f32 ka = x2 * a2;  // [EBP−8]
    const f32 kb = y2 * b2;  // [EBP−0xC]
    const f32 invA = 1.0f / a;
    const f32 invB = 1.0f / b;
    const f32 ia = invA * x, ib = invB * y;
    const f32 q = ib * ib + ia * ia;
    f32 t = 0.0f;

    if (!(1.0f > q)) {
        const f32 m = below(b - a, 0.0f) ? a : b;
        t = std::sqrt(y2 + x2) * m;
    }

    f32 p = 0, r = 0;
    int i = 0;
    for (;;) {
        p = t + b2;
        r = t + a2;
        const f32 p2 = p * p, r2 = r * r;
        const f32 f = (p2 * r2 - p2 * ka) - r2 * kb;
        if (kSmall > std::fabs(f)) break;
        f32 d = (p + r) * (p * r);
        d = d - p * ka;
        d = d - r * kb;
        d = d * 2.0f;
        t = t - f / d;
        if (++i >= 19) break;
    }

    if (std::fabs(r) > std::fabs(p)) {
        px = (a2 * x) / r;
        f32 u = px * invA;
        u = u * u;
        f32 w = 1.0f - u;
        if (!below(-w, 0.0f)) w = 0.0f;
        const f32 s = std::sqrt(w) * b;
        py = below(p * y, 0.0f) ? -s : s;

        return;
    }

    py = (b2 * y) / p;
    f32 u = py * invB;
    u = u * u;
    f32 w = 1.0f - u;
    if (!below(-w, 0.0f)) w = 0.0f;
    const f32 s = std::sqrt(w) * a;
    px = below(r * x, 0.0f) ? -s : s;
}

void ellipseNormal(f32 a, f32 b, f32 px, f32 py, f32& nx, f32& ny) {
    nx = px;
    ny = ((a * a) * py) / (b * b);
    const f32 inv = 1.0f / std::sqrt(nx * nx + ny * ny);
    nx = inv * nx;
    ny = inv * ny;
}

ConeLimit coneLimit(V4 swing, V4 phi, V4 cone1, V4 cone2, V4 c, V4 base) {
    ConeLimit out{c, V4{0, 0, 0, 0}};
    const V4 dev = abs4(cone1 / cone2 - V4::splat(1.0f));
    if (dev.x <= kSmall && dev.y <= kSmall && dev.z <= kSmall && dev.w <= kSmall) {
        out.error = cone1 - swing;
        return out;
    }

    const f32 tiny = 9.9999997e-06f;  // 0xCB28A0
    if (swing.x < tiny && swing.y < tiny && swing.z < tiny) return out;
    const f32 s = swing.x;
    const f32 x = LyN::CRuntime::libm_sse2_cosf(phi.x) * s;
    const f32 y = LyN::CRuntime::libm_sse2_sinf(phi.x) * s;
    f32 px = 0, py = 0, nx = 0, ny = 0;

    ellipseClosestPoint(x, y, cone1.x, cone2.x, px, py);
    ellipseNormal(cone1.x, cone2.x, px, py, nx, ny);
    const f32 err = (px - x) * nx + (py - y) * ny;
    const f32 inv = 1.0f / s;
    const f32 v = (inv * y) * nx - (inv * x) * ny;
    f32 sine = (-1.0f - v >= 0.0f) ? -1.0f : v;

    if (!(1.0f - sine >= 0.0f)) sine = 1.0f;
    const Matrix3 turn = axisAngle(base.xyz(), LyN::CRuntime::libm_sse2_asinf(sine));
    const M34 rows{V4::from(turn.row[0]), V4::from(turn.row[1]), V4::from(turn.row[2])};
    out.axis = mulRows(rows, c).masked();
    out.error = V4::splat(err);

    return out;
}

}  // namespace LyN::MotionLibrary
