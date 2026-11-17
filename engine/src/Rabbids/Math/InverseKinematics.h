#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Rabbids/Math/Matrix.h"

// InverseKinematics (header): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   InverseKinematics.h                         (no class of its own)
//   InverseKinematics.h                           (no class of its own)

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
    const f32 tx = target.m[12], ty = target.m[13], tz = target.m[14];
    while (0 < iterations) {
        for (int j = 0; j < n - 1; j++) {
            f32* J = chain[j].m;
            const f32* E = chain[n - 1].m;
            const f32 ey = E[13] - J[13], ez = E[14] - J[14], ex = E[12] - J[12];
            const f32 dx = tx - J[12], dy = ty - J[13], dz = tz - J[14];
            const f32 le = std::sqrt((ey * ey + ex * ex) + ez * ez);
            f32 enx = 0.0f, eny = 0.0f, enz = 0.0f;

            if (le != 0.0f) {
                const f32 k = 1.0f / le;
                enx = ex * k;
                eny = ey * k;
                enz = ez * k;
            }

            const f32 lt = std::sqrt((dy * dy + dx * dx) + dz * dz);
            f32 tnx = 0.0f, tny = 0.0f, tnz = 0.0f;
            if (lt != 0.0f) {
                const f32 k = 1.0f / lt;
                tny = dy * k;
                tnz = dz * k;
                tnx = dx * k;
            }

            const f32 ax = tnz * eny - tny * enz;
            const f32 ay = tnx * enz - tnz * enx;
            const f32 az = tny * enx - tnx * eny;
            const f32 s = std::sqrt((ay * ay + ax * ax) + az * az);

            if (!(1e-07f < std::fabs(s))) continue;
            const f32 k = 1.0f / s;
            const Gear::Mat4 rotation = axisRotation({ax * k, ay * k, az * k}, std::asin(s));
            const f32* R = rotation.m;

            // The joint's axes through R; its position (zeroed for the product, R has none) kept
            for (int row = 0; row < 3; row++) {
                f32* r = J + row * 4;
                const f32 x = r[0], y = r[1], z = r[2];
                r[0] = (R[4] * y + R[0] * x) + R[8] * z;
                r[1] = (R[5] * y + R[1] * x) + R[9] * z;
                r[2] = (R[6] * y + R[2] * x) + R[10] * z;
            }

            J[3] = J[7] = J[11] = 0.0f;
            J[15] = 1.0f;

            // The joints after it: their positions about the joint's and their axes through R
            for (int c = j + 1; c < n; c++) {
                f32* C = chain[c].m;
                const f32 px = C[12] - J[12], py = C[13] - J[13], pz = C[14] - J[14];
                const f32 qy = ((R[1] * px + R[5] * py) + R[9] * pz) + R[13];
                const f32 qz = ((R[2] * px + R[6] * py) + R[10] * pz) + R[14];
                const f32 qx = ((R[4] * py + R[0] * px) + R[8] * pz) + R[12];

                for (int row = 0; row < 3; row++) {
                    f32* r = C + row * 4;
                    const f32 x = r[0], y = r[1], z = r[2];
                    r[0] = (R[4] * y + R[0] * x) + R[8] * z;
                    r[1] = (R[5] * y + R[1] * x) + R[9] * z;
                    r[2] = (R[6] * y + R[2] * x) + R[10] * z;
                }

                C[3] = C[7] = C[11] = 0.0f;
                C[15] = 1.0f;
                C[13] = qy + J[13];
                C[14] = qz + J[14];
                C[12] = J[12] + qx;
            }
        }

        const f32* E = chain[n - 1].m;
        const f32 fz = tz - E[14], fx = tx - E[12], fy = ty - E[13];
        if ((fy * fy + fx * fx) + fz * fz < tolerance * tolerance) iterations = 0;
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
inline void armSolve(Gear::Mat4& B, Gear::Mat4& C, Gear::Mat4& D, const Gear::Mat4& E) {
    const f32 bx = B.m[12], by = B.m[13], bz = B.m[14];
    const f32 dbx = D.m[12] - bx, dby = D.m[13] - by, dbz = D.m[14] - bz;
    const f32 cbx = C.m[12] - bx, cby = C.m[13] - by, cbz = C.m[14] - bz;
    const f32 dcz = D.m[14] - C.m[14];
    const f32 ebx = E.m[12] - bx, eby = E.m[13] - by, ebz = E.m[14] - bz;
    const f32 dcx = D.m[12] - C.m[12], dcy = D.m[13] - C.m[13];
    const f32 db = std::sqrt((dby * dby + dbx * dbx) + dbz * dbz);
    const f32 l1 = std::sqrt((cby * cby + cbx * cbx) + cbz * cbz);
    const f32 l2 = std::sqrt((dcy * dcy + dcx * dcx) + dcz * dcz);
    const f32 dist = std::sqrt((eby * eby + ebx * ebx) + ebz * ebz);

    f32 shoulder = 0.0f, elbow = 3.1415927f;
    if (!(l2 + l1 <= dist)) {
        const f32 l1sq = l1 * l1, distSq = dist * dist, l2sq = l2 * l2;
        shoulder = ik_arm_detail::clampedAcos(((l1sq + distSq) - l2sq) / ((l1 * 2.0f) * dist));
        elbow = ik_arm_detail::clampedAcos(((l2sq + l1sq) - distSq) / ((l2 * 2.0f) * l1));
    }

    const f32 invL1 = 1.0f / l1, invDb = 1.0f / db, invDist = 1.0f / dist;
    const Gear::Vec3 u{invL1 * cbx, invL1 * cby, invL1 * cbz};
    const Gear::Vec3 v{invDb * dbx, invDb * dby, invDb * dbz};
    const Gear::Vec3 w{invDist * ebx, invDist * eby, invDist * ebz};
    const f32 nx = u.y * v.z - u.z * v.y, ny = u.z * v.x - u.x * v.z, nz = u.x * v.y - u.y * v.x;

    if (!(1e-07f < std::fabs(nx)) && !(1e-07f < std::fabs(ny)) && !(1e-07f < std::fabs(nz))) return;

    const f32 k = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
    const Gear::Vec3 n{nx * k, ny * k, nz * k};
    const Gear::Mat4 back = axisRotation(n, -shoulder);  // 0x102FF480
    const f32* R = back.m;

    // v turned by it (its row times the matrix)
    const Gear::Vec3 turned{(R[4] * v.y + R[0] * v.x) + R[8] * v.z, (R[5] * v.y + R[1] * v.x) + R[9] * v.z,
                            (R[6] * v.y + R[2] * v.x) + R[10] * v.z};

    // The upper arm swung to the target's side about B (0x102FF610), the three joints with it
    const Gear::Mat4 swing = rotationAbout({bx, by, bz}, n, signedAngle(u, turned, n));
    B = mulRows(B, swing);
    C = mulRows(C, swing);
    D = mulRows(D, swing);

    // The elbow bent to the triangle's angle: the original forearm direction against −u
    const f32 invL2 = 1.0f / l2;
    const Gear::Vec3 negU{-u.x, -u.y, -u.z};
    const Gear::Vec3 cd{dcx * invL2, dcy * invL2, dcz * invL2};
    const f32 bend = std::fabs(signedAngle(negU, cd, n)) - elbow;
    const Gear::Mat4 elbowTurn = rotationAbout({C.m[12], C.m[13], C.m[14]}, n, bend);

    C = mulRows(C, elbowTurn);
    D = mulRows(D, elbowTurn);

    // The hand brought onto the target's line from B
    const f32 dx = D.m[12] - B.m[12], dy = D.m[13] - B.m[13], dz = D.m[14] - B.m[14];
    const f32 mx = w.z * dy - w.y * dz, my = w.x * dz - w.z * dx, mz = w.y * dx - w.x * dy;
    if (!(1e-07f < std::fabs(mx)) && !(1e-07f < std::fabs(my)) && !(1e-07f < std::fabs(mz))) return;
    const f32 k2 = 1.0f / std::sqrt((my * my + mx * mx) + mz * mz);
    const Gear::Vec3 m{mx * k2, my * k2, mz * k2};
    const Gear::Mat4 aim = rotationAbout({B.m[12], B.m[13], B.m[14]}, m, signedAngle({dx, dy, dz}, w, m));

    B = mulRows(B, aim);
    C = mulRows(C, aim);
    D = mulRows(D, aim);
}

}  // namespace Rabbids
