#pragma once

#include <array>
#include <vector>

#include "core/math.h"
#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::AppInventory (size 0xA10, a rabbids::DRCApplication: constructor 0x101F2C60 over
// 0x101CE120, vtables 0x1033C6A8 / 0x1033C754; DRC_AppInventory.obj, the DRC manager's application
// 12): the GamePad's inventory application, which holds the inventory's counts: 30 slots of {type,
// count, countMax} (a weapon's count is its clip's rounds), the equipped slot and the current type.
// docs/gameplay/inventory.md 2.2–6. What's mirrored is the slots' model (the load, the add, the
// counts, the selection's and the wheel's queries, the shot's and the transfer's counts); its
// screen (its update, the drag and drop, the HUD_COMMANDER elements) is the backpack's
// (inventory.md 9), not yet.
namespace rabbids {

class Inventory;
class PlayableActor;

// The save's inventory layout (rabbids_save::InventoryLayout) and current item
// (rabbids_save::PlayerInventoryState): what the load (0x101F9610) reads
struct zd_InventoryLayout {
    i32 nbSlot = 0;                   // nb_slot
    i32 nbHolster = 0;                // nb_holster (never read: docs/gameplay/inventory.md 2.2)
    u32 hotkeys = 0xFFFFFFFF;         // hotkeyAssignments (4 × 5 bits, 31 = none)
    struct Item {
        i32 type = -1, count = 0, countMax = 0;
    };
    std::vector<Item> items;          // items
    i32 currentItem = -1;             // inventoryState.currentItem
};

class AppInventory final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::AppInventory";
    static constexpr i32 kSlots = 30;

    struct Slot {
        i32 type = -1;     // +0
        i32 count = 0;     // +4
        i32 countMax = 0;  // +8
    };

    explicit AppInventory(const reflx::View& values);

    // vt+0x14 (0x101FF8C0): everything emptied: 30 slots in use, no holsters, nothing equipped or
    // current, not naked, off, not ready
    void zd_Init() override;
    // vt+0x1C (0x101FFB30), which the DRC manager's switch runs: ready once vt+0x80 says so (+0x910);
    // the inventory (+0x90C) from the actor when none; the letter's timer (+0x9FC) counted down to
    // 0. [I] The screen's parts (vt+0x64, the DRC manager's screen states +0x6C8 / +0x6D4, the
    // drag and drop 0x101FCC40, 0x101FD700, 0x101FA990, 0x101FD4B0, 0x101F39A0, 0x101F4790,
    // 0x101FF6A0) are the screens' package (docs/gameplay/inventory.md 11, 4d)
    void zd_Update(f32 dt) override;
    // vt+0x80 (0x101F7F80): the base's (0x101CF0B0), the game player's actor with its puppet's
    // first (vt+0x94(0)) and an inventory, the HUD's GamePad part (+0x9E0); the inventory (+0x90C)
    // taken. [I] The screen's elements it makes once (+0x8E0: the 30 slots' bag_<n>, the 32
    // Loot<n>, …) are the screens' package
    bool ready() override;
    // vt+0x70 (0x101F9ED0): on or off: the base's (0x101CF350: for the inventory the controller's
    // action set only), the game player found; on: the DRC manager's "entering" event (+0x6E0's
    // 0x800, Test_EnterInventory's a frame later), off: its "exiting" (0x1000); changed: off with
    // nothing equipped (or its slot empty), unless the puppet's signal list 0x177C is live, behaviour
    // 0x25 (0x100D8920: the table's, mode 0) started resumably and the looting ended; the actor's
    // weapon flag 2 set on, cleared off (0x100594B0 / 0x100594F0 with the RELOAD prompt). [I] The
    // screen's (+0x970, +0x978.., +0x8C4, +0x9A0, the elements 0x102AF880) and the alert's behaviour
    // 0x3E (the enemy manager's +0x274, the handle +0x9E8) aren't mirrored
    void activeSet(bool on) override;
    // +0x9C4: looting a container (0x101FA320 with one: [I] the containers aren't mirrored, never)
    bool looting() const { return looting_; }
    // 0x101FA320(0): the looting ended (+0x9C8 the container's reference and +0x9C4 cleared; with
    // one and on, its items back 0x101F4690, 0x10093150, 0x10177710: [I] none)
    void lootEnd() { looting_ = false; }

