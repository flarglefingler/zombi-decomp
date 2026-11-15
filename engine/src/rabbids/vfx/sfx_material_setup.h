#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "rabbids/reflx/reflection.h"

// rabbids::SFX_MaterialSetup (hash 0xF02C30FB, size 0x50, registration 0x1011EF70, vtable 0x1032BD90;
// the eight Shelter_tapisSol* rugs of the shelters, whose AI is not applied at load: the event lists
// of the shelters' sleep cinematics reference them): every frame it sets which layers of the materials of its
// object's visuals are on. m_Visual lists, per visual of the object (OBJ_MDFGet class 3, in order), one
// m_Level per `.mat` entry, whose m_Sub bytes switch that entry's instance's layers (MATANIM_SetInt
// 0x10000001) on (non-zero) or off. With m_GetVisualFromTBL the visuals are those of the object the
// object's table links to the bone m_BoneHavingVisualInTBL with the id m_BoneChannelId (TBL_ObjGetById).
// docs/formats/material.md, Material animation instances.
namespace rabbids {

class SFX_MaterialSetup final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::SFX_MaterialSetup";

    explicit SFX_MaterialSetup(const reflx::View& values);

    // vt+0x1C (0x1011ECE0, not AIRoot's)
    void zd_Update(f32 dt) override;

private:
    std::vector<std::vector<std::vector<u8>>> visuals_;  // +0x34: m_Visual[visual].m_Level[entry].m_Sub[layer]
    bool fromTable_ = false;                             // +0x40 m_GetVisualFromTBL
    i32 bone_ = 0;                                       // +0x44 m_BoneHavingVisualInTBL (a name hash)
    i32 boneId_ = 0;                                     // +0x48 m_BoneChannelId
};

}  // namespace rabbids
