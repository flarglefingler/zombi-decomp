#pragma once

#include "Rabbids/Behaviours/HitBehaviours.h"

// PlayerHit: the player's hit behaviours, what the player's receiver (0x100E16D0) starts when a hit lands:
//   BehaviourPlayerHit           (slot 8)     the hit in first person
//   BehaviourPlayerHitThird      (slot 7)     the hit in the third person (an interaction's puppet)
//   BehaviourPlayerHitExplosion  (slot 0x57)  the hit by an explosion or a kick, with a knock-back
// Was: behaviour_player_hit.h / behaviour_player_hit.cpp, behaviour_player_hit_explosion.h /
// behaviour_player_hit_explosion.cpp, behaviour_player_hit_third.h (folded together in wave 4).
// Spec: docs/gameplay/melee.md 7.2, docs/gameplay/zombie_types.md 6.4, docs/gameplay/loot.md 4.

namespace Rabbids {

// The player's hit in first person, behaviour 8 (vtable 0x1031A834, made by the table's 0x1000DB70
// or 0x100D8740; prio 5, channels 4, blocked 4): a paf of the hit types the player's receiver
// (0x100E16D0) starts directly. Its enter (0x100F7450) turns the reaction's animation off (+0x7D)
// and runs the player's hit enter (0x100F7240, shared with the third-person 7, vtable 0x1031A800):
// the damage, then for a living player the voice (35 ONO_DIE when it killed, else 30 ONO_ISHIT_GEN,
// 29 / 39 / 40 for explosions, burns and blinding) and the effects kit's sound. The update is the
// hit's (0x10261D10): with no action played it's done on its first. An explosion's hit is
// behaviour 0x57 (PlayerHit.h), on the same enter. docs/gameplay/melee.md 7.2.
class BehaviourPlayerHit : public BehaviourHit {
public:
    static constexpr i32 kSlotId = kBehaviourPlayerHit;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }

    // 0x100F7450 -> 0x100F7240
    void enter(bool resumed) override;

protected:
    // 0x100F7240: the hit's enter (0x10260620: the damage); then, alive before it, the reaction
    // (vt+0x140) played with +0x7D, and the voices
    void hitEnter(bool resumed);
};

// The player's hit by an explosion (a paf with 0x1000) or a 0x8020 kick, in first person:
// behaviour 0x57 (0x90 bytes, vtable 0x1031A868, made by the table's 0x1000DB40 or 0x100D86F0;
// prio 5, channels 0x16, blocked 0x16). Its enter (0x100F73E0) is the player's hit enter with the
// reaction played (its b1 set), then the knock-back's time, m_Hit_MoveAnim's length; its update
// (0x100FE330) pushes the player along the paf's horizontal direction (else away from its sender,
// or backward when the player sent it) at m_Hit_MoveAnim's speed for the time left, the steering's
// maximum raised to 20 for those frames; once the time is out, done when the reaction's action is
// over. docs/gameplay/melee.md 7.2; docs/gameplay/zombie_types.md 6.4.
class BehaviourPlayerHitExplosion final : public BehaviourPlayerHit {
public:
    static constexpr i32 kSlotId = kBehaviourPlayerHitExplosion;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }

    // 0x100F73E0
    void enter(bool resumed) override;

    // 0x100FE330
    i32 update(f32 dt, bool abort) override;

    f32 moveTime() const { return moveTime_; }  // the tools

private:
    f32 moveTime_ = 0;     // +0x88: the knock-back's time left
    i32 reaction_ = -1;    // +0x8C: the puppet's action when it entered (with +0x7D)
};

// The player's hit in the third person, behaviour 7 (vtable 0x1031A800, made by the table's
// 0x1000D890 or 0x100D86A0; prio 5, channels 0x14, blocked 0x14): what the player's receiver
// (0x100E16D0) starts directly when the actor has a third-person puppet (its puppet's vt+0x94(2):
// an interaction's or the backpack's kneel, the scope). Its enter is the player's hit enter itself
// (0x100F7240, no 0x100F7450): the reaction's generic action played on that puppet; its update the
// hit's (0x10261D10). Its channels meet an interaction's (0x34: blocked 0x32 holds 0x10), so with
// the same priority its start ends the interaction (a loot's kneel: the screen's close, the
// callback's exit). docs/gameplay/melee.md 7.2, docs/gameplay/loot.md 4.
class BehaviourPlayerHitThird final : public BehaviourPlayerHit {
public:
    static constexpr i32 kSlotId = kBehaviourPlayerHitThird;  // the behaviour table's slot

    i32 id() const override { return kSlotId; }

    // 0x100F7240
    void enter(bool resumed) override { hitEnter(resumed); }
};

}  // namespace Rabbids
