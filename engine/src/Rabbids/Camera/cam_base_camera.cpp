#include "Rabbids/Camera/cam_base_camera.h"

#include <cmath>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

CAM_BaseCamera::CAM_BaseCamera(const reflx::View& camera) {
    // The registration 0x10190EF0's fields; the constructor 0x101906B0: no target, zoom 1, no
    // blend, +0x40 the identity, +0x84 −1
    Tuning t(camera, kClassName);
    displayTarget = t.i("m_DisplayTarget");
    focaleCurrent = t.f("m_Focale_Current");
    m_cameraContext = t.i("m_cameraContext");
}

void CAM_BaseCamera::reset() {
    // 0x10190E80
    g_AIFunctionTable->OBJ_ApplyRankSet(object, 50);
    g_AIFunctionTable->OBJ_RenderRankSet(object, 50);
    blend_ = 0;
    blendTime_ = 0;
    zoom = 1;
    blendFrom_ = core::Mat4{};  // 0x10048FB0
}

void CAM_BaseCamera::contextSet(i32 context) {
    // 0x10190A00
    if (context == m_cameraContext) return;
    m_cameraContext = context;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

void CAM_BaseCamera::cameraUpdate(f32 dt) {
    // 0x10190C40
    core::Mat4 m;
    object->matrixGetM44(&m);  // vt+0x3C
    if (target_) {
        // The target's vt+0 (0x10051070): its puppet's vt+0x15C (the first-person puppet's head
        // frame, 0x10074C50), else the actor object's matrix
        if (const HumanPuppet* p = target_->puppet())
            m = p->headFrame();
        else
            target_->object->matrixGetM44(&m);
    }

    view(m, dt);       // vt+0x44
    blendStep(m, dt);  // 0x10190AD0
    viewAfter(m, dt);  // vt+0x48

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
    object->matrixSetM44(&m);  // vt+0x40
}

void CAM_BaseCamera::blendStep(core::Mat4& m, f32 dt) {
    // 0x10190AD0: +0x38 runs from 1 to 0 over the blend time (at once when it's below 1e-7); the
    // rotation from +0x40's toward the view's by the curve's factor of 1 − +0x38 (0x102FEFB0,
    // rebuilt from their quaternions), the position by the same factor clamped to 0..1; the focal
    // from +0x80 to +0x84 by the factor, when they're positive. The player camera's data's blend
    // times are 0 and both factor curves fall from 1 to 0, so a switch blends once with the factor
    // 0: +0x40's view and the focal it started from (docs/player.md, Camera, The modes)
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

void CAM_BaseCamera::blendStart(const core::Mat4& from, f32 time, f32 focalTo, MathCurve* curve) {
    // 0x10190A30
    blendTime_ = time;
    blend_ = 1.0f;
    blendFrom_ = from;
    focalFrom_ = focaleCurrent;
    focalTo_ = focalTo;
    blendCurve_ = curve;
}

}  // namespace rabbids
