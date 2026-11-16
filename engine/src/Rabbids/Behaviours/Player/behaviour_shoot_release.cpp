#include "Rabbids/Behaviours/Player/behaviour_shoot_release.h"

#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace rabbids {

void BehaviourShootRelease::enter(bool resumed) {
    // 0x1000E6F0: the actor's 0x10256110: the weapon in hand's (vt+0x1D4) shot ended (vt+0x158)
    (void)resumed;
    if (actor_)
        if (Weapon_Entity* w = actor_->weaponInHand()) w->shotEnd();
}

i32 BehaviourShootRelease::update(f32 dt, bool abort) {
    // 0x1000E980: aborted, 3; done once the actor's vt+0x1F0 (0x100E5CB0) or vt+0x1F8 (0x10255E70)
    (void)dt;
    if (abort) return kAborted;
    PlayableActor* pa = actor_;
    if (pa && (pa->reloadAllowed() || pa->chainReady())) return kDone;

    return kRunning;
}

}  // namespace rabbids
