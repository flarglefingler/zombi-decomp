#include "Actions/MagicBox.h"

#include "EdgeAnimation/Quaternion.h"
#include "Math/matrix.h"

namespace LyN::Actions {

Gear::Mat4 magicBoxSample(const LyN::EdgeAnimation::Animation& animation, const LyN::EdgeAnimation::Skeleton& skeleton,
                          f32 time, u32 joint) {
    // 0x6E2C40 on 0xAA5040 -> 0xAA45B0
    const LyN::EdgeAnimation::JointPose p = animation.evaluateJoint(time, skeleton, joint);
    const LyN::EdgeAnimation::Quat& q = p.rotation;
    const f32 len = (q.x * q.x + q.z * q.z) + (q.y * q.y + q.w * q.w);
    const f32 r = LyN::EdgeAnimation::rsqrtEstimate(len);

    auto unit = [&](f32 c) {
        const f32 u = r * c;
        return u + (0.5f - (r * r) * (0.5f * len)) * u;
    };

    const f32 x = unit(q.x), y = unit(q.y), z = unit(q.z), w = unit(q.w);
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    const f32 sx = p.scale[0], sy = p.scale[1], sz = p.scale[2];
    Gear::Mat4 m;
    const f32 v[16] = {((1.0f - z * z2) - y * y2) * sx,
                       (x * y2 + z2 * w) * sx,
                       (z * x2 - y2 * w) * sx,
                       0.0f * sx,
                       (x * y2 - z2 * w) * sy,
                       ((1.0f - x * x2) - z * z2) * sy,
                       (y * z2 + x2 * w) * sy,
                       0.0f * sy,
                       (z * x2 + y2 * w) * sz,
                       (y * z2 - x2 * w) * sz,
                       ((1.0f - y * y2) - x * x2) * sz,
                       0.0f * sz,
                       p.translation[0],
                       p.translation[1],
                       p.translation[2],
                       1.0f};

    for (int i = 0; i < 16; i++) m.m[i] = v[i];
    return m;
}

Gear::Mat4 magicBoxDelta(const Gear::Mat4& P, const Gear::Mat4& J) {
    // 0x7818B0: the rigid inverse of the previous sample (no scale handled)
    Gear::Mat4 I;
    const f32 I0[4] = {P.m[0], P.m[4], P.m[8], 0.0f}, I1[4] = {P.m[1], P.m[5], P.m[9], 0.0f},
              I2[4] = {P.m[2], P.m[6], P.m[10], 0.0f};
    const f32 nx = -P.m[12], ny = -P.m[13], nz = -P.m[14];
    const f32 one[4] = {0, 0, 0, 1};

    for (int c = 0; c < 4; c++) {
        I.m[c] = I0[c];
        I.m[4 + c] = I1[c];
        I.m[8 + c] = I2[c];
        I.m[12 + c] = ((I0[c] * nx + one[c]) + I1[c] * ny) + I2[c] * nz;
    }

    return LyN::Math::mulAffine(J, I);  // 0xB6AD40
}

void magicBoxCompose(Gear::Mat4& acc, const Gear::Mat4& child) {
    Gear::Mat4 t;
    LyN::Math::mul3x3(t, acc, child);  // 0x4B0D20
    t.m[3] = t.m[7] = t.m[11] = 0.0f;
    t.m[12] = acc.m[12] + child.m[12];
    t.m[13] = acc.m[13] + child.m[13];
    t.m[14] = acc.m[14] + child.m[14];
    t.m[15] = 1.0f;
    acc = t;
}

}  // namespace LyN::Actions
