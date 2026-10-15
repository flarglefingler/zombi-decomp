#pragma once

#include <array>

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPQuestItems (hash 0x4EA63659, size 0x1B0, registration 0x10212300, constructor
// 0x102105A0, vtable 0x1033E0A8; DRC_AppQuestItems.obj in _kit_PC_weapons, the DRC manager's
// application 20): the GamePad's quest items, which holds the campaign's quest items (the Prepper pad,
// the keys, the documents, the backpack): 0x13 entries of {type, count} (+0xDC), the 15 first for
// the quest items in order (+0x1A8 counted), 15..17 for the documents (+0x1AC counted), 18 the
// backpack (+0x178 points to it). docs/gameplay/inventory.md 9.1. What's mirrored: the entries,
// the readiness, the add, the counts and the backpack's slots; the screen (its elements
// dps_quest_slot_0..18, its FIRe events, the selection) is the screens' (inventory.md 11, 4d).
namespace rabbids {

class APPQuestItems final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPQuestItems";
    static constexpr i32 kEntries = 0x13;
    static constexpr i32 kBackpack = 18;  // +0x178 → +0x16C

    struct Entry {
        i32 type = -1;  // +0
        i32 count = 0;  // +4
    };

    explicit APPQuestItems(const reflx::View& values);

    // vt+0x10 (0x102122A0): the base's reset, not ready (+0x1A4)
    void zd_Reset() override;
    // vt+0x1C (0x10211C50): vt+0x64 (the base's touch input while on, 0x101CF600: [I] the screen's),
    // ready once vt+0x80 says so (+0x1A4); then, on, the screen (the selection, the info event:
    // [I] the screens' package)
    void zd_Update(f32 dt) override;
    // vt+0x80 (0x10210C10): the base's (0x101CF0B0), the game player's actor with an inventory
    // (PA+0xDB0) and the HUD's GamePad part (the game manager's HUD +0xD8, kept at +0xD8); then the
    // entries emptied (0x102110E0(1)), the save's quest items (0x101BE550: [I] none, no save), the
    // dropped items' bags (0x102119D0: [I] the save's), the slots in use (slotsApply, 0x10211BA0)
    bool ready() override;

    // 0x10210870: the item added (once ready, +0x1A4): a backpack (0x214 little, 0x215 medium,
    // 0x216 big) only when bigger than the one held (0x10210AD0 < 0x10210B00), as the backpack's
    // entry {type, 1}, then the slots in use (slotsApply) and initQuestItemEvent (0x10211450: [I]
    // the screen's), returning false; 0x209 nothing; 0x204 the save's (0x101BCB10: [I] not
    // mirrored, false); any other into its entry (0x102109A0) and the save's snapshot (0x101C00E0:
    // [I] none)
    bool add(i32 type, i32 count);
    // 0x10211820: the count of a type's entry (the first 18) set: 0 takes one off (its count 1,
    // then remove); another count empties it and adds that many; without an entry, the add
    bool countSet(i32 type, i32 count);
    // 0x10210A60: n of the type's entry (the first 18) taken when it holds that many (setQuestItemEvent,
    // 0x10211890: [I] the screen's); false without, or for n under 1
    bool countTake(i32 type, i32 n);
    // 0x10210F00: one of the type taken off its list (the documents' 15..17 or the first ones): the
    // last one gone, the entries after it moved up and the list's count one less (setQuestItemEvent
    // each: [I] the screen's); the save's snapshot (0x101C00E0: [I] none)
    void remove(i32 type);
    // 0x10210BE0: the type among the 0x13 entries
    bool has(i32 type) const;
    // 0x10210B30: the count of the first entry of the type, 0 without
    i32 count(i32 type) const;
    // 0x10210D10: fewer than 18 entries taken (+0x1A8)
    bool fits() const { return u32(taken_) < 0x12; }
    // 0x10210AD0: the backpack held, 0 little, 1 medium, 2 big; −1 none
    i32 backpack() const;
    // 0x10210B00: a backpack type's size, 0 little (0x214), 1 medium (0x215), 2 big (0x216); −1
    static i32 backpackSize(i32 type);
    const Entry& entry(i32 i) const { return entries_[size_t(i)]; }
    i32 savedItemsCount() const { return taken_; }
    i32 savedDocumentsCount() const { return documents_; }
    bool isReady() const { return ready_; }  // +0x1A4

private:
    // 0x102109A0: into the entry (a document 0x1F9.. into 15..17 while +0x1AC < 3; else the entry
    // of the type, or the next one, +0x1A8), the count added, setQuestItemEvent (0x10211890: [I]
    // the screen's)
    bool entryAdd(i32 type, i32 count);
    // 0x102110E0: the entries emptied (setQuestItemEvent each: [I] the screen's), +0x1A8 and
    // +0x1AC 0
    void entriesClear();
    // 0x10211BA0: the inventory application's slots in use for the backpack (0x101F9E80), the
    // cinematic survivor's backpack (0x102DCDC0) and the player's actor's (0x100E35F0)
    void slotsApply();

    std::array<Entry, kEntries> entries_{};  // +0xDC
    void* hudDrc_ = nullptr;                 // +0xD8: the HUD's GamePad part
    bool ready_ = false;                     // +0x1A4
    i32 taken_ = 0;                          // +0x1A8
    i32 documents_ = 0;                      // +0x1AC
};

}  // namespace rabbids
