#include "MotionLibrary/Joints/joint_spherical.h"

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/cone_limit.h"
#include "MotionLibrary/Joints/joint_rows.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"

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

}  // namespace LyN::MotionLibrary
