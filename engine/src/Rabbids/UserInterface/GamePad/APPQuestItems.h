#pragma once

#include <array>
#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::APPQuestItems (hash 0x4EA63659, size 0x1B0, registration 0x10212300, constructor
// 0x102105A0, vtable 0x1033E0A8; DRC_AppQuestItems.obj in _kit_PC_weapons, the DRC manager's
// application 20): the GamePad's quest items, which holds the campaign's quest items (the Prepper pad,
// the keys, the documents, the backpack): 0x13 entries of {type, count} (+0xDC), the 15 first for
// the quest items in order (+0x1A8 counted), 15..17 for the documents (+0x1AC counted), 18 the
// backpack (+0x178 points to it). docs/gameplay/inventory.md 9.1. Its screen ("MY GEAR", on FIRe's
// player 2: dps_quest_slot_0..18, the backpack's line, the 15 quest items' grid with the stick's or
// the touch's selection and the selected item's information) is APPQuestItems.cpp
// (docs/gameplay/quest_items.md).
namespace Rabbids {

class HudElement;

class APPQuestItems final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPQuestItems";
    static constexpr i32 kEntries = 0x13;
    static constexpr i32 kBackpack = 18;  // +0x178 → +0x16C

    // The entries' layout: the first 18 hold the quest items then the documents (the add's search
    // and the fit's bound, 0x102109A0, 0x10210D10), the 15 first the quest items, 15..17 the three
    // documents (0x10210F00)
    static constexpr i32 kListEntries = 0x12;
    static constexpr i32 kQuestItemEntries = 15;
    static constexpr i32 kDocumentEntries = 3;
    static constexpr i32 kFirstDocumentEntry = 15;

    // A touch zone that isn't made: the controller's zone count, PlayerManager::kZones (0x80)
    static constexpr u32 kNoZone = 0x80;

    struct Entry {
        i32 type = -1;  // +0
        i32 count = 0;  // +4
    };

    // 0x102105A0: the entries {−1, 0}, the selected type none (+0x18C), the zones none (+0x188,
    // +0x1A0), the 19 slots {index, zone 0x80, dps_quest_slot_<n> on player 2} (+0x194), the
    // selection and its repeat's clock 0
    explicit APPQuestItems(const reflx::View& values);
    ~APPQuestItems() override;

    // vt+0x10 (0x102122A0): the base's reset, not ready (+0x1A4), the zones none (+0x1A0, +0x188,
    // each slot's: not freed)
    void reset() override;

    // vt+0x1C (0x10211C50, APPQuestItems.cpp): vt+0x64 (the base's key guide, 0x101CF600),
    // ready once vt+0x80 says so (+0x1A4); then, on or asked for by the carousel, the screen: the
    // grid at the carousel's slide, the selection by the stick (its repeat's clock) or a slot's
    // touch, the slots' frames and displayQuestItemInfoEvent
    void update(f32 dt) override;

    // vt+0x70 (0x10211520, APPQuestItems.cpp): the base's, the selection 0, +0x188 none; on,
    // the DRC manager's elements shown, the 18 slots shown and the 15 quest items' with their touch
    // zones; off, the zones freed
    void activeSet(bool on) override;

    // vt+0x80 (0x10210C10): the base's (0x101CF0B0), the game player's actor with an inventory
    // (PA+0xDB0) and the HUD's GamePad part (the game manager's HUD +0xD8, kept at +0xD8); then
    // initQuestItemEvent (0x10211450), the entries emptied (0x102110E0(1)), the save's quest items
    // (0x101BE550 -> restore), the lost mission items' bags of the map (lostBagsSpawn), +0x17C
    // cleared, the slots in use (slotsApply, 0x10211BA0) and the slots' elements made (vt+0x14)
    bool ready() override;

    // 0x102111E0 (through the save manager's 0x101BE550): the entries emptied (0x102110E0(0)), the
    // save's items and mission items placed (0x10211230: a document 0x1F9.. in 15..17 while fewer than
    // three, another in its type's entry of the first 18 or the next one; type −1 skipped), the
    // backpack's entry when its type isn't −1
    void restore();

    // 0x10210D20(position, keep), the death's (0x101A03E0, rule bit 0; `keep` its bit 5): the save's
    // mission items lost (0x101BD2C0: kept as a record at `position` with `keep`); when they were, the
    // three mission items' entries (+0x174: 15..17) emptied of their type and the macro map's lost
    // items' place marked (0x10215910(1))
    void missionItemsLost(Gear::Vec3 position, bool keep);

    // 0x102119D0, outside multiplayer (GF+0x84 bit 6): each record of the current map (0x101BB610)
    // as a bag (0x204): the player's actor's throw (vt+0x12C, 0x100DECD0) from 1 m above its position
    // along (0, 0, −0.75), count 1, its maximum the record's id; each item into the bag's loot
    // container (0x10093150, vt+0x54(type, 1))
    void lostBagsSpawn();

