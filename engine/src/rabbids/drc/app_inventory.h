#pragma once

#include <array>
#include <memory>
#include <vector>

#include "gear/math.h"
#include "rabbids/drc/drc_application.h"
#include "rabbids/reflx/reflection.h"

// rabbids::AppInventory (size 0xA10, a rabbids::DRCApplication: constructor 0x101F2C60 over
// 0x101CE120, vtables 0x1033C6A8 / 0x1033C754; DRC_AppInventory.obj, the DRC manager's application
// 12): the GamePad's inventory application, which holds the inventory's counts: 30 slots of {type,
// count, countMax} (a weapon's count is its clip's rounds), the equipped slot and the current type.
// docs/gameplay/inventory.md 2.2–6. What's mirrored is the slots' model (the load, the add, the
// counts, the selection's and the wheel's queries, the shot's and the transfer's counts) and its
// screen (HUD_COMMANDER's elements, their state, the keys, the use, the looting, and the drag and
// drop by the controller's touch, the PC's mouse: inventory.md 9.4).
namespace rabbids {

class AI_InteractiveObjectCallback;
class Inventory;
class PlayableActor;
class zd_HudBagItem;
class zd_HudElement;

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
    // 0; the screen's layout (0x101FCC40), drag and drop (0x101FD700), keys (0x101FA990), the loot
    // list (0x101FD4B0), the touch zones (0x101F39A0) and state (0x101F4790); first, the key guide
    // (vt+0x64). [I] Not the DRC manager's tutorials' states (+0x6C8 / +0x6D4).
    void zd_Update(f32 dt) override;
    // vt+0x64 (0x101FD160, app_inventory_icons.cpp), the key guide while on: looting from the
    // loot's side, slot 0 the take (3) when there's room (an empty slot, a stack of the type below
    // its maximum, a quest item, a letter or map piece), the quick slots' helper hidden
    // (displayQuickslotsEvent "0") and slot 1 the side's switch (9); else by the selected slot's
    // type, slot 0 a medicine's use (6) below full health or a weapon's equip (8), looting a chest
    // the put (7) when it has room, the helper (shown for a weapon or medicine: the menu bank's file
    // 5 entry 0xE2 and the quick slots' glyphs 24, 24, 25, 35, 36), slot 2 the drop (5) for a held
    // item that isn't the bat, the pistol, a torch nor the equipped one, slots 5 and 6
    // the carousel's keys (11, 12) or looting slot 1 the side's switch (10); slot 3 the close (1)
    void iconsUpdate() override;
    // vt+0x80 (0x101F7F80): the base's (0x101CF0B0), the game player's actor with its puppet's
    // first (vt+0x94(0)) and an inventory, the HUD's GamePad part (+0x9E0); the inventory (+0x90C)
    // taken; the screen's elements made once (screenElementsMake)
    bool ready() override;
    // 0x101FFB30's GamePad tutorials part: the states of slot 1 (the inventory's) and slot 4 (the badge's)
    void tutorialStates();
    // vt+0x70 (0x101F9ED0): on or off: the base's (0x101CF350: for the inventory the controller's
    // action set only), the game player found; on: the DRC manager's "entering" event (+0x6E0's
    // 0x800, Test_EnterInventory's a frame later), off: its "exiting" (0x1000); changed: off with
    // nothing equipped (or its slot empty), unless the puppet's signal list 0x177C is live, behaviour
    // 0x25 (0x100D8920: the table's, mode 0) started resumably and the looting ended; the actor's
    // weapon flag 2 set on, cleared off (0x100594B0 / 0x100594F0 with the RELOAD prompt). [I] The
    // screen's (+0x970, +0x978.., +0x8C4, +0x9A0, the elements 0x102AF880) and the alert's behaviour
    // 0x3E (the enemy manager's +0x274, the handle +0x9E8) aren't mirrored
    void activeSet(bool on) override;
    // +0x9C4: looting a container (0x101FA320 with one)
    bool looting() const { return looting_; }
    // +0x9C8 set: the container's reference (ZD_LOOT_TRACE's)
    bool lootRefSet() const { return lootRef_ != nullptr; }
    // +0x878: the slot the screen's selection is on
    i32 selection() const { return selection_; }
    // +0x854 / +0x85C: the dragged entry (-1 none) and whether it's the loot's; +0x920 the trash shown
    i32 dragged() const { return dragged_; }
    bool draggedLoot() const { return draggedLoot_; }
    bool trashShown() const { return trashShown_; }

