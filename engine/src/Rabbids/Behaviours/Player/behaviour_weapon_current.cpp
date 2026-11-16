#include "Rabbids/Behaviours/Player/behaviour_weapon_current.h"

#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace Rabbids {

void BehaviourWeaponCurrent::enter(bool) {
    // 0x100F69E0: each type that isn't −1 made current (0x1024A800(type, 1)); with its instance's
    // weapon (0x1024A360, 0x100D9000, 0x10169600, 0x100D9140), 0x100E5740(type, 0, +8)
    PlayableActor* a = actor_;
    Inventory* inv = a ? a->inventory() : nullptr;
    if (!inv) return;
    for (const i32 t : types_) {
        if (t == -1) continue;
        inv->currentSet(t, true);
        const i32 i = inv->indexOf(t);
        if (i != -1 && inv->weaponOf(i)) a->weaponPrepare(t, false, sound_);
    }
}

i32 BehaviourWeaponCurrent::update(f32, bool abort) {
    // 0x100FA8B0: done once the switch is over (0x100E6AC0); else aborted on abort
    if (!actor_ || actor_->switchOver()) return kDone;
    return abort ? kAborted : kRunning;
}

}  // namespace Rabbids
