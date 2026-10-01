// rabbids::BunnyActor's damage: what a zombie does with a paf (vt+0x160, 0x10097F20) and the hit
// behaviour it picks (vt+0x120, 0x10095BF0). docs/gameplay/melee.md 5.3.

#include "rabbids/behaviour_hit_reaction.h"
#include "rabbids/bunny_actor.h"
#include "rabbids/puppet.h"

namespace rabbids {

void BunnyActor::pafReceive(const zd_Paf& paf) {
    // 0x10097F20. Without +0x478 (a special zombie's), a zombie whose puppet is on the ground
    // (category 6) keeps a player attacker's object reference (+0x410: the perception's, [I] not
    // kept); the immunities of the specials' parts (+0xD26 armour, +0xE94 the jammer's bones, a
    // pushed zombie's with +0xA64) don't apply to this one. Then the ActorDetector's 0x10258810: the
    // dispatch (0x10255510) and the detector's learning
    pafDispatch(paf);
    attackerLearn(paf);
}

std::unique_ptr<zd_Behaviour> BunnyActor::hitBehaviour(const zd_Paf& paf) {
    // 0x10095BF0
    hitReceived_ = true;
    // [I] Stand-in for 0x10254630 and the zombie's hit behaviours (docs/deviations.md T38): the
    // damage part of behaviour 7's enter (0x10260650) at once, on a behaviour made for it and not
    // scheduled
    zd_BehaviourHitReaction h;
    h.init(paf, true);  // 0x10262650 (the zombie's 0x10092E50 passes 1)
    h.actorSet(this);
    h.enter(false);
    lastHit_.count++;
    lastHit_.bone = h.bone();
    lastHit_.damage = h.damageApplied();
    lastHit_.level = h.level();
    lastHit_.down = h.down();
    lastHit_.headshot = h.headshot();
    return nullptr;
}

}  // namespace rabbids