    // --- The looting (app_inventory_loot.cpp; docs/gameplay/loot.md 4) ---
    // 0x101FA320 with a container (the DRC manager's 0x102AC8C0): the loot's side (+0x9C5), its
    // selection 0 and columns 0 to 6 (+0x868, +0x864, +0x860), the container's reference (+0x9C8,
    // OBJ_ObjRefGet), looting (+0x9C4); the 32 loot entries emptied (−1, 0, 0)
    void lootStart(AI_InteractiveObjectCallback* container);
    // 0x101FA320(0) (the DRC manager's close, 0x102AA5F0): with a container's reference and on
    // (+0xA4), 0x101F4690 (the slots' bag items' +0x9C6: [I] not mirrored), then the container
    // (resolved, 0x10093150) closed by the game player (+0x98, 0x10177710); the reference and
    // +0x9C4 cleared
    void lootEnd();
    // lootEnd as it runs with the application's on flag `appOn` (the DLL reads +0xA4)
    void lootEndAs(bool appOn);
    // ZD_LOOT_STALL_GUARD=1, a deviation of ours (docs/gameplay/loot.md 10): the container's close that the
    // DLL leaves out when the application goes off with the looting still set (the screen dropped by a zombie's
    // attack slot, 0x101FD4B0): without it the player's use (behaviour 0x34) waits on a close nobody makes
    static bool lootStallGuard();
    // 0x101FD4B0 (the update's, while looting): the container gone (its reference resolves to no
    // object or no container) or the game player's actor grabbed or punched (+0xE50 / +0xE54): the
    // close (the DRC manager's 0x102ACC70(0, 0)); else the loot's entries (+0x130 the container's
    // vt+0x60, +0x134 its vt+0x58) copied into +0x490: each held entry's type and count, its
    // countMax a weapon's (0..0x55, 0x12E, 0x12F) clip capacity or another's
    // m_Pickable_CapacityMax from its template (1 without), the rest {−1, −1, −1}
    void lootList();
    // The container the looting's reference names (SCR_ObjRefResolve, 0x10093150), null without
    AI_InteractiveObjectCallback* lootContainer() const;
    // +0x130 / +0x490's: the loot entries (tools)
    i32 lootCount() const { return lootCount_; }
    const Slot& lootEntry(i32 i) const { return loot_[size_t(i)]; }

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
    // 0x101F6DD0: a weapon type's (1..0x55) rounds, its slots' counts over the slots in use and the
    // holsters; −1 for others
    i32 weaponRounds(i32 type) const;
    // 0x101F7B80: a slot in use or a holster holds the type (−1 none: false), whatever its count
    // (the workbench's weapons held, docs/gameplay/workbench.md 4)
    bool holds(i32 type) const;
    // 0x101FF700 (the workbench's capacity upgrade): every slot in use and holster of the type given
    // as its countMax the clip capacity of the type's template's pickup's weapon instance (0x1024A530,
    // 0x100D9000, 0x10169600, 0x100D9140: WE+0x4B0, the perk's now), when it has one (not −1)
    void capacityRefresh(i32 type);
    // 0x101F6E30: the count of a type: a quest item's the quest items' application's (0x10210B30;
    // 0 naked or without it), else over the slots in use and the holsters. ([I] The map pieces'
    // is the macro map's, 0x1021A260, which isn't mirrored: 0)
    i32 countOf(i32 type) const;
    // 0x101F6B20 for the torch (0x100E2650): the slot of `type` from the equipped one (findSlot)
    i32 slotFind(i32 type, bool forward) const { return findSlot(type, forward); }
    // 0x101FA410: every slot (of the 30) holding `type` given `count` (none for −1)
    void countSet(i32 type, i32 count) {
        if (type == -1) return;
        for (Slot& s : slots_)
            if (s.type == type) s.count = count;
    }
    // 0x101F94C0 (app_inventory_remove.cpp): an item used up taken off: a quest item off the quest
    // items' application, another's slot (from the equipped one forward) emptied
    void itemRemove(i32 type);
    // 0x101F4450 (app_inventory_remove.cpp): n of a type taken: a quest item from the quest items'
    // application (0x1FB n of its count, 0x10210A60; another one off its list, 0x10210F00); else from
    // the slots in use in order, then the holsters (a stack with fewer emptied and the rest taken
    // from the next; one with enough lessened, emptied at 0); whether all n were taken (a quest item
    // always says so). (The versus modes' 0x1FB, bit 6: [I] the campaign's)
    bool take(i32 type, i32 n);
    // 0x101F9E80: the slots in use for a backpack (0x214, 0x215, 0x216: m_NbSlotLittleBackpack,
    // _Medium, _Big), unchanged for another type
    void slotsInUseSet(i32 type);
    // 0x101F3E20 (the death's bookkeeping with rule bit 0, then the death state's enter): the four
    // hotkeys, their types (-1) and counts (0)
    void hotkeysReset() {
        for (int i = 0; i < 4; i++) {
            hotkeys_[i] = hotkeyTypes_[i] = -1;
            hotkeyCounts_[i] = 0;
        }
    }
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
    // 0x101F4350: mounted-gun rounds from type 110 stacks, starting at the equipped slot.
    i32 mountedWeaponReload(i32 current, i32 capacity);
    // 0x101F70A0 / 0x101F74B0: the next melee weapon's type from the equipped slot forward, the
    // previous gun's backward (wrapping, skipping the duplicate throwable stacks); −1 none
    i32 nextMelee() const;
    i32 previousGun() const;
    // 0x101F9350 / 0x101FA6B0 / 0x101FA530 / 0x101FA4A0 / 0x101FA630 / 0x101FA670:
    // discard the spent throwable, select another of its type or the ordered fallback.
    // Returns true only when another of the same type was selected.
    bool replaceSpentThrowable(i32 type, bool forced);
    void selectFallbackWeapon(bool forced);  // 0x100F3839 and 0x100E5060's ordered searches
    // 0x101F6910: the first weapon slot (the holsters' + 30 first), −1 none
    i32 firstWeaponSlot() const;

