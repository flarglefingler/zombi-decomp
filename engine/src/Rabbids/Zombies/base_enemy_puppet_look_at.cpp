#include "Rabbids/Zombies/base_enemy_puppet.h"

#include <cmath>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"

// rabbids::BaseEnemy_Puppet's look-at (0x100CF1F0, 0x100CF7C0, 0x100CF3A0) and its look
// (0x100CF040): docs/gameplay/zombies.md 7.6. The joints go through the AI function table as the
// DLL pushes them (zero-extended to 64 bits).
namespace rabbids {

namespace {
constexpr u32 kHead = 0x07C159A2, kNeck = 0x8023796D, kSpine2 = 0x1630ABF4;
constexpr u32 kLeftEye = 0xF6BB36C7, kRightEye = 0x2DFB118A;  // LeftEye_FACE, RightEye_FACE
constexpr u32 kCamBox = 0x9AB57F8A;
constexpr f32 kHalfPi = 1.5707964f;

// The neck's or head's turn (0x100CF7C0's two blocks): about the object's Z by `r` (its translation
// kept: zeroed for the product, 0x10012790, then put back), then about its own Z (rotateLocalZ,
// inlined there with the same cosf and sinf)
void turn(core::Mat4& m, const core::Mat4& r, f32 own) {
    const f32 tx = m.m[12], ty = m.m[13], tz = m.m[14];
    m.m[12] = m.m[13] = m.m[14] = 0.0f;  // DAT_1039A3B0
    m = mulRows(m, r);
    m.m[12] = tx, m.m[13] = ty, m.m[14] = tz;
    rotateLocalZ(m, own);
}
}  // namespace

core::Vec3 BaseEnemy_Puppet::look() {
    // 0x100CF040
#pragma clang fp contract(off)
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, kHead, &headSight_);  // +0x960
    core::Vec3& s = headSight_;

    // COMISS: a NaN z takes the object's sight, a NaN x, y or z counts as above 1e−4
    const bool nonNull = !(1e-04f >= std::fabs(s.x)) || !(1e-04f >= std::fabs(s.y)) || !(1e-04f >= std::fabs(s.z));
    if (std::fabs(s.z) < 0.8f && nonNull) {
        s.z = 0.0f;
        const f32 k = 1.0f / std::sqrt((s.x * s.x + s.y * s.y) + s.z * s.z);
        s = {s.x * k, s.y * k, s.z * k};
        return s;
    }

    s = object->sightGet();  // vt+0x2C
    return s;
}

void BaseEnemy_Puppet::lookAtUpdate(f32 dt) {
    // 0x100CF1F0
#pragma clang fp contract(off)
    const bool headOn = !effects_.boneCut(kHead);  // 0x10266DA0 on the effects (+0x5D4)
    f32 to = 0.0f;
    if (m_bLookAt_Enabled && headOn && u32(target_.i4C - 1) <= 2u) {  // +0x930, +0xB4
        to = 1.0f;
        lookAtDir_ = target_.look;  // +0x954 = +0x8C
    }

    lookAtWeight_ = moveToward(lookAtWeight_, to, dt * 2.0f);  // 0x100113D0
    if (lookAtWeight_ == 0.0f || !headOn) return;
    const core::Vec3 hp = headPosition();  // vt+0xF0 (0x1008D630: +0x99C, the last frame's)
    const core::Vec3 point{lookAtDir_.x + hp.x, lookAtDir_.y + hp.y, lookAtDir_.z + hp.z};
    const f32 eyeWeight = lookAtWeight_ * 0.9f;   // 0x1031DC54
    const f32 cone = 0.7853982f * 1.1111112f;     // DAT_10357648 × 0x10328AA0 (50°)

    lookAtHeadNeck(kHead, kNeck, kSpine2, lookAtDir_, lookAtWeight_);
    lookAtEye(kLeftEye, kHead, point, eyeWeight, cone, true);
    lookAtEye(kRightEye, kHead, point, eyeWeight, cone, true);
}