    // --- The load (app_inventory_load.cpp; inventory.md 3.2) ---
    // 0x101F9610: the save's layout into the slots (slotsLoad), the current item taken out
    // (behaviour 0x25), the empty slots counted
    void load(const zd_InventoryLayout& layout);
    // 0x101F9610's first part: the slots in use, the hotkeys and the items into the slots (the torch's
    // state from its item, the counts clamped, the types' instances made); the tools' --give fills
    // the slots this way too (PlayableActor::zd_WeaponGive)
    void slotsLoad(const zd_InventoryLayout& layout);
    // Tools only (docs/deviations.md 7): the first free slot in use loaded with {type, count} as the
    // load loads a slot (PlayableActor::zd_WeaponGive); false when none is free
    bool zd_SlotPut(i32 type, i32 count);

    // --- Adding (app_inventory_add.cpp; inventory.md 6.2, 6.3) ---
    // 0x101F31E0: an item come in (`matrix` where the rest is dropped); what was placed
    i32 add(i32 type, const core::Mat4& matrix, i32 count, i32 countMax);
    // 0x101F77A0: the slots filled; what was placed
    i32 place(i32 type, i32 count, i32 countMax, bool holsterFirst, bool flag, const core::Mat4& matrix);
    // 0x101F8620: whether `count` of `type` fits
    bool fits(i32 type, i32 count) const;

    // --- What the inventory reads (app_inventory.cpp) ---
    // 0x101F6CD0: the count of an ammunition type (101–110) (−1 for others): over the slots in use and
    // the holsters with a backpack and not naked, else over the first 12 slots and the holsters
    i32 ammunition(i32 type) const;
    // 0x101F68B0: the count of an ammunition type (100..111) over the slots in use and the holsters,
    // whatever the backpack; 0 for others
    i32 ammunitionTotal(i32 type) const;
    // 0x101F6E30: the count of a type: a quest item's the quest items' application's (0x10210B30;
    // 0 naked or without it), else over the slots in use and the holsters. ([I] The map pieces'
    // is the macro map's, 0x1021A260, which isn't mirrored: 0)
    i32 countOf(i32 type) const;
    // 0x101F9E80: the slots in use for a backpack (0x214, 0x215, 0x216: m_NbSlotLittleBackpack,
    // _Medium, _Big), unchanged for another type
    void slotsInUseSet(i32 type);
    // 0x101F7030: the current type's slot's count (that slot found again when it no longer holds the
    // type, 0x101F6B20), −1 without
    i32 currentCount();
    // 0x101FA470: the current type, its slot to be found, the search's direction
    void currentSet(i32 type, bool forward);
    // 0x101FA450: the equipped slot the current slot when the current type is `type`
    void equip(i32 type);
    // 0x1024A2E0's: the equipped slot's count − 1 (when not 0; a throwable's emptied stack loses its
    // hotkey, 0x101F9470); false without an equipped slot or with an empty one
    bool shotTaken();
    // 0x101F9240: n rounds of `ammo` moved stack by stack (the first first, 0x101F6710) into the
    // equipped slot, emptied stacks cleared
    void transfer(i32 ammo, i32 n);
    // 0x101F70A0 / 0x101F74B0: the next melee weapon's type from the equipped slot forward, the
    // previous gun's backward (wrapping, skipping the duplicate throwable stacks); −1 none
    i32 nextMelee() const;
    i32 previousGun() const;
    // 0x101F6910: the first weapon slot (the holsters' + 30 first), −1 none
    i32 firstWeaponSlot() const;

