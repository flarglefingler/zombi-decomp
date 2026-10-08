#pragma once

#include "abi/handles.h"
#include "rabbids/entity/entity.h"
#include "reflx/reflection.h"

// rabbids::PickableObject (hash 0xFBF0AB1A, size 0x648, registration 0x1016A100, constructor
// 0x10168E60, vtable 0x103329A8; a rabbids::Entity): an item the player picks up (the PFB_Pick_*
// prefabs), and the inventory's item instances, which are copies of the item types' pickups
// (docs/gameplay/inventory.md 2.1, 7). What's mirrored: its item's values and its item instance
// (0x10169600: a weapon's entity, which the inventory's selection takes). Its pick-up callback
// (m_PickUpCallback, +0x1A8: the prompt and the use, 0x101698D0) is the pickups' package (inventory.md
// 11, package 3), not yet.
namespace rabbids {

class PickableObject final : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::PickableObject";

    explicit PickableObject(const reflx::View& values);

    i32 inventoryType() const { return inventoryType_; }  // m_Pickable_InventoryType (+0x430)
    i32 capacityCount() const { return capacityCount_; }  // m_Pickable_CapacityCount (+0x434)
    i32 capacityMax() const { return capacityMax_; }      // m_Pickable_CapacityMax (+0x438)
    // 0x10169600: the item's instance (+0x4A8), m_TemplateItem_Reference (+0x450) duplicated the
    // first time (OBJ_Duplicate); null without a template
    zd_OBJ* itemInstance();

protected:
    // vt+0xC4 (0x100A09B0): 30
    i32 rank() const override { return 30; }

private:
    i32 inventoryType_ = -1;   // m_Pickable_InventoryType (+0x430)
    i32 capacityCount_ = 0;    // m_Pickable_CapacityCount (+0x434)
    i32 capacityMax_ = 0;      // m_Pickable_CapacityMax (+0x438)
    u32 templateItem_ = 0;     // m_TemplateItem_Reference (+0x450)
    zd_OBJRef* item_ = nullptr;  // +0x4A8
};

}  // namespace rabbids
