#include "MotionLibrary/Joints/JointSpherical.h"

#include <cmath>

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"

// JointSpherical (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   joint_spherical.cpp               (no class of its own)
//   cone_limit.cpp                    (no class of its own)

namespace LyN::MotionLibrary {

namespace {

M34 rowsOf(const Matrix3& m) { return {V4::from(m.row[0]), V4::from(m.row[1]), V4::from(m.row[2])}; }

bool tiny(V4 v) {
    const V4 len = sqrt4(dot4(v, v));
    const f32 limit = 9.9999997e-05f;  // 0xD251D0
    return len.x < limit && len.y < limit && len.z < limit;
}

}  // namespace

Spherical::Spherical(Body& first, Body* second, const SphericalDesc& d) : Constraint(first, second), desc(d) {
    if (!swapped) return;
    std::swap(desc.anchorA, desc.anchorB);
    std::swap(desc.axisA, desc.axisB);
    std::swap(desc.secondaryA, desc.secondaryB);
}

Matrix3 Spherical::clampedTarget() const {
    const SphericalDesc& d = desc;
    Matrix3 t = d.target;
    const M34 rows = rowsOf(t);
    const V4 u = mulRows(rows, d.axisA);
    const V4 v = mulRows(rows, d.secondaryA);

    // The swing: the angle of A's axis (through the target) from B's
    const V4 c = cross4(u, d.axisB);
    const V4 len = sqrt4(dot4(c, c));
    const V4 n = 9.9999997e-05f > len.x ? d.secondaryB : c / V4::splat(len.x);
    const V4 swing = angleAbout(n, d.axisB, u);
    const f32 smaller = d.cone2 - d.cone1 >= 0.0f ? d.cone1 : d.cone2;

    if (swing.x > smaller) {
        // The cone's radius in the swing's direction (its angle about B's axis from n turned by π/2)
        const Matrix3 quarter = axisAngle(n.xyz(), 1.5707964f);
        const V4 w = mulRows(rowsOf(quarter), d.axisB);
        const V4 phi = angleAbout(d.axisB, d.secondaryB, w);
        const f32 p = LyN::CRuntime::libm_sse2_cosf(phi.x) * d.cone1;
        const f32 q = LyN::CRuntime::libm_sse2_sinf(phi.x) * d.cone2;
        const f32 radius = (d.cone2 * d.cone1) / std::sqrt(q * q + p * p);

        if (swing.x > radius) t = product(t, axisAngle(n.xyz(), radius - swing.x));
    }

    if (!d.useTwistLimit) return t;

    // The twist: B's secondary axis against A's, the swing undone
    const V4 turned = mulRows(rowsOf(axisAngle(n.xyz(), swing.x)), v);
    const f32 twist = angleAbout(d.axisB, d.secondaryB, turned).x;
    f32 back;

    if (twist > d.twistLimit) {
        back = d.twistLimit - twist;
    } else if (-d.twistLimit > twist) {
        back = -twist - d.twistLimit;
    } else {
        return t;
    }

    return product(t, axisAngle(u.xyz(), back));
}

void Spherical::setupRows(JointRowContext& c) {
    const JointBodies j = JointBodies::of(*bodyA, *bodyB);
    const SphericalDesc& d = desc;
    const M34 ra = j.fa.rotation(), rb = j.fb.rotation();
    const V4 axisA = mulRows(ra, d.axisA);
    const V4 axisB = mulRows(rb, d.axisB);
    const V4 secA = mulRows(ra, d.secondaryA);
    const V4 secB = mulRows(rb, d.secondaryB);

    addAnchorBlock(c, j, d.anchorA, d.anchorB);

    // The swing's axis A × B (B × X, then B × Y, when the axes are within 1e−4 of parallel)
    V4 axis = cross4(axisA, axisB);
    if (tiny(axis)) {
        axis = cross4(axisB, V4{1, 0, 0, 0});
        if (tiny(axis)) axis = cross4(axisB, V4{0, 1, 0, 0});
    }

    axis = (V4::splat(1.0f) / sqrt4(dot4(axis, axis))) * axis;
    const V4 swing = angleAbout(axis, axisA, axisB);
    const V4 cone1 = V4::splat(d.cone1), cone2 = V4::splat(d.cone2);
    ConeLimit cone;

    if (!swapped) {
        const V4 phi = angleAbout(axisB, secB, axis);
        cone = coneLimit(-swing, phi, cone1, cone2, axis, axisA);
    } else {
        const V4 phi = angleAbout(axisA, secA, axis);
        cone = coneLimit(-swing, phi, cone1, cone2, axis, axisB);
    }

    addLimitRow(c, j, cone.axis, cone.error, V4::splat(1.0f), V4{0, 0, 0, 0});
    if (d.useTwistLimit) {
        // B's secondary axis with the swing undone, its angle from A's about A's axis; limited both
        // ways about each body's axis
        const V4 turned = mulRows(rowsOf(axisAngle(axis.xyz(), swing.x)), secB);
        const V4 twist = angleAbout(axisA, secA, turned);
        const V4 limit = V4::splat(d.twistLimit);
        const V4 plus = V4::splat(1.0f), minus = V4::splat(-1.0f);

        addLimitRow(c, j, axisA, twist, plus, limit);
        addLimitRow(c, j, axisA, twist, minus, limit);
        addLimitRow(c, j, axisB, twist, plus, limit);
        addLimitRow(c, j, axisB, twist, minus, limit);
    }

    if (!d.motorOn) return;
    Matrix3 target = clampedTarget();
    if (swapped) target = invert(target);  // 0x8E82F0
    const M34 rel = mulBA(inverse3(rb), ra);
    const Matrix3 relative{{rel.r0.xyz(), rel.r1.xyz(), rel.r2.xyz()}};
    addOrientationMotor(c, j, V4::splat(d.maxVelocity), V4::splat(d.maxForce), target, relative, ra);

    // 0x8782E0(2) on body A in an island: the listeners' event 2, a wake (0x890C60)
    if (bodyA->island)
        if (World* w = bodyA->world()) w->wakeBody(*bodyA);
}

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
