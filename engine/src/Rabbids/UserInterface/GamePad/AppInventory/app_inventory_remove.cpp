// rabbids::AppInventory's removal of an item used up (0x101F94C0): a key card's use; and the take
// of n of a type (0x101F4450): a plank nailed on a barricade (docs/gpe/doors.md 11.1).
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"

namespace rabbids {

void AppInventory::itemRemove(i32 type) {
    // 0x101F94C0: a quest item off the quest items' application's list (0x102AAF70 -> 0x10210F00)
    if (questItem(type)) {
        const DRCManager* drc = DRCManager::instance();
        if (APPQuestItems* q = drc ? drc->questItems() : nullptr) q->remove(type);
        return;
    }

    // Else its slot from the equipped one forward (0x101F6B20(type, 1)) emptied: the count 0 and,
    // with it, the slot {−1, 0, 0} (the slots and the holsters after them, 0x1C each from +0x144)
    const i32 i = findSlot(type, true);
    if (i == -1) return;
    Slot& s = i < kSlots ? slots_[size_t(i)] : holsters_[size_t(i - kSlots)];
    s.count = 0;
    s.type = -1;
    s.countMax = 0;
}

bool AppInventory::take(i32 type, i32 n) {
    // 0x101F4450
    if (questItem(type)) {
        const DRCManager* drc = DRCManager::instance();
        if (APPQuestItems* q = drc ? drc->questItems() : nullptr) {
            if (type == 0x1FB)
                q->countTake(0x1FB, n);  // 0x102AAF70 -> 0x10210A60
            else
                q->remove(type);                       // 0x10210F00
        }

        return true;
    }

    if (type == -1) return false;
    bool done = false;
    auto from = [&](Slot& s) {
        if (done || s.type != type) return;
        if (s.count < n) {
            n -= s.count;
            s = Slot{};
        } else {
            s.count -= n;
            if (s.count <= 0) s = Slot{};
            n = 0;
            done = true;
        }
    };

    for (i32 i = 0; i < m_NbSlot && !done; i++) from(slots_[size_t(i)]);
    for (i32 i = 0; i < m_NbHolster && !done; i++) from(holsters_[size_t(i)]);
    return done;
}

}  // namespace rabbids
