#include "rabbids/bunny/bunny_actor.h"

#include "rabbids/drc/app_inventory.h"
#include "rabbids/managers/drc_manager.h"

namespace rabbids {

void BunnyActor::playerZombieRecordSet(bool fake, const std::vector<PlayerZombieLootItem>& items) {
    // 0x102373B0 -> 0x10178170: the callback's type 9 has the dead player's item/count pairs.
    // The fake John Doe additionally takes 0x10098870's 100-health stuck-zombie path.
    fakePlayerZombie_ = fake;
    playerZombieLoot_ = items;
    if (fake) {
        stuckSet(true, 1);
        healthSet(100.0f, false, true);  // 0x10098870, normal mode
    }
}

i32 BunnyActor::playerZombieLootTake() {
    // 0x10097C80: John Doe's callback hands the bug-out bag and every item directly to the
    // player's inventory. A real former survivor uses the same handover from the loot screen;
    // that screen's GamePad application is still [I], so it can call this method when ported.
    DRCManager* drc = DRCManager::instance();
    AppInventory* inventory = drc ? drc->inventory() : nullptr;
    if (!inventory) return 0;
    i32 taken = 0;
    core::Mat4 at = core::Mat4::identity();
    if (object) object->zd_MatrixGetM44(&at);
    if (fakePlayerZombie_) taken += inventory->add(0x214, at, 1, 1);
    for (const PlayerZombieLootItem& item : playerZombieLoot_)
        if (item.type >= 0 && item.count != 0) taken += inventory->add(item.type, at, item.count, -1);
    playerZombieLoot_.clear();
    return taken;
}

}  // namespace rabbids
