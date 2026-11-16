#include "Rabbids/Behaviours/Player/behaviour_weapon_clear.h"

#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace Rabbids {

void BehaviourWeaponClear::enter(bool) {
    // 0x100F7F40: repeatedly remove the first weapon. Inventory::remove also removes its app slot.
    Inventory* inventory = actor_ ? actor_->inventory() : nullptr;
    if (!inventory) return;
    for (i32 index = inventory->firstWeapon(); index != -1; index = inventory->firstWeapon()) {
        const i32 type = inventory->itemType(index);
        actor_->weaponRemove(index);
        inventory->remove(type, index);
    }
}

i32 BehaviourWeaponClear::update(f32, bool abort) {
    // 0x100FA8B0, shared with behaviour 0x26.
    if (!actor_ || actor_->switchOver()) return kDone;
    return abort ? kAborted : kRunning;
}

}  // namespace Rabbids
