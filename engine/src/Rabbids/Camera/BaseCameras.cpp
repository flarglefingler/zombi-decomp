#include "Rabbids/Camera/BaseCameras.h"

#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Reflection.h"

// BaseCameras (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   cam_base_camera.cpp                           (no class of its own)
//   cam_cinematic_camera.cpp                      (no class of its own)
//   cam_mode_params.cpp                           (no class of its own)

namespace Rabbids {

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
    blendFrom_ = Gear::Mat4{};  // 0x10048FB0
}

void CAM_BaseCamera::contextSet(i32 context) {
    // 0x10190A00
    if (context == m_cameraContext) return;
    m_cameraContext = context;
    if (ViewportManager* views = ViewportManager::instance()) views->layout();
}

void CAM_BaseCamera::cameraUpdate(f32 dt) {
    // 0x10190C40
    Gear::Mat4 m;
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

void CAM_BaseCamera::blendStep(Gear::Mat4& m, f32 dt) {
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

void CAM_BaseCamera::blendStart(const Gear::Mat4& from, f32 time, f32 focalTo, MathCurve* curve) {
    // 0x10190A30
    blendTime_ = time;
    blend_ = 1.0f;
    blendFrom_ = from;
    focalFrom_ = focaleCurrent;
    focalTo_ = focalTo;
    blendCurve_ = curve;
}

CAM_CinematicCamera::CAM_CinematicCamera(const reflx::View& camera) : CAM_BaseCamera(camera) {
    // The registration 0x10192210's fields. The constructor 0x10191C00 clears the object
    // references and +0xAC..+0xB8.
    Tuning t(camera, kClassName);
    m_TargetBone = t.i("m_TargetBone");
    emptyObjectKey_ = t.key("m_EmptyObject");
}

void CAM_CinematicCamera::reset() {
    // 0x10192170
    boneObject_ = nullptr;
    kit_ = nullptr;
    CAM_BaseCamera::reset();  // 0x10190E80
    kit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
}

void CAM_CinematicCamera::init() {
    // 0x10192030: with a bone, an m_EmptyObject and no copy of it yet, the copy (OBJ_Duplicate,
    // kept at +0xAC); then, when the camera's object has a skeleton (MDF 6) with that bone and a
    // table (MDF 7), the copy linked to the bone (TBL_LinkCreate). The copy stays the view's
    // object without the link.
    if (m_TargetBone == -1 || boneObject_) return;
    OBJ* empty = emptyObjectKey_ ? g_ai_EngineInterface->levelObjectGet(emptyObjectKey_) : nullptr;
    if (!empty) return;

    boneObject_ = g_AIFunctionTable->OBJ_Duplicate(empty);

    MDF* skeleton = g_AIFunctionTable->OBJ_MDFGet(object, 6, 0);
    MDF* table = g_AIFunctionTable->OBJ_MDFGet(object, 7, 0);
    if (!skeleton || !table) return;
    if (!g_AIFunctionTable->SKL_BoneExists(skeleton, m_TargetBone)) return;
    g_AIFunctionTable->TBL_LinkCreate(table, m_TargetBone, boneObject_);
}

CamModeParams camModeParamsCustom(OBJ* object, i32 actionSet, const Gear::Mat4& matrix, f32 firstToThird,
                                  f32 thirdToFirst, f32 focal, bool flag2C, bool flag2D, bool collide) {
    // 0x100F5290 (on a block 0x100F46A0 made)
    CamModeParams q;
    q.camMode = 5;
    q.object = object;  // 0x1000B810
    q.matrix = matrix;
    q.firstToThirdTime = firstToThird;
    q.flag2C = flag2C;
    q.thirdToFirstTime = thirdToFirst;
    q.flag2D = flag2D;
    q.focal = focal;
    q.collide = collide;
    q.actions.clear();

    // The action sets: 0, 100, ..., 1000 the four actions after 20 times the hundreds (0x100F55EE's
    // range), 1 to 4 above them one of the four (0x100F5650)
    if (actionSet >= 0 && actionSet <= 1004) {
        const i32 g = actionSet / 100, sub = actionSet % 100;
        if (sub == 0)
            for (i32 a = 20 * g + 1; a <= 20 * g + 4; a++) q.actions.push_back(a);
        else if (sub <= 4)
            q.actions.push_back(20 * g + sub);
    }

    return q;
}

}  // namespace Rabbids
