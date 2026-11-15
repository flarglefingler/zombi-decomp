#pragma once

#include "rabbids/behaviours/bunny/behaviour_hit_reaction.h"

// A hit on a zombie that's dead or not standing, behaviour 8 (0x98 bytes, the hit reaction's
// class under vtable 0x103243A8: the zombie's table's factory 0x10090DD0, or the default of
// 0x10252660; enter 0x10261620 = 0x10260650, update 0x10261E20): initialised by 0x10262780, which
// leaves the reaction unplayed (+0x7D / +0x7E cleared, no turn, +0x89 cleared), so the hit's damage
// and sounds count and the body keeps its pose. docs/gameplay/melee.md 5.3.
namespace rabbids {

class zd_BehaviourHitReactionDown final : public zd_BehaviourHitReaction {
public:
    i32 id() const override { return 8; }

    // 0x10262780: +0x7C the paf's kill bit, +0x7D / +0x7E = 0, the paf copied (0x1006D230), +0x8B
    // and +0x89 cleared
    void initDown(const zd_Paf& paf) {
        kill_ = (paf.type >> 23) & 1;
        animate_ = false;
        genericB1_ = false;
        paf_ = paf;
        b8B_ = false;
        armourHit_ = false;
    }
};

}  // namespace rabbids