void BaseEnemy_Puppet::lookAtHeadNeck(u32 head, u32 neck, u32 parent, core::Vec3 look, f32 w) {
    // 0x100CF7C0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, head) == 0 || ai.SKL_BoneExists(skeleton_, neck) == 0) return;
    core::Mat4 objectMatrix;
    object->matrixGetM44(&objectMatrix);  // vt+0x3C (read, then not used)
    core::Mat4 lh, ln, op;
    ai.SKL_LocalGet(skeleton_, head, &lh);
    ai.SKL_LocalGet(skeleton_, neck, &ln);
    ai.SKL_OwnerGet(skeleton_, parent, &op);
    core::Mat4 n = mulRows(ln, op);  // the neck in the object's space
    core::Mat4 h = mulRows(lh, n);   // the head's

    // The animation's own angles: its locals' sights (0x102FF0C0), the yaws negated
    f32 yawN = 0.0f, pitchN = 0.0f, yawH = 0.0f, pitchH = 0.0f;
    sightAngles({ln.m[4], ln.m[5], ln.m[6]}, &yawN, &pitchN);
    yawN = -yawN;
    sightAngles({lh.m[4], lh.m[5], lh.m[6]}, &yawH, &pitchH);
    yawH = -yawH;

    // The frame: the identity at the head (0x1000C8C0 of DAT_1035C090), toward CamBox while the
    // body's custom flags have 0x10 (the detections' 0x7010), back after (0x102FEFB0)
    core::Mat4 f;
    f.m[12] = h.m[12], f.m[13] = h.m[13], f.m[14] = h.m[14];
    if (customFlags() & 0x10u) {  // vt+0x118
        ai.SKL_OwnerGet(skeleton_, kCamBox, &camBox_);
        camBoxBlend_ = moveToward(camBoxBlend_, 1.0f, ai.TIME_GetDT() * 2.0f);
        f = matrixSlerp(f, camBox_, camBoxBlend_);
        camBoxOn_ = true;
    } else if (camBoxOn_) {
        camBoxBlend_ = moveToward(camBoxBlend_, 0.0f, ai.TIME_GetDT() * 2.0f);
        f = matrixSlerp(f, camBox_, camBoxBlend_);
    }

    // The look in the object's axes, then the frame's; the frame's sight for a null look (COMISS:
    // a NaN component counts as above 1e−7)
    core::Vec3 v;
    if (1e-07f >= std::fabs(look.x) && 1e-07f >= std::fabs(look.y) && 1e-07f >= std::fabs(look.z)) {
        v = {f.m[4], f.m[5], f.m[6]};
    } else {
        ai.OBJ_VecGlobalToLocal(object, &look, &v);
        v = vecInFrame(f, v);  // 0x100247F0
    }

    // Its yaw and pitch (0x102FF0C0's code), the pitch negated past a quarter turn of yaw, times
    // the weight, kept to ±1.5 and ±1.3 (COMISS: a NaN takes the bound) and slewed at 8/s
    f32 yaw = 0.0f, pitch = 0.0f;
    sightAngles(v, &yaw, &pitch);
    if (std::fabs(yaw) > kHalfPi) pitch = -pitch;
    yaw = yaw * w;
    pitch = pitch * w;
    if (!(yaw - -1.5f >= 0.0f)) yaw = -1.5f;
    if (!(1.5f - yaw >= 0.0f)) yaw = 1.5f;
    if (!(pitch - -1.3f >= 0.0f)) pitch = -1.3f;
    if (!(1.3f - pitch >= 0.0f)) pitch = 1.3f;
    lookAtYaw_ = moveToward(lookAtYaw_, yaw, ai.TIME_GetDT() * 8.0f);        // +0xA34
    lookAtPitch_ = moveToward(lookAtPitch_, pitch, ai.TIME_GetDT() * 8.0f);  // +0xA38
    yaw = lookAtYaw_;
    pitch = lookAtPitch_;

    // Scaled down where the animation already turns the same way (0x10011490)
    const f32 a = pitchH + pitchN, b = yawH + yawN;
    if (0.0f < lookAtYaw_ * a && m_LookAt_HorizontalAngleFactor)
        yaw = ai.MTH_FloatCurve(m_LookAt_HorizontalAngleFactor, a) * lookAtYaw_;
    if (0.0f < lookAtPitch_ * b && m_LookAt_VerticalAngleFactor)
        pitch = ai.MTH_FloatCurve(m_LookAt_VerticalAngleFactor, b) * lookAtPitch_;

    // 0.4 of each to the neck, and 0.4 more to the head after it
    const f32 yawPart = yaw * -0.4f, pitchPart = pitch * 0.4f;
    const core::Mat4 r = eulerRotation({0.0f, 0.0f, yawPart});  // 0x102FF2B0
    turn(n, r, pitchPart);
    h = mulRows(lh, n);
    turn(h, r, pitchPart);

    // The locals back (0x1005F560, 0x10012790)
    const core::Mat4 lnNew = mulRows(n, inverseRows(op));
    const core::Mat4 lhNew = mulRows(h, inverseRows(n));
    ai.SKL_LocalSet(skeleton_, neck, &lnNew);
    ai.SKL_LocalSet(skeleton_, head, &lhNew);
}