    const Slot& slot(i32 i) const { return slots_[size_t(i)]; }
    i32 slotCount() const { return nbSlot_; }        // m_NbSlot (+0xD8)
    i32 equipped() const { return equipped_; }       // +0x8EC
    i32 currentType() const { return currentType_; } // +0x8F0
    i32 currentSlot() const { return currentSlot_; } // +0x8F4
    i32 emptySlots() const { return emptySlots_; }   // +0x138
    bool naked() const { return naked_; }            // +0x9DC
    void inventorySet(Inventory* inventory) { inventory_ = inventory; }  // +0x90C
    i32 holsterCount() const { return nbHolster_; }  // m_NbHolster (+0xDC)
    const Slot& holster(i32 i) const { return holsters_[size_t(i)]; }  // +0x48C's
    // +0x9FC: a letter of Dee just picked (the add of 0x218 sets 1; the update counts it down)
    f32 letterTimer() const { return letterTimer_; }

    // --- The script methods (app_inventory_methods.cpp; docs/gameplay/inventory.md 13) ---
    // 0x101FFF00's: registered with the class registrator after the class
    static void methodsRegister();

private:
    // 0x101F9610's loop: slot i loaded from the layout's item (the torch's state, the clamps, the
    // type's instance)
    void slotLoad(i32 i, const zd_InventoryLayout::Item& item, PlayableActor* actor);
    // 0x101F6B20: the slot of `type` from the equipped slot in the direction (wrapping, skipping
    // the duplicate throwable stacks), or the first one with nothing equipped; −1 none
    i32 findSlot(i32 type, bool forward) const;
    // 0x101F69E0: the slots of the throwable stacks after the first of their type (0x51, 0x52, 0x55,
    // 0x12F), which the searches skip
    std::vector<i32> skipped() const;
    // 0x101F6710: the first stack of `type` into +0x8E8 when none is there yet
    void firstStack(i32 type);
    // 0x101F91E0: the empty slots counted (+0x138)
    void emptyCount();
    // 0x101F9470: the hotkey holding `slot` cleared
    void hotkeyClear(i32 slot);
    // 0x101F4210 / 0x101F42B0: a stack of `type` with room among the holsters / the slots in use
    // topped up from *n; false without one
    bool holsterStack(i32 type, i32* n);
    bool slotStack(i32 type, i32* n);
    // 0x101F6030 / 0x101F6140: a new holster (with none, a free slot among the first 12) / a new
    // slot among those in use takes all of *n; false without a free one
    bool newHolster(i32 type, i32* n, i32 countMax);
    bool newSlot(i32 type, i32* n, i32 countMax);
    // A holster or a slot by the searches' index (0..nbSlot−1 the slots, then the holsters)
    Slot& entry(i32 i) { return i < nbSlot_ ? slots_[size_t(i)] : holsters_[size_t(i - nbSlot_)]; }
    const Slot& entry(i32 i) const { return i < nbSlot_ ? slots_[size_t(i)] : holsters_[size_t(i - nbSlot_)]; }
    // 0x102AC010: a backpack (the DRC manager's +0x6D9)
    static bool backpack();

    std::array<Slot, kSlots> slots_{};       // +0x144
    std::array<Slot, 32> holsters_{};        // +0x48C's (+0x490)
    i32 nbSlot_ = kSlots;                    // m_NbSlot (+0xD8)
    i32 nbHolster_ = 0;                      // m_NbHolster (+0xDC)
    i32 nbSlotBackpack_[3] = {};             // m_NbSlotLittleBackpack / Medium / Big (+0xE0..+0xE8)
    i32 emptySlots_ = 0;                     // +0x138
    i32 hotkeys_[4] = {-1, -1, -1, -1};      // +0x894
    i32 hotkeyTypes_[4] = {-1, -1, -1, -1};  // +0x8A4
    i32 hotkeyCounts_[4] = {};               // +0x8B4
    i32 stack_ = -1;                         // +0x8E8: the stack the transfer takes from
    i32 equipped_ = -1;                      // +0x8EC
    i32 currentType_ = -1;                   // +0x8F0
    mutable i32 currentSlot_ = -1;           // +0x8F4
    bool forward_ = true;                    // +0x8F8
    Inventory* inventory_ = nullptr;         // +0x90C
    bool naked_ = false;                     // +0x9DC
    bool ready_ = false;                     // +0x910
    bool looting_ = false;                   // +0x9C4
    void* hudDrc_ = nullptr;                 // +0x9E0: the HUD's GamePad part
    f32 letterTimer_ = 0;                    // +0x9FC
};

}  // namespace rabbids
