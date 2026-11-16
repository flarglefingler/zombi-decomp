#pragma once

#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction.h"

// An explosion's hit on a zombie, behaviour 0xF (0x98 bytes, the hit reaction's class under vtable
// 0x103244AC: the zombie's table's factory 0x10090D70, or the same class the dispatch makes without
// one, 0x10255510; enter 0x10260470, update 0x10261E20): a paf with the explosion bit 0x1000
// (rabbids::Effect_Explosion's pass: a grenade's, a mine's, an explosive zombie's), its direction
// made radial and its weapon type 0x12F, half the time (m_DamageExplosion_BurningProbability) the
// zombie set on fire, then the hit's enter, whose explosion branch throws the zombie (kills it) or
// pushes it, and cuts its limbs. docs/gameplay/zombie_types.md 6.4; docs/gameplay/gore.md 5.2.
namespace Rabbids {

class BehaviourHitExplosion final : public BehaviourHitReaction {
public:
    i32 id() const override { return 0xF; }

    // 0x10262500: +0x7C the paf's kill bit (0x800000), +0x7D set and +0x7E cleared, the paf copied
    // (0x1006D230), +0x8A cleared and +0x8B set, +0x90 and +0x89 cleared: 0x10262650 with b = 1
    void initExplosion(const DamageInfo& paf) { initHit(paf, true); }

    // 0x10260470
    void enter(bool resumed) override;
};

}  // namespace Rabbids
