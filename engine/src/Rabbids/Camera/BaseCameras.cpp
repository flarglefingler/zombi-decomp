#include "Rabbids/Camera/BaseCameras.h"

#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Reflection.h"

// The cameras of the game's views (BaseCameras.h). This file holds the code of three parts:
//   CAM_BaseCamera       the camera the views manager puts in its views: its fields, its reset, its update
//                        (the view's hooks, the blend toward the view, the orthonormalised frame) and the blend
//   CAM_CinematicCamera  the camera whose view is an object hung on a bone of its own skeleton
//   camModeParamsCustom  the block of parameters for the player camera's custom mode (mode 5)
// Was: cam_base_camera.cpp, cam_cinematic_camera.cpp, cam_mode_params.cpp.
// Specified by docs/player.md, Camera; docs/gameplay/flow/scripts.md, Cinematic cameras.

namespace Rabbids {

namespace {

// The object's apply and render ranks the camera's reset sets (0x10190E80)
constexpr i64 kCameraRank = 50;

// The modifier types the cinematic camera asks its object for (OBJ_MDFGet, the component classes in the AI table's
// comment): the skeleton (SKL), the table (TBL, the bone links) and the action kit (0x10192170, 0x10192030)
constexpr i64 kModifierSkeleton = 6;
constexpr i64 kModifierTable = 7;
constexpr i64 kModifierActionKit = 0xF;

// The block 0x100F5290 makes: m_CamMode 5 is the custom camera (CamModeParams::camMode)
constexpr i32 kModeCustom = 5;

// The action sets of the custom camera's block (0x100F55EE's range, 0x100F5650): a set number is a hundred g (0 to 10)
// plus a part; the hundred 0 gives the four actions after 20 g, a part 1 to 4 gives that one of them
constexpr i32 kActionSetLast = 1004;
constexpr i32 kActionSetHundred = 100;
constexpr i32 kActionsPerHundred = 20;
constexpr i32 kActionsInSet = 4;

}  // namespace

CAM_BaseCamera::CAM_BaseCamera(const reflx::View& camera) {
    // The registration 0x10190EF0's fields; the constructor 0x101906B0: no target, zoom 1, no
    // blend, +0x40 the identity, +0x84 −1
    Tuning tuning(camera, kClassName);
    displayTarget = tuning.readInt("m_DisplayTarget");
    focaleCurrent = tuning.readFloat("m_Focale_Current");
    m_cameraContext = tuning.readInt("m_cameraContext");
}

void CAM_BaseCamera::reset() {
    // 0x10190E80
    g_AIFunctionTable->OBJ_ApplyRankSet(object, kCameraRank);
    g_AIFunctionTable->OBJ_RenderRankSet(object, kCameraRank);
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
    Gear::Mat4 frame;
    object->matrixGetM44(&frame);  // vt+0x3C
    if (target_) {
        // The target's vt+0 (0x10051070): its puppet's vt+0x15C (the first-person puppet's head
        // frame, 0x10074C50), else the actor object's matrix
        if (const HumanPuppet* puppet = target_->puppet())
            frame = puppet->headFrame();
        else
            target_->object->matrixGetM44(&frame);
    }

    view(frame, dt);       // vt+0x44
    blendStep(frame, dt);  // 0x10190AD0
    viewAfter(frame, dt);  // vt+0x48

    // Orthonormalised keeping X: Y = Z × X, Z = X × Y, each normalised. The frame's elements: X at 0..2, Y at 4..6,
    // Z at 8..10 (the position at 12..14 is left alone)
    f32* elements = frame.m;
    const f32 yAxisY = elements[0] * elements[10] - elements[8] * elements[2];
    const f32 yAxisZ = elements[1] * elements[8] - elements[9] * elements[0];
    const f32 yAxisX = elements[9] * elements[2] - elements[1] * elements[10];
    const f32 zAxisY = yAxisX * elements[2] - elements[0] * yAxisZ;
    const f32 zAxisZ = elements[0] * yAxisY - yAxisX * elements[1];
    const f32 zAxisX = elements[1] * yAxisZ - elements[2] * yAxisY;
    f32 inverseLength =
        1.0f / std::sqrt((elements[1] * elements[1] + elements[0] * elements[0]) + elements[2] * elements[2]);

    elements[0] = inverseLength * elements[0];
    elements[2] = inverseLength * elements[2];
    elements[1] = inverseLength * elements[1];

    inverseLength = 1.0f / std::sqrt((yAxisX * yAxisX + yAxisY * yAxisY) + yAxisZ * yAxisZ);
    elements[4] = inverseLength * yAxisX;
    elements[5] = inverseLength * yAxisY;
    elements[6] = inverseLength * yAxisZ;

    inverseLength = 1.0f / std::sqrt((zAxisX * zAxisX + zAxisY * zAxisY) + zAxisZ * zAxisZ);
    elements[8] = inverseLength * zAxisX;
    elements[9] = inverseLength * zAxisY;
    elements[10] = inverseLength * zAxisZ;

    object->matrixSetM44(&frame);  // vt+0x40
}

void CAM_BaseCamera::blendStep(Gear::Mat4& frame, f32 dt) {
    // 0x10190AD0: +0x38 runs from 1 to 0 over the blend time (at once when it's below 1e-7); the
    // rotation from +0x40's toward the view's by the curve's factor of 1 − +0x38 (0x102FEFB0,
    // rebuilt from their quaternions), the position by the same factor clamped to 0..1; the focal
    // from +0x80 to +0x84 by the factor, when they're positive. The player camera's data's blend
    // times are 0 and both factor curves fall from 1 to 0, so a switch blends once with the factor
    // 0: +0x40's view and the focal it started from (docs/player.md, Camera, The modes)
    if (blend_ == 0.0f) return;

    if (1e-07f <= blendTime_) {
        f32 remaining = blend_ - dt / blendTime_;
        if (remaining < 0.0f) remaining = 0.0f;
        blend_ = remaining;
    } else {
        blend_ = 0.0f;
    }

    f32 t = 1.0f - blend_;
    if (blendCurve_) t = g_AIFunctionTable->MTH_FloatCurve(blendCurve_, t);

    const f32 viewX = frame.m[12], viewY = frame.m[13], viewZ = frame.m[14];
    frame = matrixSlerp(blendFrom_, frame, t);

    f32 positionFactor = t;
    if (t < 0.0f) positionFactor = 0.0f;
    if (1.0f - t < 0.0f) positionFactor = 1.0f;
    frame.m[12] = (viewX - blendFrom_.m[12]) * positionFactor + blendFrom_.m[12];
    frame.m[13] = (viewY - blendFrom_.m[13]) * positionFactor + blendFrom_.m[13];
    frame.m[14] = (viewZ - blendFrom_.m[14]) * positionFactor + blendFrom_.m[14];

    f32 focal = focalTo_;
    if (0.0f < focal) {
        if (0.0f < focalFrom_) focal = (focal - focalFrom_) * t + focalFrom_;
        focaleCurrent = focal;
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
    Tuning tuning(camera, kClassName);
    m_TargetBone = tuning.readInt("m_TargetBone");
    emptyObjectKey_ = tuning.readKey("m_EmptyObject");
}

void CAM_CinematicCamera::reset() {
    // 0x10192170
    boneObject_ = nullptr;
    kit_ = nullptr;
    CAM_BaseCamera::reset();  // 0x10190E80
    kit_ = g_AIFunctionTable->OBJ_MDFGet(object, kModifierActionKit, 0);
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

    MDF* skeleton = g_AIFunctionTable->OBJ_MDFGet(object, kModifierSkeleton, 0);
    MDF* table = g_AIFunctionTable->OBJ_MDFGet(object, kModifierTable, 0);
    if (!skeleton || !table) return;
    if (!g_AIFunctionTable->SKL_BoneExists(skeleton, m_TargetBone)) return;

    g_AIFunctionTable->TBL_LinkCreate(table, m_TargetBone, boneObject_);
}

CamModeParams camModeParamsCustom(OBJ* object, i32 actionSet, const Gear::Mat4& matrix, f32 firstToThird,
                                  f32 thirdToFirst, f32 focal, bool flag2C, bool flag2D, bool collide) {
    // 0x100F5290 (on a block 0x100F46A0 made)
    CamModeParams params;
    params.camMode = kModeCustom;
    params.object = object;  // 0x1000B810
    params.matrix = matrix;
    params.firstToThirdTime = firstToThird;
    params.flag2C = flag2C;
    params.thirdToFirstTime = thirdToFirst;
    params.flag2D = flag2D;
    params.focal = focal;
    params.collide = collide;
    params.actions.clear();

    // The action sets: 0, 100, ..., 1000 the four actions after 20 times the hundreds (0x100F55EE's
    // range), 1 to 4 above them one of the four (0x100F5650)
    if (actionSet >= 0 && actionSet <= kActionSetLast) {
        const i32 hundreds = actionSet / kActionSetHundred;
        const i32 part = actionSet % kActionSetHundred;
        if (part == 0) {
            for (i32 action = kActionsPerHundred * hundreds + 1;
                 action <= kActionsPerHundred * hundreds + kActionsInSet; action++)
                params.actions.push_back(action);
        } else if (part <= kActionsInSet) {
            params.actions.push_back(kActionsPerHundred * hundreds + part);
        }
    }

    return params;
}

}  // namespace Rabbids
