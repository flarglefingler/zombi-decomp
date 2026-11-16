#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::EnumSkinSetManager (MNG_SkinSet_List.obj in _kit_Zombie_Player_Color_Mat_MNG; registration
// near 0x102C80E0, constructor 0x102C8080): the skin sets by enum id, each naming the materials of
// the head, the upper body and the lower body; it registers itself with the characters manager at
// its init (0x102C8040: +0xE4). Only the lookup the looks' picks read is mirrored (0x102C84E0).
// docs/gameplay/zombies.md 7.7.
namespace rabbids {

class EnumSkinSetManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumSkinSetManager";

    // rabbids::SkinSet (0x20 bytes in m_SkinSetList, +0x30: data +0x34, count +0x38): m_SetId +0,
    // m_HeadId +8, m_UpBodyId +0x10, m_LowBodyId +0x18 (enums' values)
    struct SkinSet {
        i32 id = 0;
        i32 head = 0;
        i32 upBody = 0;
        i32 lowBody = 0;
    };

    explicit EnumSkinSetManager(const reflx::View& values);

    // vt+0x14 (0x102C8040): the characters manager's +0xE4
    void init() override;

    // 0x102C84E0: the skin set with that id, null without one
    const SkinSet* find(i32 id) const;

private:
    std::vector<SkinSet> sets_;
};

}  // namespace rabbids
