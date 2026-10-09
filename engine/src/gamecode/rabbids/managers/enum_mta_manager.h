#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "reflx/reflection.h"

// rabbids::EnumMtaManager (MNG_Material_Definition.obj in _kit_Zombie_Player_Color_Mat_MNG;
// registration near 0x102C71B0, constructor 0x102C7110): the outfits' materials by enum id, each with
// the colour list it takes its colour from (m_DependancyId); it registers itself with the
// characters manager at its init (0x102C70D0: +0xE0). Only the lookup the looks' picks read is
// mirrored (0x102C7020); the materials themselves (m_Mta, ai::MaterialRef) wait for the colours'
// application. docs/gameplay/zombies.md 7.7.
namespace rabbids {

class EnumMtaManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumMtaManager";

    explicit EnumMtaManager(const reflx::View& values);
    // vt+0x14 (0x102C70D0): the characters manager's +0xE0
    void zd_Init() override;

    // 0x102C7020: the m_DependancyId (a colour list's id) of the material with that id, 0 without
    // one
    i32 dependancy(i32 id) const;
    // 0x102C7070 -> 0x102BD130: the specified .mta for a skin or garment enum.
    zd_MaterialRef material(i32 id) const;

private:
    // rabbids::EnumMtaManager::MtaId (0x18 bytes in m_MtasList, +0x30: data +0x34, count +0x38):
    // m_Id +0, m_Mta +8, m_DependancyId +0x10
    struct MtaId {
        i32 id = 0;
        zd_MaterialRef material;
        i32 dependancy = 0;
    };
    std::vector<MtaId> mtas_;
};

}  // namespace rabbids
