// rabbids::BunnyActor's stuck zombie (docs/gameplay/zombie_types.md 10): the take's flag and type.
// Its brain is the controller's state 9 (bunny_controller_stuck.cpp), its maps the puppet's
// (bunny_puppet_stuck.cpp).

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"

namespace rabbids {

void BunnyActor::stuckSet(bool on, i32 type) {
    // 0x10099340: +0xE78 and +0xE74 set for every zombie; a stuck one walks (speed category 1,
    // +0x46C) without rage (+0xE40), and its body (vt+0xA4) has no ragdoll (+0x44) and its type's
    // map (another type: none)
    stuck_ = on;
    stuckType_ = type;
    if (!on) return;
    speedCategory_ = 1;
    rage_ = 0.0f;
    BaseEnemy_Puppet* p = body();
    if (!p) return;
    p->ragdollAuthorizeSet(false);  // +0x44 m_bAuthorizeRagdoll
    auto* bp = dynamic_cast<BunnyPuppet*>(p);
    if (!bp) return;
    if (type == 1)
        bp->stuckMap1Set();  // 0x10086AE0
    else if (type == 2)
        bp->stuckMap2Set();  // 0x10086F50
    else if (type == 3)
        bp->stuckMap3Set();  // 0x10087060
}

}  // namespace rabbids
