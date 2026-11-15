#include "rabbids/behaviours/player/behaviour_player_action.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/managers/achievement_manager/achievement_manager.h"

#include "rabbids/entity/actor.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

void zd_BehaviourPlayerAction::enter(bool) {
    // 0x100F8170: the weapon put away at once (the actor's vt+0x12C, then 0x100E5A40(-1): a
    // non-positive speed calls the lowering's end 0x100E62B0 directly), then the actor's
    // 0x1025BF60(+8, 0, 0): the action on its puppet (vt+0x128)
    if (actor_) actor_->lowerWeapon(-1.0f);
    if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->playAction(action_, false, false, 0);
}

i32 zd_BehaviourPlayerAction::update(f32, bool abort) {
    // 0x10103090: done once the actor's 0x1025BE80(+8) finds the action over (its puppet's
    // 0x10273350; done without a puppet); else running, or aborted when asked
    const Puppet* p = owner_ ? owner_->puppet() : nullptr;
    if (!p || p->actions().zd_NotPlaying(action_)) return kDone;

    return abort ? kAborted : kRunning;
}

void zd_BehaviourPlayerAction::exit(bool aborted) {
    // 0x100FA1C0: aborted, the action stopped (0x1025BFC0); the weapon raised with behaviour 0x48
    // (vt+0x12C, then 0x100E5870(1)). For action 500 with the player manager: the award manager's
    // award 6 (0x102B12E0(6, 1) on the game manager's +0x6C) and 0x1019F8A0, an empty function.
    // The award also runs when this action is aborted.
    if (aborted)
        if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->stopAction(action_);
    if (actor_) actor_->raiseWeapon(true);
    if (action_ == 500 && PlayerManager::instance())
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(6);
}

}  // namespace rabbids
