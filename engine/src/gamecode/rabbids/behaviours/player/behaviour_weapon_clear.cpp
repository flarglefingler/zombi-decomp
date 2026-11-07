#include "rabbids/behaviours/player/behaviour_weapon_clear.h"

#include "rabbids/inventory/inventory.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

void zd_BehaviourWeaponClear::enter(bool) {
    // 0x100F7F40: repeatedly remove the first weapon. Inventory::remove also removes its app slot.
    Inventory* inventory = actor_ ? actor_->inventory() : nullptr;
    if (!inventory) return;
    for (i32 index = inventory->firstWeapon(); index != -1; index = inventory->firstWeapon()) {
        const i32 type = inventory->itemType(index);
        actor_->weaponRemove(index);
        inventory->remove(type, index);
    }
}

i32 zd_BehaviourWeaponClear::update(f32, bool abort) {
    // 0x100FA8B0, shared with behaviour 0x26.
    if (!actor_ || actor_->switchOver()) return kDone;
    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
