#include "rabbids/player/cam_playable_actor_camera.h"

#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

CAM_PlayableActorCamera::CAM_PlayableActorCamera(const reflx::View& camera) {
    // The registration 0x10195CD0's fields (m_Focale_Current, +0x28, its base's)
    Tuning t(camera, kClassName);
    focaleCurrent = t.f("m_Focale_Current");
    firstToThirdTime_ = t.f("m_FirstToThirdBlendTime");
    firstToThirdCurve_ = curveGet(t.key("m_FirstToThirdBlendFactor"));
    thirdToFirstTime_ = t.f("m_ThirdToFirstBlendTime");
    thirdToFirstCurve_ = curveGet(t.key("m_ThirdToFirstBlendFactor"));
    camMode_ = t.i("m_CamMode");
    boneOffset_ = t.v("m_Attached_To_Bone_Offset");
    boneFocal_ = t.f("m_Attached_To_Bone_Focale");
    lookToAimOffset_ = t.v("m_Look_To_Aim_Offset");
    lookToAimFocal_ = t.f("m_Look_To_Aim_Focale");
    localOffset_ = t.v("m_Local_Offset");
    localAngle_ = t.v("m_Local_Angle");
    localFocal_ = t.f("m_Local_Offset_Focale");
    globalOffset_ = t.v("m_Global_Offset");
    globalAngle_ = t.v("m_Global_Angle");
    globalFocal_ = t.f("m_Global_Offset_Focale");
    objectFocal_ = t.f("m_Attached_To_Object_Focale");
    customFocal_ = t.f("m_CustomCam_Focale");
    // (The constructor 0x10192890: +0x164 and +0x1A4 the identity, +0x1F8 too, +0x238 set.)
    // m_EmptyObject is null in the instance, so the view object is the camera itself (0x10195860)
}

void CAM_PlayableActorCamera::zd_Reset() {
    // 0x10192170 -> 0x10190E80: apply rank 50 (the render rank, also 50, isn't mirrored), no
    // blend, no zoom, the blend's start matrix the identity; the object's action kit (MDF 0xF, the
    // shakes' Cam_Shk.ack); +0xB8 cleared; not dead (without the death's sound)
    g_AIFunctionTable->OBJ_ApplyRankSet(object, 50);
    blend_ = 0;
    blendTime_ = 0;
    zoom = 1;
    blendFrom_ = core::Mat4{};
    kit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
    if (dead_) dead_ = false;
}

void CAM_PlayableActorCamera::zd_Init() {
    // 0x10195860: first person; (0x10192030: the m_EmptyObject's bone link, none); the data's
    // blend times kept for the requests that don't give theirs; no request; the view limits
    // (+0x154: −1, 1, −1, 1) and the last view the identity. [I] The custom camera's object
    // (m_CustomCam_Object, GPE_Camera.obj: its apply rank below the camera's and its action kit
    // and skeleton, +0x258 / +0x25C) is for mode 5 in the third person: not mirrored
    mode_ = 1;
    firstToThirdTime0_ = firstToThirdTime_;
    thirdToFirstTime0_ = thirdToFirstTime_;
    request_ = 0;
    flag1ED_ = false;
    lag_[0] = lag_[1] = 0;
    lastView_ = core::Mat4{};
    collide_ = true;
}

void CAM_PlayableActorCamera::zd_Update(f32 dt) {
    // 0x10195AC0: the view (0x10190C40). [I] Then, not mirrored: the screen's water effect while
    // the camera is below the puppet's water level (+0x294) or the actor's +0x310 (vt+0x12C,
    // 0x100E5130 / 0x100E5270, the camera's +0x300)
    if (target_ && target_->puppet()) update(dt);
}

