#pragma once

#include "rabbids/behaviours/player/behaviour_player_hit.h"

// The player's hit by an explosion (a paf with 0x1000) or a 0x8020 kick, in first person:
// behaviour 0x57 (0x90 bytes, vtable 0x1031A868, made by the table's 0x1000DB40 or 0x100D86F0;
// prio 5, channels 0x16, blocked 0x16). Its enter (0x100F73E0) is the player's hit enter with the
// reaction played (its b1 set), then the knock-back's time, m_Hit_MoveAnim's length; its update
// (0x100FE330) pushes the player along the paf's horizontal direction (else away from its sender,
// or backward when the player sent it) at m_Hit_MoveAnim's speed for the time left, the steering's
// maximum raised to 20 for those frames; once the time is out, done when the reaction's action is
// over. docs/gameplay/melee.md 7.2; docs/gameplay/zombie_types.md 6.4.
namespace rabbids {

class zd_BehaviourPlayerHitExplosion final : public zd_BehaviourPlayerHit {
public:
    i32 id() const override { return 0x57; }

    // 0x100F73E0
    void enter(bool resumed) override;

    // 0x100FE330
    i32 update(f32 dt, bool abort) override;

    f32 moveTime() const { return moveTime_; }  // the tools

private:
    f32 moveTime_ = 0;     // +0x88: the knock-back's time left
    i32 reaction_ = -1;    // +0x8C: the puppet's action when it entered (with +0x7D)
};

}  // namespace rabbids
