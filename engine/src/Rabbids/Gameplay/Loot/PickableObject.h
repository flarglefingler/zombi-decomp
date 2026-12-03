#pragma once

#include <memory>
#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::PickableObject (hash 0xFBF0AB1A, size 0x648, registration 0x1016A100, constructor
// 0x10168E60, vtable 0x103329A8; a rabbids::Entity): an item the player picks up (the PFB_Pick_*
// prefabs), and the inventory's item instances, which are copies of the item types' pickups
// (docs/gameplay/inventory.md 2.1, 7). Its embedded rabbids::InteractiveCallback (m_PickUpCallback,
// +0x1A8) offers the prompt; its use (0x101698D0) asks the inventory whether the item fits, adds it
// (the loot popup's line comes from the add) and destroys the pickup. Its material animation's
// highlight (the groups 0x33 and 0x34) is switched on at its start.
//
// [I] Not mirrored (docs/deviations.md T71): the save's picked list (m_Save: 0x101BE310 at the
// init, 0x101BFCA0 at the use), the picked triggers (m_PickedUpExecTriggers, 0x102FE8D0), the
// map items' objective (0x102E1280), the game manager's list
// (0x102893A0), the scanner's (m_MustBeScannedToBePickable, the display's other callers), the bat's
// reward variants (Ubisoft's services), the versus modes' use.
// Was: pickable_object.h / pickable_object.cpp (moved only).
namespace Rabbids {

class Inventory;

class PickableObject : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::PickableObject";

    explicit PickableObject(const reflx::View& values);
    ~PickableObject() override;
    static const std::vector<PickableObject*>& allInstances();  // tools only

    void reset() override;             // vt+0x10 (0x1016A0B0)
    void init() override;              // vt+0x14 (0x10169EA0)
    void start() override;             // vt+0x18 (0x10169E70)
    void update1(f32 dt) override;     // vt+0x48 (0x10169490)
    void update3(f32 dt) override;     // vt+0x50 (0x101693B0)

    i32 inventoryType() const { return m_Pickable_InventoryType; }  // m_Pickable_InventoryType (+0x430)
    i32 capacityCount() const { return m_Pickable_CapacityCount; }  // m_Pickable_CapacityCount (+0x434)
    i32 capacityMax() const { return m_Pickable_CapacityMax; }      // m_Pickable_CapacityMax (+0x438)

    // A dropped item's count and maximum (0x100DECD0 writes +0x434, and +0x438 when not negative)
    void capacitySet(i32 count) { m_Pickable_CapacityCount = count; }
    void capacityMaxSet(i32 max) { m_Pickable_CapacityMax = max; }

    // vt+0xF0 (0x102F6510 -> 0x1003A180(2, 0, 0, 0, 0, −1, 0) on the sound helper +0x78): the sound
    // kit's item 2, on its own object (a dropped item's fall)
    void dropSound();

    // 0x10169DB0: with a translation in m_Pickable_Offset (+0x488..+0x490 not all ±0), the object
    // moved by it and turned to the offset's axes (0x10300440: its three rows, the matrix's position
    // kept)
    void offsetApply();

    // +0x640 set: a copy the resources manager's spawner made (0x10238CE0), whose use tells the
    // manager (0x102C4D80)
    void ressourceMarkSet() { ressource_ = true; }

    // Ours (co-op, docs/after-finishing/coop.md 12.28: the host owns the world's items). A copy made while the game runs has
    // the host's number for it (0: a placed pickup, named by its object's save key)
    u32 coopId() const { return coopId_; }
    void coopIdSet(u32 id) { coopId_ = id; }
    // The host: taken by a player (`inventory` given: the item added to it at the pickup's matrix, as use() adds it), then
    // gone as a use leaves it (destroyed, its taken record, its triggers, the resources manager told)
    void takenBy(Inventory* inventory);
    // Another machine's copy of a pickup that is gone: destroyed, nothing else
    void removed() { destroy(); }

    // 0x10169600: the item's instance (+0x4A8), m_TemplateItem_Reference (+0x450) duplicated the
    // first time (OBJ_Duplicate); null without a template
    OBJ* itemInstance();

