#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::EnumTextileSetManager (MNG_TextileSet_List.obj in _kit_Zombie_Player_Color_Mat_MNG; hash
// 0x8A11E170, size 0x40, registration 0x102C85D0, vtable 0x1034C6F0): the textile sets by enum id,
// each naming the materials of the upper and the lower body; it registers itself with the characters
// manager at its init (0x102C8520: +0xE8). An outfit's skin-set variation (enum 0x38D01994) looks
// its picked material set up here (0x102BD1F0 -> 0x102C84E0), and the set's materials become the
// body's material picks (Shape_Manager 0x1027B110). docs/gameplay/zombies.md 7.7.
namespace rabbids {

class EnumTextileSetManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumTextileSetManager";

    // rabbids::TextileSet (0x20 bytes in m_TextileSetList, +0x30: data +0x34, count +0x38): m_SetId
    // +0, m_UpBodyId +8, m_LowBodyId +0x10, m_OtherId +0x18 (enums' values)
    struct TextileSet {
        i32 id = 0;
        i32 upBody = 0;
        i32 lowBody = 0;
        i32 other = 0;
    };

    explicit EnumTextileSetManager(const reflx::View& values);

    // vt+0x14 (0x102C8520): the characters manager's +0xE8
    void init() override;

    // 0x102C84E0 (the skin sets' lookup too): the set with that id, null without one
    const TextileSet* find(i32 id) const;

private:
    std::vector<TextileSet> sets_;
};

}  // namespace rabbids