    const Slot& slot(i32 i) const { return slots_[size_t(i)]; }
    i32 slotCount() const { return nbSlot_; }        // m_NbSlot (+0xD8)
    // 0x101F6FC0: the type's first m_OasisItemInfos entry's title and description ranks (the
    // application object's text file 1), -1 / -1 without one
    void oasisRanks(i32 type, i32* title, i32* description) const {
        *title = -1;
        *description = -1;
        for (const zd_Oasis& o : oasis_)
            if (o.item == type) {
                *title = o.title;
                *description = o.description;
                return;
            }
    }
    i32 equipped() const { return equipped_; }       // +0x8EC
    i32 currentType() const { return currentType_; } // +0x8F0
    i32 currentSlot() const { return currentSlot_; } // +0x8F4
    i32 hotkey(i32 index) const { return index >= 0 && index < 4 ? hotkeys_[size_t(index)] : -1; }
    i32 emptySlots() const { return emptySlots_; }   // +0x138
    // 0x101F6480: confiscate into loot, discard basic weapons/torch, clear weapon instances.
    void setNaked(bool naked, zd_OBJ* loot);
    bool naked() const { return naked_; }            // +0x9DC
    void inventorySet(Inventory* inventory) { inventory_ = inventory; }  // +0x90C
    Inventory* inventory() const { return inventory_; }
    i32 holsterCount() const { return nbHolster_; }  // m_NbHolster (+0xDC)
    const Slot& holster(i32 i) const { return holsters_[size_t(i)]; }  // +0x48C's
    // +0x9FC: a letter of Dee just picked (the add of 0x218 sets 1; the update counts it down)
    f32 letterTimer() const { return letterTimer_; }

