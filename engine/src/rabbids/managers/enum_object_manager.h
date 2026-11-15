#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "rabbids/reflx/reflection.h"

// rabbids::EnumObjectManager (hash 0x79F95F12, size 0x50, registration 0x102C7B80, constructor
// 0x102C7AE0, vtable 0x1034C528): a list of objects by enum id with weights, which registers itself
// with the characters manager at its init (0x102C7AA0 -> 0x102BC8B0): type 1 (m_MngType) an
// outfit family's templates (MNG_Casual_Z_Template...: the map +0xC8 by m_MngId), 4 the zombies'
// heads (MNG_Heads, +0xD8), 2 their accessories (MNG_HeadAccessories, +0xF0). docs/gameplay/
// zombies.md 3.1, 7.7.
namespace rabbids {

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
    void zd_Init() override;

    i32 type() const { return type_; }  // +0x30 m_MngType
    i32 id() const { return id_; }      // +0x38 m_MngId
    const std::vector<ObjectId>& objects() const { return objects_; }

    // 0x102C7850: the object of the entry with that id (its m_Object), null without one
    zd_OBJ* objectById(i32 id) const;

    // 0x102C78A0 -> 0x102C78B0: an entry picked by weight with the gamecode's random table (one
    // draw × the weights' sum; the first whose running remainder falls to 0.0001 or below), its id
    // into `id`; its object, null when none or its object is
    zd_OBJ* pick(i32* id) const;

    // 0x102C7800 / 0x102C77B0: the entry's m_DependancyId / m_HeadAccessoryList, 0 without one
    i32 dependancy(i32 id) const;
    i32 headAccessoryList(i32 id) const;

private:
    zd_OBJ* object(const ObjectId& e) const;

    i32 type_ = 0;
    i32 id_ = 0;
    std::vector<ObjectId> objects_;
};

}  // namespace rabbids
