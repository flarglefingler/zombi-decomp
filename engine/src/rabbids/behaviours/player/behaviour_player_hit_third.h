#pragma once

#include "rabbids/behaviours/player/behaviour_player_hit.h"

// The player's hit in the third person, behaviour 7 (vtable 0x1031A800, made by the table's
// 0x1000D890 or 0x100D86A0; prio 5, channels 0x14, blocked 0x14): what the player's receiver
// (0x100E16D0) starts directly when the actor has a third-person puppet (its puppet's vt+0x94(2):
// an interaction's or the backpack's kneel, the scope). Its enter is the player's hit enter itself
// (0x100F7240, no 0x100F7450): the reaction's generic action played on that puppet; its update the
// hit's (0x10261D10). Its channels meet an interaction's (0x34: blocked 0x32 holds 0x10), so with
// the same priority its start ends the interaction (a loot's kneel: the screen's close, the
// callback's exit). docs/gameplay/melee.md 7.2, docs/gameplay/loot.md 4.
namespace rabbids {

class zd_BehaviourPlayerHitThird final : public zd_BehaviourPlayerHit {
public:
    i32 id() const override { return 7; }

    // 0x100F7240
    void enter(bool resumed) override { hitEnter(resumed); }
};

}  // namespace rabbids
