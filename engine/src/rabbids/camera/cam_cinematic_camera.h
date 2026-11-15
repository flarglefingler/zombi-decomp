#pragma once

#include "rabbids/camera/cam_base_camera.h"

// rabbids::CAM_CinematicCamera (hash 0x86410790, size 0xBC, registration 0x10192210, constructor
// 0x10191C00, vtable 0x10335A10; base rabbids::CAM_BaseCamera): a camera whose view is an object
// hung on a bone of its own skeleton, which a cinematic's animation track plays. Its data:
// m_TargetBone (+0x8C), the bone; m_EmptyObject (+0xA4), the object copied onto it;
// m_CCTVMode_Object (+0x90) and m_CCTVMode_ObjectOffset (+0x98), which nothing of this class
// reads. Four level cameras are of this class: the Circus button's
// (CineCam_CBrkLnChurch_PrezButton), the bunker's injection, the Ravens' flat's fall and the
// ending's (CineCam_CThaToCI_TOWER_EvacFINAL). The player's camera derives from it in the DLL
// with no m_EmptyObject (cam_playable_actor_camera.h). docs/gameplay/flow/scripts.md, Cinematic
// cameras.
namespace rabbids {

class CAM_CinematicCamera final : public CAM_BaseCamera {
public:
    static constexpr const char* kClassName = "rabbids::CAM_CinematicCamera";

    explicit CAM_CinematicCamera(const reflx::View& camera);

    // vt+0x10 (0x10192170): the bone's object forgotten (+0xAC), the base's reset, the object's
    // action kit (MDF 0xF, +0xB0), +0xB8 and +0xB4 cleared
    void zd_Reset() override;

    // vt+0x14 (0x10192030): the bone's object made and linked
    void zd_Init() override;

    // vt+0x54 (0x10192140): the bone's object when there's one, else its own
    zd_OBJ* viewObject() const override { return boneObject_ ? boneObject_ : object; }

private:
    i32 targetBone_ = -1;           // +0x8C m_TargetBone
    u32 emptyObjectKey_ = 0;        // +0xA4 m_EmptyObject
    zd_OBJ* boneObject_ = nullptr;  // +0xAC: m_EmptyObject's copy
    zd_MDF* kit_ = nullptr;         // +0xB0
};

}  // namespace rabbids
