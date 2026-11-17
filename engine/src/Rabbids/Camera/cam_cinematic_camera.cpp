#include "Rabbids/Camera/cam_cinematic_camera.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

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

}  // namespace Rabbids