void BaseEnemy_Puppet::lookAtEye(u32 eye, u32 head, core::Vec3 point, f32 w, f32 cone, bool headAxis) {
    // 0x100CF3A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.SKL_BoneExists(skeleton_, eye) == 0 || ai.SKL_BoneExists(skeleton_, head) == 0) return;
    core::Vec3 pe{};
    ai.SKL_GlobalTranslationGet(skeleton_, eye, &pe);
    const f32 dx = point.x - pe.x, dy = point.y - pe.y, dz = point.z - pe.z;
    const f32 l2 = (dy * dy + dx * dx) + dz * dz;
    if (1e-07f > l2) return;
    const f32 k = 1.0f / std::sqrt(l2);
    const core::Vec3 d{k * dx, k * dy, k * dz};

    // Kept within the cone about the head's sight
    core::Vec3 axis{};
    if (headAxis) ai.SKL_GlobalSightGet(skeleton_, head, &axis);
    const core::Vec3 c = coneClamp(d, axis, cone);  // 0x10300CD0

    // The eye's backward axis blended toward it by the look-at's weight
    core::Vec3 s{};
    ai.SKL_GlobalSightGet(skeleton_, eye, &s);
    const core::Vec3 e{-s.x, -s.y, -s.z};
    core::Vec3 blend{};
    ai.MTH_VecBlendRotate(&e, &c, lookAtWeight_, &blend);  // +0x950
    const core::Vec3 ax{blend.y * e.z - blend.z * e.y, blend.z * e.x - blend.x * e.z, blend.x * e.y - blend.y * e.x};
    if (1e-04f >= std::fabs(ax.x) && 1e-04f >= std::fabs(ax.y) && 1e-04f >= std::fabs(ax.z)) return;
    const f32 kk = 1.0f / std::sqrt((ax.y * ax.y + ax.x * ax.x) + ax.z * ax.z);
    const core::Vec3 n{kk * ax.x, kk * ax.y, kk * ax.z};
    const f32 angle = signedAngle(e, c, n) * w;  // 0x10300540
    core::Mat4 rot;

    ai.MTH_M44FromRotation(&n, angle, &rot);
    core::Mat4 g;
    ai.SKL_GlobalRotationGet(skeleton_, eye, &g);
    const core::Mat4 turned = mulRows(g, rot);
    ai.SKL_GlobalRotationSet(skeleton_, eye, &turned);
}

}  // namespace rabbids
