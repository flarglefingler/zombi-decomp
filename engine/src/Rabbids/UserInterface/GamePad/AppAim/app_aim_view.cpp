// rabbids::APPAim's view, the sniper's (mode 1) and the scanner's (mode 3) camera: its base at the
// opening (0x101D6CF0's common part) and its turn each shown frame (0x101D6100). docs/gameplay/
// firearms.md 8.8, docs/gameplay/scanner.md 3.
#include <cmath>

#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/human_puppet.h"

namespace rabbids {

void APPAim::viewOpen() {
    // 0x101D6CF0's common part, once an activation (+0x55C's 2): the player camera's matrix (its
    // view object, vt+0x54 -> vt+0x3C) as the base (+0x2BC) and as the object's (vt+0x40); the yaw
    // (+0x2B4) 0, the pitch (+0x2B0) the actor's puppet's (vt+0x94(0)'s vt+0x104); the base levelled
    // by it (its Y and Z turned by −pitch); the base's offset (+0x2FC) from the player's position
    // (0x1019A150). [I] Not mirrored: the command to the actor's puppet at its own position before it
    // (0x1025B880)
#pragma clang fp contract(off)
    if (!player_ || !player_->camera() || !player_->camera()->viewObject()) return;
    player_->camera()->viewObject()->matrixGetM44(&viewBase_);
    if (object) object->matrixSetM44(&viewBase_);
    viewYaw_ = 0.0f;
    const PlayableActor* a = player_->actor;
    const HumanPuppet* p = a ? a->puppet() : nullptr;
    viewPitch_ = p ? p->pitch() : 0.0f;
    viewTurnPitch(viewBase_, -viewPitch_);
    const core::Vec3 pos = a && a->object ? a->object->posGet() : core::Vec3{};
    viewOffset_ = {viewBase_.m[12] - pos.x, viewBase_.m[13] - pos.y, viewBase_.m[14] - pos.z};
}

void APPAim::viewUpdate(f32 dt) {
    // 0x101D6100. The look: with the look action on in the input map's current page (0x1000A7B0:
    // the sniper's 0x107 in page 1, which its opening selects, 0x10196A90(1); the others' 0x11 in
    // page 0), the controller's look this frame (+0x198 / +0x19C, 0x100EFA70) by
    // m_Pad_CoefRotationFromAimView_SniperInZoom2 / 4 (+0xE4 / +0xE8, by the zoom, +0x55C bit 0) or
    // _Scanner (+0xE0), whole (the factor 1). Else the GamePad's gyro (the input map's +0x2CF8 /
    // +0x2CFC, 0x101989F0: the DRC's only; doubled, smoothed over m_Gyro_*ValueMaxStore_ForSmooth
    // samples, by m_Gyro_* and dt or m_Coef_RotationAngleCamera): [I] not mirrored, the pages
    // aren't (the PC's look action is taken as on, docs/deviations.md T81)
#pragma clang fp contract(off)
    if (!player_ || !object) return;
    const PlayableActor* a = player_->actor;
    const core::Vec2 look = a ? a->controller().look() : core::Vec2{};
    f32 coef = 1.0f;  // (the binoculars', mode 2: the look unscaled)

    if (currentType_ == 1)
        coef = zoomAtMin_ ? m_Pad_CoefRotationFromAimView_SniperInZoom2 : m_Pad_CoefRotationFromAimView_SniperInZoom4;
    else if (currentType_ == 3)
        coef = m_Pad_CoefRotationFromAimView_Scanner;
    const f32 dYaw = coef * (look.x * -1.0f);
    const f32 dPitch = coef * look.y;

    // The base at the player's position with its offset
    const core::Vec3 pos = a && a->object ? a->object->posGet() : core::Vec3{};
    viewBase_.m[12] = pos.x + viewOffset_.x;
    viewBase_.m[13] = pos.y + viewOffset_.y;
    viewBase_.m[14] = pos.z + viewOffset_.z;
    core::Mat4 m = viewBase_;

    // The yaw, the scanner's unlimited, else within m_MaxHorizontalAngle (+0x138); the pitch within
    // m_MaxVerticalAngle (+0x134). The base turns by this frame's angles before their limits; the
    // limited ones are kept
    const f32 yaw = viewYaw_ - 1.0f * dYaw;
    const f32 yawLimit = m_MaxHorizontalAngle * 0.017453292f;
    if (currentType_ == 3 || std::fabs(yaw) < yawLimit)
        viewYaw_ = yaw;
    else
        viewYaw_ = (yaw < 0.0f ? -1.0f : 1.0f) * yawLimit;
    viewTurnYaw(m, yaw);
    const f32 pitch = 1.0f * dPitch + viewPitch_;
    const f32 pitchLimit = m_MaxVerticalAngle * 0.017453292f;
    if (std::fabs(pitch) < pitchLimit)
        viewPitch_ = pitch;
    else
        viewPitch_ = (pitch < 0.0f ? -1.0f : 1.0f) * pitchLimit;
    viewTurnPitch(m, pitch);

    recoilKick(dt, m);  // 0x101DCDE0
    if (currentType_ == 3) {
        // The scanner's at the actor's puppet's head (vt+0x94(0)'s vt+0xF0; without one the base's
        // position) 0.17 m along the sight
        core::Vec3 head{m.m[12], m.m[13], m.m[14]};
        if (a) head = a->eye();
        m.m[12] = m.m[4] * 0.17f + head.x;
        m.m[13] = head.y + m.m[5] * 0.17f;
        m.m[14] = head.z + m.m[6] * 0.17f;
    } else if (currentType_ == 1 && ironSight_) {
        // The sniper's iron sight: the view's matrix offset along its Y axis by +0x280, interpolated
        // from m_Model_OffsetY_MinZoom / MaxZoom by 0x101D7A80's zoom fraction
        core::Mat4 s = m;
        const f32 min = std::ldexp(1.0f, -zoomMin_), max = std::ldexp(1.0f, -zoomMax_);
        const f32 fraction = min != max ? (min - zoom_) / (min - max) : 0.0f;
        const f32 offset = modelOffsetMin_ + (modelOffsetMax_ - modelOffsetMin_) * fraction;

        s.m[12] = offset * m.m[4] + m.m[12];
        s.m[13] = m.m[13] + m.m[5] * offset;
        s.m[14] = m.m[14] + m.m[6] * offset;
        ironSight_->matrixSetM44(&s);
        g_AIFunctionTable->OBJ_ControlRenderSet(ironSight_, 1);
        g_AIFunctionTable->OBJ_SetViewportVisibility(ironSight_, 1, 0);
    }

    view_ = m;                    // +0x1EC
    object->matrixSetM44(&m);  // (the object's vt+0x40)
}

void APPAim::recoilKick(f32 dt, core::Mat4& m) {
    // 0x101DCDE0
#pragma clang fp contract(off)
    if (!recoilOn_ || !m_AimSniper_RecoilShoot) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 t = recoilTime_;
    if (ai.MTH_FloatCurveMaxXGet(m_AimSniper_RecoilShoot) < t) {
        recoilTime_ = 0.0f;
        recoilOn_ = false;
        return;
    }

    const core::Vec3 y{m.m[4], m.m[5], m.m[6]};
    const core::Vec3 x{m.m[0], m.m[1], m.m[2]};
    f32 v = ai.MTH_FloatCurve(m_AimSniper_RecoilShoot, t);  // 0x10011490

    if (!zoomAtMin_) v = v * 0.5f;               // (+0x55C bit 0 clear: the second zoom)
    const core::Vec3 lifted{0.0f * v + y.x, 0.0f * v + y.y, 1.0f * v + y.z};
    viewTurnPitch(m, signedAngle(y, lifted, x));  // 0x10300540 about X
    recoilTime_ = dt + recoilTime_;
}

void APPAim::viewTurnYaw(core::Mat4& m, f32 angle) {
    // 0x101D6100: the X, Y and Z rows' x and y turned by the angle about Z
#pragma clang fp contract(off)
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int r = 0; r < 3; r++) {
        f32* v = &m.m[r * 4];
        const f32 x = v[0], y = v[1];
        v[1] = c * y + x * s;
        v[0] = x * c - s * y;
    }
}

void APPAim::viewTurnPitch(core::Mat4& m, f32 angle) {
    // 0x101D6100 / 0x101D6CF0: the Y row turned toward Z by the angle (Y c + Z s, Z c − Y s)
#pragma clang fp contract(off)
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int i = 0; i < 3; i++) {
        const f32 y = m.m[4 + i], z = m.m[8 + i];
        m.m[4 + i] = s * z + y * c;
        m.m[8 + i] = c * z - y * s;
    }
}

}  // namespace rabbids
