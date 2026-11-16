#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

void BunnyActor::burnStart(const DamageInfo& paf, bool quiet) {
    // 0x10095920: the initial one-point flinch is suppressed for explosion rolls,
    // armour, crossings and incompatible poses. It is a direct reaction, not a
    // second queued hit (0x10010500 constructs the local paf).
    if (!burn_.null()) return;
    Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (!quiet && !m_Armored && healthOf(false) > 1 && !crossing(false) && p && !(p->customFlags() & 8) &&
        !p->category(7) && !p->category(2) && !p->category(3) && canDo(7, false)) {
        DamageInfo flinch;
        flinch.target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        flinch.type = 0x101;
        flinch.damage = 1;
        flinch.dir = paf.dir;
        flinch.pos = paf.pos;
        flinch.sender = paf.sender;
        flinch.weaponType = 1;
        flinch.parts.emplace_back(); // 0x1001D380(0), appended by 0x10010500
        auto reaction = std::make_unique<BehaviourHitReaction>();
        reaction->initHit(flinch, false);
        BehaviourHandle handle;
        startDirect(handle, std::move(reaction));
    }

    Actor::burnStart(paf, quiet);
}

} // namespace rabbids
