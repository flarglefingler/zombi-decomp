#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include "Rabbids/UserInterface/Inventory/inventory.h"

namespace rabbids {

bool AppInventory::replaceSpentThrowable(i32 type, bool forced) {
    // 0x100E5060 first calls 0x101F9350(1): clear the spent equipped stack.
    if (equipped_ >= 0 && equipped_ < kSlots) {
        Slot& s = slots_[size_t(equipped_)];
        if (s.type == 0x51 || s.type == 0x52 || s.type == 0x55 || s.type == 0x12F) {
            s.type = -1;
            s.count = s.countMax = 0;
        }
    }

    // 0x101FA6B0: same type among the bag slots, use(...,0) even when forced.
    for (i32 i = 0; i < m_NbSlot; i++) {
        const Slot& s = slots_[size_t(i)];
        if (s.type == type && (s.count > 0 || ammunition(Inventory::ammunitionTypeOf(type)) > 0)) {
            use(i, false);
            return true;
        }
    }

    selectFallbackWeapon(forced);
    return false;
}

void AppInventory::selectFallbackWeapon(bool forced) {
    // 0x101FA530 / 0x101FA4A0 first search the holsters. m_NbHolster stays 0 in
    // campaign (inventory.md 2.2), so both return false; the versus paths remain
    // outside the campaign implementation (deviations.md T18).
    // 0x101FA630, then 0x101FA670: bat, then Browning, whether loaded or empty.
    for (i32 fallback : {6, 1})
        for (i32 i = 0; i < m_NbSlot; i++)
            if (slots_[size_t(i)].type == fallback) {
                use(i, forced);
                return;
            }
}

}  // namespace rabbids
