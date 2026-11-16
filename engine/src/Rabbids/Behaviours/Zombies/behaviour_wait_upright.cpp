#include "Rabbids/Behaviours/Zombies/behaviour_wait_upright.h"

#include "Rabbids/Entity/actor.h"
#include "Rabbids/Zombies/base_enemy_puppet.h"

namespace rabbids {

void BehaviourWaitUpright::enter(bool resumed) {
    // 0x10263520: the enemy puppet (vt+0xA4); the idle's generic (0x10000) becomes 0, then the
    // lying pose's get-up (0x100CEF30's result, 1 for a crawler; the lying category picked from the
    // ragdoll's body 5, 0x10276320: Rabbids/Puppet/puppet_ragdoll.cpp)
    auto* body = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (generic_ == 0x10000) {
        generic_ = 0;
        if (body) generic_ = body->lyingPoseSet() ? 1 : 0;
    }

    BehaviourGenericAction::enter(resumed);  // 0x10263630
    if (body) {
        body->ragdollFlagsSet(false, false);  // +0x283 = +0x284 = 0
        body->categorySet(2);                 // vt+0x120
    }
}

}  // namespace rabbids