    // --- The script methods (app_inventory_methods.cpp; docs/gameplay/inventory.md 13) ---
    // 0x101FFF00's: registered with the class registrator after the class
    static void methodsRegister();

private:
    // --- The screen (app_inventory_screen.cpp; docs/gameplay/inventory.md 9.4): HUD_COMMANDER on
    // FIRe's player 2 ---
    // A slot's or a loot entry's screen part (the DLL's entries are 0x1C: {type, count, countMax,
    // x +0xC, y +0x10, its bag item +0x14, its sound played +0x18})
    struct zd_SlotScreen {
        f32 x = 0, y = 0;                          // +0xC, +0x10: its place (0x101FCC40)
        std::unique_ptr<zd_HudBagItem> element;   // +0x14: bag_<n> / Loot<n>
        bool sounded = false;                      // +0x18: its notice (sound 8) played
    };
    // 0x101F7F80's elements, once (+0x8E0): the 30 slots' bag items (bag_<n>, AddBagItemEvent), the
    // 32 loot entries' (bag_Loot<n>), the dragged item's (dps_dragNdrop); false while they're
    // new (the next 10 calls, +0x8E4), then the movie's: dps_background_inventory, dps_trash, the
    // empty slots' and the lootable's texts and title, the loot type, the backpack type, the
    // scroll bar and the two tabs, the trash's place and size (+0x990..+0x99C), the scroll bar's
    // frame 1; the letter's timer (+0x9FC) 0
    bool screenElementsMake();
    // 0x101FCC40: the slots' and the loot entries' places in two columns of the slot size
    // (+0x13C), the alpha toward 1 (0.5 while dragging), the dragged item's place on the stage
    void screenLayout(f32 dt);
    // 0x101F4790: the elements' state sent: setSlotPositionEvent, the holsters', the slots' and the
    // loot entries' bag items (their types, frames, places, sizes, counts), the quick slots'
    // setQuickSlotEvent, the dragged item, the trash, the application's backpack element, then
    // 0x10200800
    void screenUpdate(f32 dt);
    // 0x101FA190: a slot's frame (1 the equipped, 2 another, 3 not a target of the dragged item)
    void slotFrameSet(i32 slot);
    // --- The keys (app_inventory_keys.cpp; docs/gameplay/inventory.md 9.4) ---
    // 0x101FA990, each update with a controller: while on (the menus' set), the selection by the
    // stick (0x110), the quick slots' keys (0x115..0x118) and their old icon's blink, R's drop
    // (0x101), E's use (0x103), the item's information and the slots' scrolling; on or off, the
    // game's quick-slot keys (11..14, set 0) use their slots. The looting's parts (the loot list's
    // selection, its take, T's side 0x106) aren't reached: no looting here
    void screenKeys();
    // 0x101FA990's R: the selected slot's item dropped at the feet (0x100DEA90), its instance
    // forgotten when none is left, the slot emptied, the notice 2, its hotkey cleared; the bat, the
    // pistol, the torches, the quest items and the equipped slot refused (the notice 6)
    void drop();
    // 0x101FA990's information: displayItemInfoEvent on player 2 (0x101F5F60) with the item's
    // m_OasisItemInfos texts (0x101F6FC0, 0x10010D10)
    void itemInfoSend();
    // 0x101FA990's loot side (app_inventory_keys.cpp): the loot list's selection and E's take
    void lootKeys(core::Vec3& stick);
    // 0x101FA990's E while looting a chest from the slots' side: the put-in (0x10177100)
    void chestPut();

