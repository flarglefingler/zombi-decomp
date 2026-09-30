#include "mth/matrix.h"

namespace mth {

core::Mat4 invertAffine(const core::Mat4& a) {
    // 0x4B0A90
    const f32* m = a.m;
    f32 c00 = m[5] * m[10] - m[9] * m[6];
    f32 c10 = m[6] * m[8] - m[4] * m[10];
    f32 c20 = m[9] * m[4] - m[5] * m[8];
    const f32 det = (m[0] * c00 + m[1] * c10) + m[2] * c20;
    f32 r[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (det != 0.0f) {
        const f32 inv = 1.0f / det;
        r[0] = c00 * inv;
        r[8] = c20 * inv;
        r[1] = (m[2] * m[9] - m[1] * m[10]) * inv;
        r[4] = c10 * inv;
        r[2] = (m[1] * m[6] - m[2] * m[5]) * inv;
        r[6] = (m[2] * m[4] - m[0] * m[6]) * inv;
        r[9] = (m[1] * m[8] - m[0] * m[9]) * inv;
        r[10] = (m[0] * m[5] - m[1] * m[4]) * inv;
        r[5] = (m[0] * m[10] - m[2] * m[8]) * inv;
    }
    const f32 tx = -m[12], ty = -m[13], tz = -m[14];
    r[12] = (ty * r[4] + tx * r[0]) + r[8] * tz;
    r[13] = (ty * r[5] + tx * r[1]) + r[9] * tz;
    r[14] = (ty * r[6] + tx * r[2]) + r[10] * tz;
    core::Mat4 o;
    for (int i = 0; i < 16; i++) o.m[i] = r[i];
    return o;
}

core::Mat4 mul(const core::Mat4& a, const core::Mat4& b) {
    // 0x4B0EE0
    core::Mat4 o;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++) {
            f32 v = (a.m[4 * i] * b.m[j] + a.m[4 * i + 1] * b.m[4 + j]) + a.m[4 * i + 2] * b.m[8 + j];
            if (i == 3) v = v + b.m[12 + j];
            o.m[4 * i + j] = v;
        }
    o.m[3] = o.m[7] = o.m[11] = 0;
    o.m[15] = 1;
    return o;
}

core::Mat4 mulAffine(const core::Mat4& a, const core::Mat4& b) {
    // 0xB6AD40
    core::Mat4 o;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            f32 v = (a.m[4 * i] * b.m[j] + a.m[4 * i + 1] * b.m[4 + j]) + a.m[4 * i + 2] * b.m[8 + j];
            if (i == 3) v = v + b.m[12 + j];
            o.m[4 * i + j] = v;
        }
    return o;
}

void mul3x3(core::Mat4& out, const core::Mat4& a, const core::Mat4& b) {
    // 0x4B0D20 (a and b may be out: the result is formed first)
    f32 r[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[3 * i + j] = (a.m[4 * i] * b.m[j] + a.m[4 * i + 1] * b.m[4 + j]) + a.m[4 * i + 2] * b.m[8 + j];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) out.m[4 * i + j] = r[3 * i + j];
}

}  // namespace mth
