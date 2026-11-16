#include "K3D/Occluder/occlusion_view.h"

#include <cmath>
#include <cstring>

namespace LyN::K3D {

void matrixProduct(f32 r[16], const f32 a[16], const f32 b[16]) {
    // 0x478AA0 (this = dst, then the left and the right matrix): r = a * b, each element summed in the
    // order the routine does (they differ between elements)
    const f32 r12 = a[12] * b[0] + a[13] * b[4] + a[14] * b[8] + a[15] * b[12];
    const f32 r13 = a[12] * b[1] + a[13] * b[5] + a[14] * b[9] + a[15] * b[13];
    const f32 r1 = b[5] * a[1] + a[0] * b[1] + a[2] * b[9] + a[3] * b[13];
    const f32 r2 = b[2] * a[0] + b[6] * a[1] + b[10] * a[2] + b[14] * a[3];
    const f32 r3 = b[3] * a[0] + b[7] * a[1] + b[11] * a[2] + b[15] * a[3];
    const f32 r4 = b[0] * a[4] + b[4] * a[5] + b[8] * a[6] + a[7] * b[12];
    const f32 r5 = a[4] * b[1] + a[5] * b[5] + a[6] * b[9] + a[7] * b[13];
    const f32 r6 = a[4] * b[2] + a[5] * b[6] + a[6] * b[10] + a[7] * b[14];
    const f32 r7 = a[4] * b[3] + a[5] * b[7] + a[6] * b[11] + a[7] * b[15];
    const f32 r8 = a[8] * b[0] + a[9] * b[4] + a[10] * b[8] + a[11] * b[12];
    const f32 r9 = a[8] * b[1] + a[9] * b[5] + a[10] * b[9] + a[11] * b[13];
    const f32 r10 = a[8] * b[2] + a[9] * b[6] + a[10] * b[10] + a[11] * b[14];
    const f32 r0 = b[0] * a[0] + b[4] * a[1] + b[8] * a[2] + b[12] * a[3];
    const f32 r11 = a[8] * b[3] + a[9] * b[7] + a[10] * b[11] + a[11] * b[15];
    const f32 r14 = a[12] * b[2] + a[13] * b[6] + a[14] * b[10] + a[15] * b[14];
    const f32 r15 = a[12] * b[3] + a[13] * b[7] + a[14] * b[11] + a[15] * b[15];

    r[0] = r0;
    r[1] = r1;
    r[2] = r2;
    r[3] = r3;
    r[4] = r4;
    r[5] = r5;
    r[6] = r6;
    r[7] = r7;
    r[8] = r8;
    r[9] = r9;
    r[10] = r10;
    r[11] = r11;
    r[12] = r12;
    r[13] = r13;
    r[14] = r14;
    r[15] = r15;
}

void matrixRigidInverse(f32 d[16], const f32 s[16]) {
    // 0x478360: the rotation transposed, the translation turned by it
    d[0] = s[0];
    d[5] = s[5];
    d[10] = s[10];
    const f32 fVar1 = s[1];
    const f32 fVar2 = s[2];
    const f32 fVar3 = s[6];

    d[1] = s[4];
    d[2] = s[8];
    d[4] = fVar1;
    d[6] = s[9];
    d[8] = fVar2;
    d[9] = fVar3;
    const f32 fVar6 = -s[12];
    const f32 fVar4 = -s[13];
    const f32 fVar5 = -s[14];

    d[11] = 0.0f;
    d[7] = 0.0f;
    d[3] = 0.0f;
    d[15] = 1.0f;
    const f32 t12 = d[0] * fVar6 + fVar4 * fVar1 + fVar2 * fVar5;
    const f32 t13 = d[1] * fVar6 + fVar4 * d[5] + fVar3 * fVar5;
    d[12] = t12;
    d[13] = t13;
    d[14] = d[6] * fVar4 + fVar6 * d[2] + d[10] * fVar5;
}

void matrixInverse(f32 r[16], const f32 m[16]) {
    // 0x478470: cofactors; a zero determinant gives the identity (0x4791A0)
    const f32 fVar5 = m[11];
    const f32 fVar1 = m[15];
    const f32 fVar2 = m[14];
    f32 fVar3 = m[6];
    const f32 fVar11 = m[10] * fVar1 - fVar5 * fVar2;
    const f32 fVar9 = m[3];
    f32 fVar10 = m[7];
    const f32 fVar18 = fVar3 * fVar1 - fVar10 * fVar2;
    const f32 fVar19 = fVar3 * fVar5 - fVar10 * m[10];
    f32 fVar4 = m[2];
    const f32 fVar13 = fVar4 * fVar1 - fVar9 * fVar2;
    const f32 fVar14 = fVar4 * fVar5 - fVar9 * m[10];
    const f32 fVar15 = fVar4 * fVar10 - fVar9 * fVar3;
    const f32 fVar24 = m[9] * fVar1 - m[13] * fVar5;
    f32 fVar2b = m[5];
    const f32 fVar16 = fVar2b * fVar1 - m[13] * fVar10;
    const f32 fVar17 = fVar2b * fVar5 - m[9] * fVar10;
    f32 fVar3b = m[1];

    fVar4 = m[13];
    const f32 fVar20 = fVar3b * fVar1 - fVar4 * fVar9;
    const f32 fVar21 = fVar3b * fVar5 - m[9] * fVar9;
    const f32 fVar5b = m[10];
    const f32 fVar6 = fVar3b * fVar10 - fVar2b * fVar9;
    const f32 fVar1b = m[14];
    const f32 fVar12 = m[9] * fVar1b - fVar4 * fVar5b;
    const f32 fVar9b = m[6];
    const f32 fVar22 = fVar2b * fVar1b - fVar4 * fVar9b;
    const f32 fVar23 = fVar2b * fVar5b - m[9] * fVar9b;
    const f32 fVar10b = m[2];
    const f32 fVar7 = fVar3b * fVar1b - fVar4 * fVar10b;
    const f32 fVar1c = m[9];
    const f32 fVar8 = fVar3b * fVar5b - fVar1c * fVar10b;
    const f32 fVar9c = fVar3b * fVar9b - fVar2b * fVar10b;
    const f32 fVar10c = (fVar2b * fVar11 - fVar1c * fVar18) + fVar4 * fVar19;
    f32 det = ((fVar10c * m[0] - ((fVar3b * fVar11 - fVar1c * fVar13) + fVar4 * fVar14) * m[4]) +
               ((fVar3b * fVar18 - fVar2b * fVar13) + fVar4 * fVar15) * m[8]) -
              ((fVar3b * fVar19 - fVar2b * fVar14) + fVar1c * fVar15) * m[12];

    if (det == 0.0f) {
        const f32 identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(r, identity, sizeof identity);
        return;
    }

    det = 1.0f / det;
    f32 o[16];
    o[0] = fVar10c * det;
    o[1] = -(((fVar11 * m[1] - m[9] * fVar13) + m[13] * fVar14) * det);
    o[2] = ((fVar18 * m[1] - m[5] * fVar13) + m[13] * fVar15) * det;
    o[3] = -(((fVar19 * m[1] - m[5] * fVar14) + m[9] * fVar15) * det);
    o[4] = -(((m[4] * fVar11 - fVar18 * m[8]) + m[12] * fVar19) * det);
    o[5] = ((m[0] * fVar11 - fVar13 * m[8]) + m[12] * fVar14) * det;
    o[6] = -(((m[0] * fVar18 - m[4] * fVar13) + m[12] * fVar15) * det);
    o[7] = ((m[0] * fVar19 - m[4] * fVar14) + fVar15 * m[8]) * det;
    o[8] = ((m[4] * fVar24 - fVar16 * m[8]) + m[12] * fVar17) * det;
    o[9] = -(((m[0] * fVar24 - fVar20 * m[8]) + m[12] * fVar21) * det);
    o[10] = ((m[0] * fVar16 - m[4] * fVar20) + m[12] * fVar6) * det;
    o[11] = -(((m[0] * fVar17 - m[4] * fVar21) + fVar6 * m[8]) * det);
    o[12] = -(((m[4] * fVar12 - fVar22 * m[8]) + m[12] * fVar23) * det);
    o[13] = ((m[0] * fVar12 - fVar7 * m[8]) + m[12] * fVar8) * det;
    o[14] = -(((m[0] * fVar22 - m[4] * fVar7) + m[12] * fVar9c) * det);
    o[15] = ((m[0] * fVar23 - m[4] * fVar8) + fVar9c * m[8]) * det;
    std::memcpy(r, o, sizeof o);
}

OcclusionView makeOcclusionView(const DeviceCamera& dev, const f32 nearPlane[4], f32 farDistance) {
    const f32* c = dev.cameraToWorld;
    const f32* P = dev.projection;

    // The camera turned about the vertical only (device +0x120 ...): rows right, up, forward, position
    f32 W[16];
    W[3] = c[3];   // +0x12C
    W[7] = c[7];   // +0x13C
    W[11] = c[11]; // +0x14C
    W[12] = c[12];
    W[13] = c[13];
    W[14] = c[14];
    W[15] = c[15];
    const f32 right = std::sqrt(c[1] * c[1] + c[0] * c[0]);
    if (right != 0.0f) {
        const f32 inv = 1.0f / right;
        W[0] = c[0] * inv;
        W[1] = c[1] * inv;
        W[2] = inv * 0.0f;
    } else {
        W[0] = W[1] = W[2] = 0;
    }

    W[4] = 0;
    W[5] = 0;
    W[6] = 1.0f;
    const f32 lean = std::sqrt(c[4] * c[4] + c[5] * c[5]);  // the up axis' x and y (+0x130, +0x134)
    const f32 forward = std::sqrt(c[9] * c[9] + c[8] * c[8]);
    if (forward != 0.0f) {
        const f32 inv = 1.0f / forward;
        W[8] = c[8] * inv;
        W[9] = c[9] * inv;
        W[10] = inv * 0.0f;
    } else {
        W[8] = W[9] = W[10] = 0;
    }

    f32 V[16];
    matrixRigidInverse(V, W);

    // The projection, narrowed: x scaled by the up axis' lean against the lens (not below 0.1) and 0.8,
    // the depth range fixed (z' = 1.01 z - 1.01 over w = z)
    f32 Pn[16];
    Pn[1] = P[1];
    Pn[2] = P[2];
    Pn[3] = P[3];
    Pn[4] = P[4];
    Pn[5] = P[5];
    Pn[6] = P[6];
    Pn[7] = P[7];
    Pn[8] = P[8];
    Pn[9] = P[9];
    Pn[11] = P[11];

    Pn[12] = P[12];
    Pn[13] = P[13];
    Pn[15] = P[15];
    f32 scale = c[6] - lean / P[5];  // +0x138 - lean / P11
    if (scale - 0.1f < 0.0f) scale = 0.1f;
    Pn[0] = scale * P[0] * 0.8f;
    Pn[10] = 1.0100f;   // 0x3F80A4AA
    Pn[14] = -1.0100f;  // 0xBF80A4AA
    {
        const u32 up = 0x3F80A4AAu, down = 0xBF80A4AAu;
        std::memcpy(&Pn[10], &up, 4);
        std::memcpy(&Pn[14], &down, 4);
    }

    f32 invP[16];
    matrixInverse(invP, Pn);
    OcclusionView v;
    matrixProduct(v.toClip, V, Pn);
    matrixProduct(v.fromClip, invP, W);
    std::memcpy(v.viewProj, dev.viewProj, sizeof v.viewProj);
    for (int i = 0; i < 4; i++) v.nearPlane[i] = nearPlane[i];
    v.farDistance = farDistance;
    v.orthographic = P[11] == 0.0f;
    v.direction[0] = c[8];
    v.direction[1] = c[9];
    v.direction[2] = c[10];
    v.eye[0] = c[12];
    v.eye[1] = c[13];
    v.eye[2] = c[14];

    return v;
}

OcclusionView occlusionViewForCamera(const f32 eye[3], const f32 right[3], const f32 up[3], const f32 forward[3],
                                     f32 fovY, f32 aspect, f32 zNear, f32 zFar, const f32 nearPlane[4],
                                     f32 farDistance) {
    DeviceCamera dev;
    f32* c = dev.cameraToWorld;
    for (int i = 0; i < 3; i++) {
        c[i] = right[i];
        c[4 + i] = up[i];
        c[8 + i] = forward[i];
        c[12 + i] = eye[i];
    }

    c[15] = 1.0f;
    const f32 ys = 1.0f / std::tan(fovY * 0.5f);
    f32* P = dev.projection;
    P[0] = ys / aspect;
    P[5] = ys;
    P[10] = zFar / (zFar - zNear);
    P[11] = 1.0f;
    P[14] = -zNear * zFar / (zFar - zNear);
    f32 view[16];
    matrixRigidInverse(view, c);
    matrixProduct(dev.viewProj, view, P);

    return makeOcclusionView(dev, nearPlane, farDistance);
}

}  // namespace LyN::K3D
