#pragma once

#include "rabbids/behaviours/behaviour_hit.h"

// The player's hit in first person, behaviour 8 (vtable 0x1031A834, made by the table's 0x1000DB70
// or 0x100D8740; prio 5, channels 4, blocked 4): a paf of the hit types the player's receiver
// (0x100E16D0) starts directly. Its enter (0x100F7450) turns the reaction's animation off (+0x7D)
// and runs the player's hit enter (0x100F7240, shared with the third-person 7, vtable 0x1031A800):
// the damage, then for a living player the voice (35 ONO_DIE when it killed, else 30 ONO_ISHIT_GEN,
// 29 / 39 / 40 for explosions, burns and blinding) and the effects kit's sound. The update is the
// hit's (0x10261D10): with no action played it's done on its first. An explosion's hit is
// behaviour 0x57 (behaviour_player_hit_explosion.h), on the same enter. docs/gameplay/melee.md 7.2.
namespace rabbids {

class zd_BehaviourPlayerHit : public zd_BehaviourHit {
public:
    i32 id() const override { return 8; }

    // 0x100F7450 -> 0x100F7240
    void enter(bool resumed) override;

protected:
    // 0x100F7240: the hit's enter (0x10260620: the damage); then, alive before it, the reaction
    // (vt+0x140) played with +0x7D, and the voices
    void hitEnter(bool resumed);
};

}  // namespace rabbids
