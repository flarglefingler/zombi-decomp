#include "rabbids/behaviour_wait_upright.h"

#include "rabbids/actor.h"
#include "rabbids/base_enemy_puppet.h"

namespace rabbids {

void zd_BehaviourWaitUpright::enter(bool resumed) {
    // 0x10263520
    auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_ ? owner_->puppet() : nullptr);  // vt+0xA4
    if (generic_ == 0x10000) {
        generic_ = 0;
        if (p) {
            // 0x100CEF30: 1 when the puppet crawls (its category, vt+0x124, is 4); a lying one's
            // category picked by how its ragdoll lies (0x10276320: 0x17, 0x12, 0x13, 0x15, 0x14),
            // else 2. [I] The ragdoll's orientation isn't read (MOTION isn't implemented): 2
            const bool crawling = p->categoryCurrent() == 4;
            if (p->category(2)) p->categorySet(2);
            generic_ = crawling ? 1 : 0;
        }
    }
    zd_BehaviourGenericAction::enter(resumed);  // 0x10263630
    // (the puppet's +0x283 and +0x284, a word, cleared: the ragdoll's flags, [I] not modelled)
    if (p) p->categorySet(2);  // vt+0x120
}

}  // namespace rabbids