    // 0x10210870: the item added (once ready, +0x1A4): a backpack (0x214 little, 0x215 medium,
    // 0x216 big) only when bigger than the one held (0x10210AD0 < 0x10210B00), as the backpack's
    // entry {type, 1}, then the slots in use (slotsApply) and initQuestItemEvent (0x10211450: [I]
    // the screen's), returning false; 0x209 nothing; a bag (0x204, `count` its pickup's maximum: the
    // record's id) the lost record found (0x101BCB10): the entries restored (0x101BE550), the macro
    // map's mark cleared (0x10215910(0)), the generic objective 1 done (0x102E68E0(1)), true; any
    // other into its entry (0x102109A0) and the save's snapshot (0x101C00E0)
    bool add(i32 type, i32 count);

    // 0x10211820: the count of a type's entry (the first 18) set: 0 takes one off (its count 1,
    // then remove); another count empties it and adds that many; without an entry, the add
    bool countSet(i32 type, i32 count);

    // 0x10210A60: n of the type's entry (the first 18) taken when it holds that many (setQuestItemEvent,
    // 0x10211890); false without, or for n under 1
    bool countTake(i32 type, i32 n);

    // 0x10210F00: one of the type taken off its list (the documents' 15..17 or the first ones), its
    // setQuestItemEvent; the last one gone, the entries after it moved up (setQuestItemEvent each),
    // the list's last slot emptied (setQuestItemEvent "0" with the empty icon) and its count one
    // less; then the save's snapshot (0x101C00E0)
    void remove(i32 type);

    // 0x10210BE0: the type among the 0x13 entries
    bool has(i32 type) const;

    // 0x10210B30: the count of the first entry of the type, 0 without
    i32 count(i32 type) const;

    // 0x10210D10: fewer than 18 entries taken (+0x1A8)
    bool fits() const { return u32(taken_) < u32(kListEntries); }

    // 0x10210AD0: the backpack held, 0 little, 1 medium, 2 big; −1 none
    i32 backpack() const;

    // 0x10210B00: a backpack type's size, 0 little (0x214), 1 medium (0x215), 2 big (0x216); −1
    static i32 backpackSize(i32 type);
    const Entry& entry(i32 i) const { return entries_[size_t(i)]; }
    i32 savedItemsCount() const { return taken_; }
    i32 savedDocumentsCount() const { return documents_; }
    bool isReady() const { return ready_; }  // +0x1A4
    i32 selection() const { return selection_; }  // tools

private:
    // 0x102109A0: into the entry (a document 0x1F9.. into 15..17 while +0x1AC < 3; else the entry
    // of the type, or the next one, +0x1A8), the count added, setQuestItemEvent (0x10211890)
    bool entryAdd(i32 type, i32 count);

    // 0x10211230's body: a saved item placed as entryAdd places it (a document past the third
    // skipped), setQuestItemEvent
    void savedAdd(i32 type, i32 count);

    // 0x102110E0(all): the entries emptied, each (all, or one holding a type) with setQuestItemEvent
    // "0" and the empty icon; +0x1A8 and +0x1AC 0
    void entriesClear(bool all);

    // APPQuestItems.cpp
    // 0x10211450: initQuestItemEvent("<the inventory application's file 0 entry 0x16> <its
    // m_NbSlot>", "", the backpack's picture: 1 none or little, 2 medium, 3 big, + 3 for a woman's
    // survivor, the game player's +0x3E8)
    void initEventSend() const;

    // 0x10211890(first, slot, type, count): setQuestItemEvent("%d" first, slot, the type's icon
    // (0x10210B60), the count for the counted types 0x1C3, 0x1C4, 0x1C7, 0x1C8, 0x200, 0x208 (the
    // Prepper pad: its level less one from 2, at most 4) and 0x218, else "")
    void itemEventSend(i32 first, i32 slot, i32 type, i32 count) const;

    // 0x10210B60: a type's icon (0x10125D40), but for the pad's 0x1FB 0x48 with a count, else 0x49
    i32 icon(i32 type) const;

    // 0x101F6FC0 on the inventory application: the type's m_OasisItemInfos ranks
    void infoSend(i32 type) const;

    // 0x10211BA0: the inventory application's slots in use for the backpack (0x101F9E80), the
    // cinematic survivor's backpack (0x102DCDC0) and the player's actor's (0x100E35F0)
    void slotsApply();

    std::array<Entry, kEntries> entries_{};  // +0xDC
    void* hudDrc_ = nullptr;                 // +0xD8: the HUD's GamePad part
    bool flag17C_ = false;                   // +0x17C (the readiness's 0; [I] nothing reads it here)
    f32 repeat_ = 0;                         // +0x180: the stick's repeat clock, blended toward 50
    i32 selection_ = 0;                      // +0x184: the slot selected (0..14)
    u32 touchedZone_ = kNoZone;              // +0x188: the zone of the slot the touch pressed
    i32 selectedType_ = -1;                  // +0x18C
    struct Slot {
        i32 index = 0;                        // +0
        u32 zone = kNoZone;                   // +4
        std::unique_ptr<HudElement> element;  // +8 dps_quest_slot_<index>
    };

    std::vector<Slot> slots_;                // +0x194 (19)
    u32 closeZone_ = kNoZone;                // +0x1A0
    bool ready_ = false;                     // +0x1A4
    i32 taken_ = 0;                          // +0x1A8
    i32 documents_ = 0;                      // +0x1AC
};

}  // namespace Rabbids
