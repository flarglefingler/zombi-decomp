#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::EnumListEnumManager (hash 0xCC36BD79, size 0x48, registration 0x102C6AA0, constructor
// 0x102C6A00, vtable 0x1034C340): lists of enum ids with weights, by list id, which registers itself
// with the characters manager by its type at its init (0x102C69C0 -> 0x102BC860: the map +0xD0;
// the first of a type wins): 1 the heads' lists (MNG_Heads_List), 2 the skin sets' (MNG_Material_List),
// 3 the textile sets' (MNG_Color_List), 6 the accessories' (MNG_Accessories_List). The outfits' look
// picks from them (rabbids::Shape_Manager, 0x102BD180). docs/gameplay/zombies.md 7.7.
namespace rabbids {

class EnumListEnumManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumListEnumManager";

    // rabbids::WeightedChoice (0xC bytes): m_Id (an enum's m_value) +0, m_Weight +8
    struct Choice {
        i32 id = 0;
        f32 weight = 0;
    };

    // rabbids::EnumListEnumManager::ListEnumId (0x18 bytes in m_List, +0x38: data +0x3C, count
    // +0x40): m_Id +0, m_EnumList +8 (data +0xC, count +0x10)
    struct List {
        i32 id = 0;
        std::vector<Choice> choices;
    };

    explicit EnumListEnumManager(const reflx::View& values);

    // vt+0x14 (0x102C69C0): registered with the characters manager (the AI manager's +0x8C,
    // 0x102BC860)
    void init() override;

    i32 type() const { return type_; }  // +0x30 m_MngType

    // 0x102C6850: an id picked by weight from the list `id` with the gamecode's random table (one
    // draw × the weights' sum; the first whose running remainder falls to 0 or below); 0 without
    // the list or when it's empty (no draw then)
    i32 pick(i32 id) const;

private:
    i32 type_ = 0;
    std::vector<List> lists_;
};

}  // namespace rabbids