    // --- The use (app_inventory_use.cpp; docs/gameplay/inventory.md 9.4) ---
    // 0x101F8B30: the slot's item used: a weapon or a throwable taken out (behaviour 0x25, mode 2;
    // `forced` skips CanDo), the torch switched, a medicine taken (0x101F61B0), an ammunition
    // stack picked for the reload (off only), 0x130's application 10; true when handled
    bool use(i32 slot, bool forced);
    // 0x101F61B0: a medicine's heal (m_Pickable_HealRatio of the maximum, or 0xD3..0xD5's
    // m_Pickable_HealProba at a random x) and its sounds; false at full health or while behaviour
    // 0x3D runs
    bool medicineUse(i32 type);
    // 0x101F9580: `n` taken from an entry, emptied at 0
    void consume(Slot& s, i32 n);
    // 0x101F69A0: `slot` itself when a hotkey holds it, else -1 (what the medicine's use takes for
    // the hotkey's index: docs/known-bugs.md #107)
    i32 hotkeyHolding(i32 slot) const;
    // The word at +0x894 + 4 i set to `value`, as the medicine's use writes hotkeys_[i] (#107): the
    // hotkeys (0..3), their types (4..7) and counts (8..11), the blink's old slot (12), then past the
    // array the screen's own state: +0x8C8 the blink's time (a float's bits), +0x8CC the drop's
    // slot, +0x8D0 its loot entry, +0x8D4 (its first two bytes the flags into the bag and out of a
    // holster), +0x8D8 the press time, +0x8DC the drag scale, +0x8E0 (its first byte: the elements
    // made), +0x8E4 their wait, +0x8E8 the stack the transfer takes from, +0x8EC the equipped slot,
    // +0x8F0 its type, +0x8F4 the current slot, +0x8F8 (its first byte: the search's forward),
    // +0x8FC / +0x900 the alpha's target and value, +0x904 (nothing reads it) and +0x908 the y offset
    // (slot 29, the last). The bytes of a flag's word the code has no member for are dropped
    void hotkeyWordSet(i32 i, i32 value);
    // 0x101F9400: with something dragged, the drag ended: the dragged item cleared, nothing dragged,
    // the times (+0x9AC, +0x83C), +0x838 cleared
    void dragCancel();

    // --- The drag and drop (app_inventory_drag.cpp; docs/gameplay/inventory.md 9.4): the
    // controller's touch, the PC's mouse ---
    // 0x101FD700, each update with a controller: the press on a slot or a loot entry, the drag's
    // start once held, the drop (onto a slot: moved, swapped or stacked; the trash; elsewhere: its
    // quick slot cleared; the loot's bag and chest), a press and a release on one slot selecting it,
    // the scroll bar's thumb dragged
    void drag();
    // 0x101F39A0, each update: the screen's touch zones: the slots' and the loot entries' (their bag
    // items'), the backpack's two (+0x9D4, +0x9D8), the trash's (+0x924) and the whole window's
    // (+0x82C, once)
    void touchZones();
    // 0x101FA930: the drag ended (the dragged item cleared, nothing dragged, +0x838 and the times)
    void dragEnd();
    // The drag's start from a slot or a loot entry (0x101FD700's)
    void dragStart(i32 index, bool loot);
    // 0x101FD700's release while on: where the dragged item goes; true when a drop ended
    bool dropAt(bool asked);
    bool dropElsewhere();            // no slot under it
    void dropOnSlot(bool asked);     // onto target_
    void dropInTrash();
    // 0x101FD700's end, on or asked: the scroll bar (its thumb grabbed and dragged), the offset
    void scrollDrag(bool ended);
    // 0x101F3EA0: a stack onto one of its type, or ammunition onto its weapon's slot and entity
    // (0x10051000), as much as fits
    void stackOnto(Slot& from, Slot& onto);
    // 0x101F3870: whether `item` goes onto `onto` (its weapon, or a stack of its type)
    static bool goesOnto(i32 item, i32 onto);
    // 0x101F3870's ammunition-to-weapon pairs
    static bool ammoOnto(i32 ammo, i32 weapon);
    // 0x101F8A80: what may not go in the trash (the screen's trash test inlines it): a quest item,
    // the bat, the pistol, a torch, a letter of Dee or a map piece
    static bool trashRefused(i32 type);

