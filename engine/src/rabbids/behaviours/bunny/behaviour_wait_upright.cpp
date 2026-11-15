#include "rabbids/behaviours/bunny/behaviour_wait_upright.h"

#include "rabbids/entity/actor.h"
#include "rabbids/bunny/base_enemy_puppet.h"

namespace rabbids {

void zd_BehaviourWaitUpright::enter(bool resumed) {
    // 0x10263520: the enemy puppet (vt+0xA4); the idle's generic (0x10000) becomes 0, then the
    // lying pose's get-up (0x100CEF30's result, 1 for a crawler; the lying category picked from the
    // ragdoll's body 5, 0x10276320: rabbids/puppet/puppet_ragdoll.cpp)
    auto* body = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (generic_ == 0x10000) {
        generic_ = 0;
        if (body) generic_ = body->lyingPoseSet() ? 1 : 0;
    }

    zd_BehaviourGenericAction::enter(resumed);  // 0x10263630
    if (body) {
        body->ragdollFlagsSet(false, false);  // +0x283 = +0x284 = 0
        body->categorySet(2);                 // vt+0x120
    }
}

}  // namespace rabbids