void CAM_PlayableActorCamera::update(f32 dt) {
    // 0x10190C40: M = the target's head frame (its vt+0, the puppet's 0x10074C50, over the object's
    // matrix it was given); the view (vt+0x44); the blend (0x10190AD0); vt+0x48 (0x101945F0: the
    // third person's sphere cast, only for a third-person puppet, kind 2: [I] not mirrored, the
    // player's is first person)
    core::Mat4 m = target_->puppet()->headFrame();
    view(m, dt);
    blend(m, dt);
    // Orthonormalised keeping X: Y = Z × X, Z = X × Y, each normalised
    f32* a = m.m;
    const f32 y1 = a[0] * a[10] - a[8] * a[2];
    const f32 y2 = a[1] * a[8] - a[9] * a[0];
    const f32 y0 = a[9] * a[2] - a[1] * a[10];
    const f32 z1 = y0 * a[2] - a[0] * y2;
    const f32 z2 = a[0] * y1 - y0 * a[1];
    const f32 z0 = a[1] * y2 - a[2] * y1;
    f32 inv = 1.0f / std::sqrt((a[1] * a[1] + a[0] * a[0]) + a[2] * a[2]);
    a[0] = inv * a[0];
    a[2] = inv * a[2];
    a[1] = inv * a[1];
    inv = 1.0f / std::sqrt((y0 * y0 + y1 * y1) + y2 * y2);
    a[4] = inv * y0;
    a[5] = inv * y1;
    a[6] = inv * y2;
    inv = 1.0f / std::sqrt((z0 * z0 + z1 * z1) + z2 * z2);
    a[8] = inv * z0;
    a[9] = inv * z1;
    a[10] = inv * z2;
    object->zd_MatrixSetM44(&m);  // vt+0x40
    // The viewport (0x102E0A60, 0x102E0C10): the field of view from the focal, the view from the
    // camera object. [I] Which manager runs it, and when in the frame, isn't traced; nothing moves
    // the camera after its update.
    const int fov = PlayerManager::instance() ? PlayerManager::instance()->options.fov : 60;
    g_AIFunctionTable->CAM_ViewFocalSet(0, focal(fov));
    g_AIFunctionTable->CAM_ViewMatrixSet(0, object);
}

void CAM_PlayableActorCamera::blend(core::Mat4& m, f32 dt) {
    // 0x10190AD0: +0x38 runs from 1 to 0 over the blend time (at once when it's below 1e-7); the
    // rotation from +0x40's toward the view's by the curve's factor of 1 − +0x38 (0x102FEFB0,
    // rebuilt from their quaternions), the position by the same factor clamped to 0..1; the focal
    // from +0x80 to +0x84 by the factor, when they're positive. The data's blend times are 0 and
    // both factor curves fall from 1 to 0, so a switch blends once with the factor 0: +0x40's view
    // and the focal it started from (docs/player.md, Camera, The modes)
    if (blend_ == 0.0f) return;
    if (1e-07f <= blendTime_) {
        f32 b = blend_ - dt / blendTime_;
        if (b < 0.0f) b = 0.0f;
        blend_ = b;
    } else {
        blend_ = 0.0f;
    }
    f32 t = 1.0f - blend_;
    if (blendCurve_) t = g_AIFunctionTable->MTH_FloatCurve(blendCurve_, t);
    const f32 px = m.m[12], py = m.m[13], pz = m.m[14];
    m = matrixSlerp(blendFrom_, m, t);
    f32 c = t;
    if (t < 0.0f) c = 0.0f;
    if (1.0f - t < 0.0f) c = 1.0f;
    m.m[12] = (px - blendFrom_.m[12]) * c + blendFrom_.m[12];
    m.m[13] = (py - blendFrom_.m[13]) * c + blendFrom_.m[13];
    m.m[14] = (pz - blendFrom_.m[14]) * c + blendFrom_.m[14];
    f32 f = focalTo_;
    if (0.0f < f) {
        if (0.0f < focalFrom_) f = (f - focalFrom_) * t + focalFrom_;
        focaleCurrent = f;
    }
}

void CAM_PlayableActorCamera::blendStart(const core::Mat4& from, f32 time, f32 focalTo, zd_MTH_tt_Curve* curve) {
    // 0x10190A30
    blendTime_ = time;
    blend_ = 1.0f;
    blendFrom_ = from;
    focalFrom_ = focaleCurrent;
    focalTo_ = focalTo;
    blendCurve_ = curve;
}

void CAM_PlayableActorCamera::thirdFlagSet(i32 on) {
    // 0x10190A00. [I] On a change, the views' manager (DAT_10395FE4) lays its viewports out again
    // (0x102DF440: CAM_ViewRectSet, and a sound by how many players): not mirrored
    if (on != third_) third_ = on;
}

f32 CAM_PlayableActorCamera::focal(int fovOptionDegrees) const {
    return zoom * focaleCurrent * f32(double(fovOptionDegrees)) * 0.017453292f;
}

}  // namespace rabbids
