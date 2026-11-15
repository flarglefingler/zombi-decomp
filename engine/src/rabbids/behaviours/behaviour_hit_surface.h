#pragma once

#include "rabbids/behaviours/behaviour_hit.h"

// The hit a surface does to an actor standing on it, behaviour 0xD (0x88 bytes, the hit base's size
// under vtable 0x10324374; the zombie's table's factory, or the same class the actor's vt+0x124
// (0x10254890) makes without one): the damage of a paf of type 0x4000, the one an actor with
// m_GMat_Check sends itself from the game material's record (Actor::surfaceDamage, 0x10254FF0).
// Initialised by 0x10262900 with the damage and the sender (no direction, impulse, position or
// weapon), enter 0x10261830, the hit base's update (0x10261D10); priority 5, channels 2 and 4, blocked
// the same (0x100914B0, 0x10091480). The player doesn't use it: its own paf receiver (0x100E16D0)
// starts its hit behaviour for every type. docs/gameplay/zombies.md 5.10.
namespace rabbids {

class Entity;

class zd_BehaviourHitSurface final : public zd_BehaviourHit {
public:
    i32 id() const override { return 0xD; }

    // 0x10262900: +0x34 the damage, +0x38 the impulse and +0x3C the position cleared, +0x28 the
    // direction (0, 1, 0), +0x48 the weapon type -1, the sender (0x1025C820: its handle, none for
    // none), +0x50 and +0x70 cleared, +0x7D set (the reaction is played), +0x7C and +0x7E cleared
    void initSurface(f32 damage, Entity* sender);

    // 0x10261830: the hit base's enter (the action's, the death's generic, the damage), then for a
    // standing actor with an enemy puppet the generic 0x80019 (the puppet's vt+0x1BC) and the hit
    // effect of m_CharacterVFX at level 1 on the Spine (0x10267A00)
    void enter(bool resumed) override;
};

}  // namespace rabbids
