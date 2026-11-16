#pragma once

#include <cmath>

#include "Gear/Math/Math.h"
#include "Rabbids/Math/Matrix.h"

// The DLL's chain solver (0x10011F70): cyclic coordinate descent on a chain of joints' matrices in
// one space (parent first, the last one the chain's end), as the third-person aiming IK reaches
// each hand's target with it (0x1007FBA0, human_puppet_third_ik.cpp). The DLL's single-precision
// operation order (its users are built with -ffp-contract=off).
namespace rabbids {

// 0x10011F70(chain, n, target, iterations, tolerance): at most `iterations` passes; each turns every
// joint but the last, root first, about its own position: the unit direction from it to the chain's
// end (e) and the one to the target's position (t) (each zero for a zero length) give the axis e × t
// normalised and the angle asin |e × t| (so never more than π/2), nothing when |e × t| is within
// 1e−7; the joint's axes go through that rotation (0x102FF480) and the joints after it with their
// positions about the joint's. A pass ends the solve when the end is then within `tolerance` of the
// target. Only the target's position is read.
inline void chainSolve(core::Mat4* chain, int n, const core::Mat4& target, int iterations, f32 tolerance) {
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
            const core::Mat4 rotation = axisRotation({ax * k, ay * k, az * k}, std::asin(s));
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

}  // namespace rabbids
