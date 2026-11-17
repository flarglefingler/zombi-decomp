#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Rabbids/Math/Matrix.h"

// InverseKinematics (header): the DLL's two inverse-kinematics solvers, with the DLL's single-precision operation
// order (their users are built with -ffp-contract=off). `chainSolve` (0x10011F70) is the cyclic coordinate descent
// the third-person aiming IK reaches each hand's target with; `armSolve` (0x10011820) is the three-joint arm solver
// the first-person hands' IK runs. Free inline functions on the joints' matrices, no classes and no table slots.
// Specified in docs/player.md (the puppets' IK).
// Was: ik_chain.h, ik_arm.h

namespace Rabbids {

// The DLL's chain solver (0x10011F70): cyclic coordinate descent on a chain of joints' matrices in
// one space (parent first, the last one the chain's end), as the third-person aiming IK reaches
// each hand's target with it (0x1007FBA0, human_puppet_third_ik.cpp). The DLL's single-precision
// operation order (its users are built with -ffp-contract=off).
// 0x10011F70(chain, n, target, iterations, tolerance): at most `iterations` passes; each turns every
// joint but the last, root first, about its own position: the unit direction from it to the chain's
// end (e) and the one to the target's position (t) (each zero for a zero length) give the axis e × t
// normalised and the angle asin |e × t| (so never more than π/2), nothing when |e × t| is within
// 1e−7; the joint's axes go through that rotation (0x102FF480) and the joints after it with their
// positions about the joint's. A pass ends the solve when the end is then within `tolerance` of the
// target. Only the target's position is read.
inline void chainSolve(Gear::Mat4* chain, int n, const Gear::Mat4& target, int iterations, f32 tolerance) {
    const f32 targetX = target.m[12];
    const f32 targetY = target.m[13];
    const f32 targetZ = target.m[14];

    while (0 < iterations) {
        for (int j = 0; j < n - 1; j++) {
            f32* joint = chain[j].m;
            const f32* end = chain[n - 1].m;

            // The direction from the joint to the chain's end, and to the target, as units
            const f32 endY = end[13] - joint[13];
            const f32 endZ = end[14] - joint[14];
            const f32 endX = end[12] - joint[12];
            const f32 toTargetX = targetX - joint[12];
            const f32 toTargetY = targetY - joint[13];
            const f32 toTargetZ = targetZ - joint[14];
            const f32 endLength = std::sqrt((endY * endY + endX * endX) + endZ * endZ);
            f32 unitEndX = 0.0f;
            f32 unitEndY = 0.0f;
            f32 unitEndZ = 0.0f;

            if (endLength != 0.0f) {
                const f32 inverseLength = 1.0f / endLength;
                unitEndX = endX * inverseLength;
                unitEndY = endY * inverseLength;
                unitEndZ = endZ * inverseLength;
            }

            const f32 targetLength = std::sqrt((toTargetY * toTargetY + toTargetX * toTargetX) + toTargetZ * toTargetZ);
            f32 unitTargetX = 0.0f;
            f32 unitTargetY = 0.0f;
            f32 unitTargetZ = 0.0f;

            if (targetLength != 0.0f) {
                const f32 inverseLength = 1.0f / targetLength;
                unitTargetY = toTargetY * inverseLength;
                unitTargetZ = toTargetZ * inverseLength;
                unitTargetX = toTargetX * inverseLength;
            }

            // The axis e × t and the angle asin |e × t|
            const f32 axisX = unitTargetZ * unitEndY - unitTargetY * unitEndZ;
            const f32 axisY = unitTargetX * unitEndZ - unitTargetZ * unitEndX;
            const f32 axisZ = unitTargetY * unitEndX - unitTargetX * unitEndY;
            const f32 sine = std::sqrt((axisY * axisY + axisX * axisX) + axisZ * axisZ);

            if (!(1e-07f < std::fabs(sine))) continue;

            const f32 inverseSine = 1.0f / sine;
            const Gear::Mat4 rotation =
                axisRotation({axisX * inverseSine, axisY * inverseSine, axisZ * inverseSine}, std::asin(sine));
            const f32* rot = rotation.m;

            // The joint's axes through the rotation; its position (zeroed for the product, the rotation has none) kept
            for (int row = 0; row < 3; row++) {
                f32* axes = joint + row * 4;
                const f32 x = axes[0];
                const f32 y = axes[1];
                const f32 z = axes[2];

                axes[0] = (rot[4] * y + rot[0] * x) + rot[8] * z;
                axes[1] = (rot[5] * y + rot[1] * x) + rot[9] * z;
                axes[2] = (rot[6] * y + rot[2] * x) + rot[10] * z;
            }

            joint[3] = joint[7] = joint[11] = 0.0f;
            joint[15] = 1.0f;

            // The joints after it: their positions about the joint's and their axes through the rotation
            for (int c = j + 1; c < n; c++) {
                f32* next = chain[c].m;
                const f32 px = next[12] - joint[12];
                const f32 py = next[13] - joint[13];
                const f32 pz = next[14] - joint[14];
                const f32 qy = ((rot[1] * px + rot[5] * py) + rot[9] * pz) + rot[13];
                const f32 qz = ((rot[2] * px + rot[6] * py) + rot[10] * pz) + rot[14];
                const f32 qx = ((rot[4] * py + rot[0] * px) + rot[8] * pz) + rot[12];

                for (int row = 0; row < 3; row++) {
                    f32* axes = next + row * 4;
                    const f32 x = axes[0];
                    const f32 y = axes[1];
                    const f32 z = axes[2];

                    axes[0] = (rot[4] * y + rot[0] * x) + rot[8] * z;
                    axes[1] = (rot[5] * y + rot[1] * x) + rot[9] * z;
                    axes[2] = (rot[6] * y + rot[2] * x) + rot[10] * z;
                }

                next[3] = next[7] = next[11] = 0.0f;
                next[15] = 1.0f;
                next[13] = qy + joint[13];
                next[14] = qz + joint[14];
                next[12] = joint[12] + qx;
            }
        }

        // The pass ends the solve when the end is within the tolerance of the target
        const f32* end = chain[n - 1].m;
        const f32 missZ = targetZ - end[14];
        const f32 missX = targetX - end[12];
        const f32 missY = targetY - end[13];

        if ((missY * missY + missX * missX) + missZ * missZ < tolerance * tolerance) iterations = 0;
        iterations = iterations - 1;
    }
}

// The DLL's three-joint arm solver (0x10011820), which the first-person hands' IK runs (0x10077BB0,
// HumanPuppetFPSArms.cpp): joints B (upper arm), C (forearm) and D (hand) as global matrices in
// the DLL's rows (the position in the fourth row), reaching E, a target frame; only its position
// is read. The DLL's single-precision operation order (built with -ffp-contract=off).
namespace ik_arm_detail {

// A cosine kept to −1..1 and its angle (acosf, 0x10302234)
inline f32 clampedAcos(f32 c) {
    f32 k = -1.0f;
    if (0.0f <= c - -1.0f) k = c;
    if (1.0f - c < 0.0f) k = 1.0f;
    return std::acos(k);
}

}  // namespace ik_arm_detail

// 0x10011820(B, C, D, E). The upper arm B..C has length l1, the forearm C..D length l2, the target
// is `dist` from B. With l1 + l2 > dist the shoulder's angle (B's corner of the triangle l1, dist,
// l2) and the elbow's (C's) come from the law of cosines, else the arm stretches (π at the elbow).
// Three turns about the arm's plane normal n = u × v (u the unit B→C, v the unit B→D, the whole
// solve skipped when none of its components passes 1e−7): the arm turned about B by minus the
// shoulder angle, then about B by the angle from u to that turned v, then the forearm about C by
// |the angle from −u to the unit C→D| less the elbow's, and last, about the axis d × w (d the
// new B→D, w the unit B→E) through B, the angle from d to w (unless the axis is null within
// 1e−7). Each turn goes on B, C and D (the forearm's only on C and D).
// (B, C, D, E name the joints throughout: B the upper arm, C the forearm, D the hand, E the target.)
inline void armSolve(Gear::Mat4& B, Gear::Mat4& C, Gear::Mat4& D, const Gear::Mat4& E) {
    constexpr f32 kPi = 3.1415927f;

    // The positions of the joints and the vectors between them (bx..: B's position; dbx..: B to D; cbx..: B to C;
    // dcx..: C to D; ebx..: B to E)
    const f32 bx = B.m[12];
    const f32 by = B.m[13];
    const f32 bz = B.m[14];
    const f32 dbx = D.m[12] - bx;
    const f32 dby = D.m[13] - by;
    const f32 dbz = D.m[14] - bz;
    const f32 cbx = C.m[12] - bx;
    const f32 cby = C.m[13] - by;
    const f32 cbz = C.m[14] - bz;
    const f32 dcz = D.m[14] - C.m[14];
    const f32 ebx = E.m[12] - bx;
    const f32 eby = E.m[13] - by;
    const f32 ebz = E.m[14] - bz;
    const f32 dcx = D.m[12] - C.m[12];
    const f32 dcy = D.m[13] - C.m[13];
    const f32 db = std::sqrt((dby * dby + dbx * dbx) + dbz * dbz);
    const f32 l1 = std::sqrt((cby * cby + cbx * cbx) + cbz * cbz);
    const f32 l2 = std::sqrt((dcy * dcy + dcx * dcx) + dcz * dcz);
    const f32 dist = std::sqrt((eby * eby + ebx * ebx) + ebz * ebz);

    // The shoulder's and the elbow's angles of the triangle l1, dist, l2 (the arm stretches when it is too short)
    f32 shoulderAngle = 0.0f;
    f32 elbowAngle = kPi;
    if (!(l2 + l1 <= dist)) {
        const f32 l1Squared = l1 * l1;
        const f32 distSquared = dist * dist;
        const f32 l2Squared = l2 * l2;

        shoulderAngle = ik_arm_detail::clampedAcos(((l1Squared + distSquared) - l2Squared) / ((l1 * 2.0f) * dist));
        elbowAngle = ik_arm_detail::clampedAcos(((l2Squared + l1Squared) - distSquared) / ((l2 * 2.0f) * l1));
    }

    // The unit directions B→C (u), B→D (v), B→E (w) and the plane normal u × v
    const f32 inverseL1 = 1.0f / l1;
    const f32 inverseDb = 1.0f / db;
    const f32 inverseDist = 1.0f / dist;
    const Gear::Vec3 u{inverseL1 * cbx, inverseL1 * cby, inverseL1 * cbz};
    const Gear::Vec3 v{inverseDb * dbx, inverseDb * dby, inverseDb * dbz};
    const Gear::Vec3 w{inverseDist * ebx, inverseDist * eby, inverseDist * ebz};
    const f32 nx = u.y * v.z - u.z * v.y;
    const f32 ny = u.z * v.x - u.x * v.z;
    const f32 nz = u.x * v.y - u.y * v.x;

    if (!(1e-07f < std::fabs(nx)) && !(1e-07f < std::fabs(ny)) && !(1e-07f < std::fabs(nz))) return;

    const f32 inverseNormalLength = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
    const Gear::Vec3 n{nx * inverseNormalLength, ny * inverseNormalLength, nz * inverseNormalLength};
    const Gear::Mat4 back = axisRotation(n, -shoulderAngle);  // 0x102FF480
    const f32* rot = back.m;

    // v turned by it (its row times the matrix)
    const Gear::Vec3 turned{(rot[4] * v.y + rot[0] * v.x) + rot[8] * v.z, (rot[5] * v.y + rot[1] * v.x) + rot[9] * v.z,
                            (rot[6] * v.y + rot[2] * v.x) + rot[10] * v.z};

    // The upper arm swung to the target's side about B (0x102FF610), the three joints with it
    const Gear::Mat4 swing = rotationAbout({bx, by, bz}, n, signedAngle(u, turned, n));
    B = mulRows(B, swing);
    C = mulRows(C, swing);
    D = mulRows(D, swing);

    // The elbow bent to the triangle's angle: the original forearm direction against −u
    const f32 inverseL2 = 1.0f / l2;
    const Gear::Vec3 negU{-u.x, -u.y, -u.z};
    const Gear::Vec3 cd{dcx * inverseL2, dcy * inverseL2, dcz * inverseL2};
    const f32 bend = std::fabs(signedAngle(negU, cd, n)) - elbowAngle;
    const Gear::Mat4 elbowTurn = rotationAbout({C.m[12], C.m[13], C.m[14]}, n, bend);

    C = mulRows(C, elbowTurn);
    D = mulRows(D, elbowTurn);

    // The hand brought onto the target's line from B (d the new B→D, m the axis d × w)
    const f32 dx = D.m[12] - B.m[12];
    const f32 dy = D.m[13] - B.m[13];
    const f32 dz = D.m[14] - B.m[14];
    const f32 mx = w.z * dy - w.y * dz;
    const f32 my = w.x * dz - w.z * dx;
    const f32 mz = w.y * dx - w.x * dy;

    if (!(1e-07f < std::fabs(mx)) && !(1e-07f < std::fabs(my)) && !(1e-07f < std::fabs(mz))) return;

    const f32 inverseAxisLength = 1.0f / std::sqrt((my * my + mx * mx) + mz * mz);
    const Gear::Vec3 m{mx * inverseAxisLength, my * inverseAxisLength, mz * inverseAxisLength};
    const Gear::Mat4 aim = rotationAbout({B.m[12], B.m[13], B.m[14]}, m, signedAngle({dx, dy, dz}, w, m));

    B = mulRows(B, aim);
    C = mulRows(C, aim);
    D = mulRows(D, aim);
}

}  // namespace Rabbids