    // Tools: the callback (its prompt and state) and whether the pickup was taken
    const InteractiveCallback& callback() const { return *m_PickUpCallback; }
    bool picked() const { return picked_; }

    // 0x10169C50: the three highlight groups' layers on or off (+0x620 group 0x34's, +0x621 0x33's,
    // +0x622 the third's), each when it changes (the scanner's opening and closing set the third)
    void display(bool group34, bool group33, bool third);
    bool shown34() const { return shown34_; }  // +0x620
    bool shown33() const { return shown33_; }  // +0x621

protected:
    PickableObject(const reflx::View& values, const char* className);
    InteractiveCallback& pickupCallback() { return *m_PickUpCallback; }
    bool savedPickup() const { return m_Save; }

    // vt+0xE4 (0x10169BB0): update the callback's base/enabled state and highlight.
    // AI_MineTrap overrides this (0x10166D30) to offer only an unarmed pickup.
    virtual void refresh();

    // vt+0xEC (0x101698D0): callback activation; true when picked.
    virtual bool use();

    // vt+0xE8 (0x10169B50): disable/hide the callback and destroy the object.
    virtual void destroy();

    // vt+0xC4 (0x100A09B0): 30
    i32 rank() const override { return 30; }

private:
    // use()'s end once the item is added (0x101698D0's tail): destroyed, the taken record, the triggers, the resources manager
    void taken();

    // 0x101697F0: the callback's begin delegate: with a user whose inventory has no room for the
    // item, m_TextFull for 1.5 s in place of the prompt and no use
    bool beginCheck(Player* player);

    // 0x10169690: the flags off; the first visual's material animation instances (one per entry of
    // its .mat, MATANIM_CreateInstanceAnim) and their layers in groups 0x33 and 0x34
    void highlightFind();

    std::unique_ptr<InteractiveCallback> m_PickUpCallback;  // +0x1A8 m_PickUpCallback
    StringStruct m_TextFull;    // +0x418 m_TextFull
    bool m_Save = false;        // +0x42C m_Save
    bool m_MustBeScannedToBePickable = false;  // +0x42D m_MustBeScannedToBePickable
    i32 m_Pickable_InventoryType = -1;   // m_Pickable_InventoryType (+0x430)
    i32 m_Pickable_CapacityCount = 0;    // m_Pickable_CapacityCount (+0x434)
    i32 m_Pickable_CapacityMax = 0;      // m_Pickable_CapacityMax (+0x438)
    u32 m_TemplateItem_Reference = 0;     // m_TemplateItem_Reference (+0x450)
    OBJRef* item_ = nullptr;  // +0x4A8
    std::vector<ai::Trigger> m_PickedUpExecTriggers;  // +0x49C/0x4A0, m_PickedUpExecTriggers

    // The highlight's layers by .mat entry (10 at most): group 0x33's instances (+0x4B8) and levels
    // (+0x5A8), group 0x34's (+0x508, +0x5D0), the third group's (+0x558, +0x5F8: none found here);
    // −1 none (0x10169030)
    struct Layer {
        i64 instance = -1;
        i32 level = -1;
    };

    static constexpr size_t kLayerSlots = 10;  // the .mat entries a highlight keeps (0x10169690: s < 10)
    Layer group33_[kLayerSlots], group34_[kLayerSlots], third_[kLayerSlots];
    MDF* visual_ = nullptr;  // +0x4B0
    bool shown34_ = false;      // +0x620
    bool shown33_ = false;      // +0x621
    bool shownThird_ = false;   // +0x622
    bool picked_ = false;       // +0x641: picked already (the save's, at the init)
    u32 coopId_ = 0;  // ours: the host's number of a copy made in game (coopIdSet)
    bool ressource_ = false;  // +0x640: a resources manager's copy (its spawner's, 0x10238CE0; cleared by the reset)
    Gear::Mat4 m_Pickable_Offset{};  // +0x458 m_Pickable_Offset (its translation +0x488)
};

}  // namespace Rabbids