    // 0x10200800: the application's backpack element's frame (3 not looting), the backpack type's
    // frame (11 big, 10 medium, 1 else), the tabs updated. [I] The looting part isn't mirrored
    void screenBackpackUpdate();
    // 0x101FCFD0: a torch slot's (0x1F6 / 0x1F7) battery as its count (the actor's +0xEC0 rounded
    // up), the maximum 99, its colour modes by the actor's warnings (+0xA70, +0xA74); its type by
    // the torch's state (+0x950)
    void torchCounts(Slot& s, i32* countMode, i32* maxMode) const;

    std::array<zd_SlotScreen, kSlots> slotScreen_{};  // the slots' (+0x144's)
    std::array<zd_SlotScreen, 32> lootScreen_{};      // the loot entries' (+0x490's)
    std::unique_ptr<zd_HudBagItem> drag_;             // +0x824: dps_dragNdrop
    std::unique_ptr<zd_HudElement> lootType_, backpackType_, scrollbar_, topTab_, bottomTab_;  // +0x948..+0x958
    i32 background_ = -1, trash_ = -1, emptySlotsText_ = -1, lootableText_ = -1, lootableTitle_ = -1;  // +0x914..+0x944
    // The looting's drop targets (0x10200800): the bag's (+0x95C toward +0x960, 1.2) and the chest's
    // (+0x964 toward +0x968) pulse while a drag is held over their zones, else back to 1 (the reset's
    // values; nothing reads them but this), and the notice's latches (+0xA00, +0xA04)
    f32 bagPulse_ = 1.0f, bagPulseTarget_ = 1.2f, chestPulse_ = 1.0f, chestPulseTarget_ = 1.2f;
    bool bagDropNoticed_ = false, chestDropNoticed_ = false;
    i32 oasisEmptySlot_ = 0;  // m_OasisEmptySlot (+0x128): the empty slots' text, the object's file 0
    f32 trashX_ = 0, trashY_ = 0, trashW_ = 0, trashH_ = 0;  // +0x990..+0x99C
    i32 lootCount_ = 0;          // +0x130: the loot entries
    f32 slotSize_ = 0;           // +0x13C (the update's 0.0995)
    f32 lootSize_ = 0;           // +0x140 (0.1)
    i32 selection_ = 0;          // +0x878
    i32 lootSelection_ = 0;      // +0x868
    i32 dragged_ = -1;           // +0x854: the dragged entry, −1 none
    bool draggedLoot_ = false;   // +0x85C
    i32 dragFrames_ = 0;         // +0x858
    Slot draggedItem_{};         // +0x810
    f32 dragX_ = 0, dragY_ = 0;  // +0x81C, +0x820
    f32 dragScale_ = 1;          // +0x8DC
    // The drag and drop's (app_inventory_drag.cpp)
    u32 screenZone_ = 0x80;      // +0x82C: the whole window's zone
    u32 trashZone_ = 0x80;       // +0x924
    u32 bagZoneTop_ = 0x80;      // +0x9D4: the backpack's upper zone
    u32 bagZoneBottom_ = 0x80;   // +0x9D8: its lower one
    bool screenZoneMade_ = false;  // +0x96C
    bool slotZonesMade_ = false;   // +0x96D
    bool lootZonesMade_ = false;   // +0x9C6
    f32 dropTime_ = 0;           // +0x830: the last release
    bool dropEnded_ = false;     // +0x838: a drop ended without a place
    f32 dropEndTime_ = 0;        // +0x83C
    f32 dragEndTime_ = 0;        // +0x9AC
    Slot dragSource_{};          // +0x840, +0x848, +0x84C: the dragged entry as it was
    bool dragSourceLoot_ = false;  // +0x844
    i32 dragSourceIndex_ = -1;   // +0x850
    i32 target_ = -1;            // +0x8CC: the slot released on
    i32 lootTarget_ = -1;        // +0x8D0: the loot entry released on
    bool intoBag_ = false;       // +0x8D4: from the loot onto the backpack
    bool intoHolster_ = false;   // +0x8D5: out of a holster onto the backpack
    bool intoContainer_ = false; // +0x85D: onto the chest
    i32 pressedSlot_ = -1;       // +0xEC
    i32 pressedLoot_ = -1;       // +0xF0
    core::Vec3 touchAt_{};       // +0xF4: the press's place on the GamePad's screen
    core::Vec3 dropAt_{};        // +0x100: the release's
    core::Vec3 lastAt_{};        // +0x10C: the last move's
    f32 pressTime_ = 0;          // +0x8D8
    f32 dragStartTime_ = 0;      // +0x9A4
    bool moved_ = false;         // +0x9B0: moved before a drag
    bool tapped_ = false;        // +0xA08: a press and a release that selected
    i32 lastDropped_ = -1;       // +0x9A8
    bool scrollGrab_[2] = {};    // +0x9A0 the loot's, +0x9A1 the slots'
    f32 scrollGrabTime_ = 0;     // +0x9B4
    f32 scrollLootTime_ = 0;     // +0x9B8
    f32 scrollSpeed_[2] = {};    // +0x9BC, +0x9C0
    f32 scrollBase_ = 0;         // +0x980
    i32 quickSent_[4] = {-1, -1, -1, -1};  // +0x884: the quick slots last sent
    i32 quickBlink_ = -1;        // +0x8C4: a quick slot's old slot, its icon cleared after the blink
    f32 quickBlinkTimer_ = 0;    // +0x8C8: the blink's time left (the controller's vt+0xA8, 0.35 s)
    f32 selectTimer_ = 0;        // +0x87C: toward 50 (3 / s); the stick moves the selection past 20
    f32 lootSelectTimer_ = 0;    // +0x86C: the loot list's
    i32 columnFirst_ = 0;        // +0x870: the first column shown (two slots a column)
    i32 columnLast_ = 6;         // +0x874: the last
    i32 lootColumnFirst_ = 0;    // +0x860
    i32 lootColumnLast_ = 6;     // +0x864
    bool scrolling_ = false;     // +0x880: the scroll bar's ratio set this frame
    f32 scrollRatio_ = 0;        // +0x978: the slots' scroll (0..1)
    f32 lootScrollRatio_ = 0;    // +0x97C
    // m_OasisItemInfos (+0x11C, rabbids::AppInventory::Oasis, hash 0x4150C97D, 0xC each): an item
    // type's title and description in the application's text file 1
    struct zd_Oasis {
        i32 item = -1;         // m_Item
        i32 title = -1;        // m_Title
        i32 description = -1;  // m_Description
    };
    std::vector<zd_Oasis> oasis_;
    f32 alphaTarget_ = 1;        // +0x8FC
    f32 alpha_ = 0.5f;           // +0x900
    f32 xOffset_ = 0;            // +0x984
    f32 yOffset_ = 0.4f;         // +0x908
    f32 dragSize_ = 68;          // +0x9E4
    bool elementsMade_ = false;  // +0x8E0
    i32 elementsWait_ = 0;       // +0x8E4
    bool trashShown_ = false;    // +0x920
    bool backpackShown_ = false; // +0x92C
    i32 backpackFrame_ = 0;      // +0x9D0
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
    // 0x101F8530: a quest item (the quest items' application holds them, none in a slot)
    static bool questItem(i32 type);
    // 0x101F84F0: a letter of Dee (0x218) or a map piece (0x259..0x266), outside the versus modes
    // (the game flags' bit 6: [I] 0)
    static bool letterOrMap(i32 type);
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
    bool lootRight_ = false;                 // +0x9C5: the loot's side (looting)
    zd_OBJRef* lootRef_ = nullptr;           // +0x9C8: the container's object
    i32 lootEntries_ = 0;                    // +0x134: the container's entries (vt+0x58)
    // +0x490's 32 loot entries {type, count, countMax} (0x1C each with their screen parts,
    // lootScreen_; the DLL's holsters share the place, which m_NbHolster 0 never uses)
    std::array<Slot, 32> loot_{};
    void* hudDrc_ = nullptr;                 // +0x9E0: the HUD's GamePad part
    f32 letterTimer_ = 0;                    // +0x9FC
};

}  // namespace rabbids
