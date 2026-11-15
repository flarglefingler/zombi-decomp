// The game player's items seen (+0x50): docs/gameplay/inventory.md 13.
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
constexpr u32 kFlowMultiplayer = 0x40;  // GF+0x84 bit 6
}  // namespace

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

            // The first time with the notice, outside multiplayer (GF+0x84 bit 6): the players list's line
            // for the item (0x102DC330), which the dialogue manager plays
            if (first && notice) {
                Universe* universe = Universe::instance();
                const bool multiplayer = universe && (universe->gameFlow().flags() & kFlowMultiplayer);
                if (!multiplayer)
                    if (PlayerManager* manager = PlayerManager::instance()) manager->itemDiscoveryPlay(item);
            }
        }

        // A weapon (1..0x16): its ammunition seen too, without the notice
        if (u32(item - 1) > 0x15) return;
        const i32 ammo = Inventory::ammunitionTypeOf(item);  // 0x10053670
        if (ammo == -1 || ammo == item) return;
        notice = false;
        item = ammo;
    }
}

void zd_Player::perkSet(i32 weapon, u32 perk) {
    // 0x10199E40 (the save's 0x101BB530 first: [I] a read, unused)
    if (u32(weapon - 1) >= 0x16 || perk >= 6) return;
    seenItems[size_t(weapon - 1)].perks |= u8(1u << perk);  // +0x4D + 8 × weapon
}

bool zd_Player::perkIs(i32 weapon, u32 perk) const {
    // 0x1019A240
    if (u32(weapon - 1) >= 0x16 || perk >= 6) return false;
    return (seenItems[size_t(weapon - 1)].perks >> perk) & 1;
}

void zd_Player::weaponProgressionRestore(const std::vector<zd_WeaponState>& states) {
    // 0x1019A460
    for (zd_SeenItem& e : seenItems) e = zd_SeenItem{};  // (+0x50 −1, the u16 at +0x54 0)
    for (const zd_WeaponState& w : states) {
        if (w.known) {
            const i32 t = w.type;
            if (t < 0x268) {
                const u32 slot = u32(seenSlot(t));
                if (slot < 0x70) {
                    seenItems[slot].seen = true;
                    seenItems[slot].item = t;
                }
            }

            if (u32(t - 1) < 0x16) {
                const i32 ammo = Inventory::ammunitionTypeOf(t);  // 0x10053670
                if (ammo != -1 && ammo != t) itemSeen(ammo, false);  // 0x10199D90
            }
        }

        if (0 < w.type && w.type < 0x17)
            for (const auto& perk : w.perks)
                if (perk.second) perkSet(w.type, u32(perk.first));  // 0x10199E40
    }
}

std::vector<zd_Player::zd_WeaponState> zd_Player::weaponProgressionCapture() const {
    // 0x1019A5C0
    std::vector<zd_WeaponState> out;
    for (const zd_SeenItem& e : seenItems) {
        zd_WeaponState w;
        w.type = e.item;
        w.known = e.seen;
        if (0 < e.item && e.item < 0x17)
            for (u32 u = 0; u < 6; u++) w.perks.push_back({i32(u), perkIs(e.item, u)});
        out.push_back(std::move(w));
    }

    return out;
}

bool zd_Player::itemIsSeen(i32 item) const {
    // 0x1019A210
    const u32 slot = u32(seenSlot(item));
    return slot < 0x70 && seenItems[slot].seen;
}

}  // namespace rabbids
