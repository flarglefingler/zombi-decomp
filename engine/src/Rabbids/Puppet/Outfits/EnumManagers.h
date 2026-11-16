#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Handles.h"

// EnumManagers (header): the six outfit lists that the characters cycling manager registers with. Each is a
// reflected manager of the gamecode, built from its values and registered with the cycling manager at its init:
//   EnumColorManager        skin and garment colours by id
//   EnumListEnumManager     weighted enum-id lists by list id (heads, skin sets, textile sets, accessories)
//   EnumMtaManager          the outfits' materials by enum id
//   EnumObjectManager       weighted objects by enum id (outfit templates, zombie heads, head accessories)
//   EnumSkinSetManager      the skin sets (head, upper and lower body materials)
//   EnumTextileSetManager   the textile sets (upper and lower body materials)
// Was: enum_color_manager.h / .cpp, enum_list_enum_manager.h / .cpp, enum_mta_manager.h / .cpp,
// enum_object_manager.h / .cpp, enum_skin_set_manager.h / .cpp, enum_textile_set_manager.h / .cpp.
// Specified by docs/gameplay/zombies.md 3.1, 7.7.

namespace Rabbids {

// MNG_Color_Definition.reflx: skin and garment colours. The DLL's 0x102C60A0 looks up
// m_ColorsList by m_Id and returns m_Color, or 0x7F000000 when absent.
class EnumColorManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumColorManager";
    explicit EnumColorManager(const reflx::View& values);
    void init() override;
    u32 color(i32 id) const;

private:
    struct Entry {
        i32 id;
        u32 rgba;
    };

    std::vector<Entry> colors_;
};

// rabbids::EnumListEnumManager (hash 0xCC36BD79, size 0x48, registration 0x102C6AA0, constructor
// 0x102C6A00, vtable 0x1034C340): lists of enum ids with weights, by list id, which registers itself
// with the characters manager by its type at its init (0x102C69C0 -> 0x102BC860: the map +0xD0;
// the first of a type wins): 1 the heads' lists (MNG_Heads_List), 2 the skin sets' (MNG_Material_List),
// 3 the textile sets' (MNG_Color_List), 6 the accessories' (MNG_Accessories_List). The outfits' look
// picks from them (rabbids::Shape_Manager, 0x102BD180). docs/gameplay/zombies.md 7.7.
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

// rabbids::EnumMtaManager (MNG_Material_Definition.obj in _kit_Zombie_Player_Color_Mat_MNG;
// registration near 0x102C71B0, constructor 0x102C7110): the outfits' materials by enum id, each with
// the colour list it takes its colour from (m_DependancyId); it registers itself with the
// characters manager at its init (0x102C70D0: +0xE0). The look uses both the colour-list
// lookup (0x102C7020) and the material reference (0x102C7070). docs/gameplay/zombies.md 7.7.
class EnumMtaManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumMtaManager";

    explicit EnumMtaManager(const reflx::View& values);

    // vt+0x14 (0x102C70D0): the characters manager's +0xE0
    void init() override;

    // 0x102C7020: the m_DependancyId (a colour list's id) of the material with that id, 0 without
    // one
    i32 dependancy(i32 id) const;

    // 0x102C7070 -> 0x102BD130: the specified .mta for a skin or garment enum.
    MaterialRef material(i32 id) const;

private:
    // rabbids::EnumMtaManager::MtaId (0x18 bytes in m_MtasList, +0x30: data +0x34, count +0x38):
    // m_Id +0, m_Mta +8, m_DependancyId +0x10
    struct MtaId {
        i32 id = 0;
        MaterialRef material;
        i32 dependancy = 0;
    };

    std::vector<MtaId> mtas_;
};

// rabbids::EnumObjectManager (hash 0x79F95F12, size 0x50, registration 0x102C7B80, constructor
// 0x102C7AE0, vtable 0x1034C528): a list of objects by enum id with weights, which registers itself
// with the characters manager at its init (0x102C7AA0 -> 0x102BC8B0): type 1 (m_MngType) an
// outfit family's templates (MNG_Casual_Z_Template...: the map +0xC8 by m_MngId), 4 the zombies'
// heads (MNG_Heads, +0xD8), 2 their accessories (MNG_HeadAccessories, +0xF0). docs/gameplay/
// zombies.md 3.1, 7.7.
class EnumObjectManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::EnumObjectManager";

    // rabbids::EnumObjectManager::ObjectId, 0x24 bytes in m_ObjectsList (+0x40: data +0x44, count
    // +0x48)
    struct ObjectId {
        i32 id = 0;                 // +0x00 m_Id (an enum's m_value)
        u32 object = 0;             // +0x08 m_Object (the object's key)
        i32 dependancy = 0;         // +0x10 m_DependancyId (m_value)
        f32 weight = 0;             // +0x18 m_Weight
        i32 headAccessoryList = 0;  // +0x1C m_HeadAccessoryList (m_value)
    };

    explicit EnumObjectManager(const reflx::View& values);

    // [I] Out of the characters manager's tables when its world goes (the exe's commit resets them
    // before anything asks: the area change drops the old kit's worlds, then WOR_Reinit)
    ~EnumObjectManager() override;

    // vt+0x14 (0x102C7AA0): registered with the characters manager (the AI manager's +0x8C,
    // 0x102BC8B0)
    void init() override;

    i32 type() const { return type_; }  // +0x30 m_MngType
    i32 id() const { return id_; }      // +0x38 m_MngId
    const std::vector<ObjectId>& objects() const { return objects_; }

    // 0x102C7850: the object of the entry with that id (its m_Object), null without one
    OBJ* objectById(i32 id) const;

    // 0x102C78A0 -> 0x102C78B0: an entry picked by weight with the gamecode's random table (one
    // draw × the weights' sum; the first whose running remainder falls to 0.0001 or below), its id
    // into `id`; its object, null when none or its object is
    OBJ* pick(i32* id) const;

    // 0x102C7800 / 0x102C77B0: the entry's m_DependancyId / m_HeadAccessoryList, 0 without one
    i32 dependancy(i32 id) const;
    i32 headAccessoryList(i32 id) const;

private:
    OBJ* object(const ObjectId& entry) const;

    i32 type_ = 0;
    i32 id_ = 0;
    std::vector<ObjectId> objects_;
};

// rabbids::EnumSkinSetManager (MNG_SkinSet_List.obj in _kit_Zombie_Player_Color_Mat_MNG; registration
// near 0x102C80E0, constructor 0x102C8080): the skin sets by enum id, each naming the materials of
// the head, the upper body and the lower body; it registers itself with the characters manager at
// its init (0x102C8040: +0xE4). Only the lookup the looks' picks read is mirrored (0x102C84E0).
// docs/gameplay/zombies.md 7.7.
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

// rabbids::EnumTextileSetManager (MNG_TextileSet_List.obj in _kit_Zombie_Player_Color_Mat_MNG; hash
// 0x8A11E170, size 0x40, registration 0x102C85D0, vtable 0x1034C6F0): the textile sets by enum id,
// each naming the materials of the upper and the lower body; it registers itself with the characters
// manager at its init (0x102C8520: +0xE8). An outfit's skin-set variation (enum 0x38D01994) looks
// its picked material set up here (0x102BD1F0 -> 0x102C84E0), and the set's materials become the
// body's material picks (Shape_Manager 0x1027B110). docs/gameplay/zombies.md 7.7.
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

}  // namespace Rabbids
