// The game player's items seen (+0x50): docs/gameplay/inventory.md 13.
#include "rabbids/inventory/inventory.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

i32 zd_Player::seenSlot(i32 item) {
    // 0x1019A2E0: the types' ranges packed one after the other
    if (0x267 < item) return -1;
    i32 s = item;
    if (600 < item) s -= 0x3F;
    if (500 < item) s -= 0x2C;
    if (0x1C2 < item) s -= 0x32;
    if (400 < item) s -= 0x60;
    if (300 < item) s -= 0x56;
    if (200 < item) s -= 0x5A;
    if (100 < item) s -= 0xF;
    if (0x50 < item) s -= 0x3A;
    if (0 < item) s -= 1;
    return s;
}

void zd_Player::itemSeen(i32 item, bool notice) {
    // 0x10199D90
    for (;;) {
        const u32 slot = u32(seenSlot(item));
        if (slot < 0x70) {
            // (with `notice`, the save manager's 0x101BB530 on U+0xA4: a read, its result unused)
            const bool first = !seenItems[slot].seen;
            seenItems[slot].seen = true;
            seenItems[slot].item = item;
            // The first time with the notice, outside the game flow's flag 0x40 (GF+0x84): the player
            // manager's line for the item (0x102DC330: its {item, rank} table +0x100C, the line through
            // the dialogue manager's 0x10298830). [I] Not mirrored (docs/deviations.md T89)
            (void)first;
            (void)notice;
        }
        // A weapon (1..0x16): its ammunition seen too, without the notice
        if (u32(item - 1) > 0x15) return;
        const i32 ammo = Inventory::ammunitionTypeOf(item);  // 0x10053670
        if (ammo == -1 || ammo == item) return;
        notice = false;
        item = ammo;
    }
}

bool zd_Player::itemIsSeen(i32 item) const {
    // 0x1019A210
    const u32 slot = u32(seenSlot(item));
    return slot < 0x70 && seenItems[slot].seen;
}

}  // namespace rabbids
