#pragma once

#include "Rabbids/Behaviours/behaviour.h"
#include "Rabbids/Weapons/weapon_hits.h"

// A shot of the actor's weapon in hand: the player's fire-arm shot, behaviour 0x20 (vtable
// 0x1031A2AC, made by 0x100EB5A0; prio 4, channels 0x41, blocked 0x40), whose functions are the
// gamecode's common base of the melee swing (0x3F) too: its init (0x1025EBF0: the attack, the hits
// found at the press, the action, PlayAction's b2), its enter (0x1025E4C0: the actor's shot,
// vt+0x1D8, unless the weapon waits for its animation's shot signal; the action played), its
// update (0x1025E900: a hand-to-hand weapon's done once the action has played, a fire-arm's once
// the weapon's shot is over, a continuous gun's burst shot after shot until its clip is empty), its
// stop (0x1025E690: a continuous gun's loop stopped and an automatic's tail; the weapon's shot ended,
// vt+0x158; aborted, the action stopped unless the release, 0x21, runs) and its vt+0x34 (0x1025E470: the actor's vt+0x1F8, whether the next shot may
// follow). docs/gameplay/melee.md 3.3, docs/gameplay/firearms.md 3.3.
namespace rabbids {

class BehaviourShoot : public Behaviour {
public:
    i32 id() const override { return 0x20; }

    // vt+0x34 (0x1025E470 -> the actor's vt+0x1F8, 0x10255E70): no weapon in hand, or its
    // vt+0x134 (chainReady): the weapon controller's chain of a shot into the next (0x100F1A90)
    bool chainable() const;

    // 0x1025EBF0 (the hits list assigned, 0x1025E360)
    void init(i32 attack, const WeaponHits& hits, i32 action, bool b2);

    // 0x1025E4C0
    void enter(bool resumed) override;

    // 0x1025E900
    i32 update(f32 dt, bool abort) override;

    // 0x1025E690
    i32 stop(i32 reason) override;

protected:
    i32 attack_ = 0;          // +8
    WeaponHits hits_;      // +0xC
    i32 action_ = -1;         // +0x1C
    bool m_SignalAnimation_HaveShootSignal =
        false;       // +0x20: the actor's shot done (at once without m_SignalAnimation_HaveShootSignal)
    bool b2_ = false;         // +0x21
    bool continued_ = false;  // +0x22: a continuous fire's start
    i32 clip_ = 0;            // +0x24: the clip at the enter
};

}  // namespace rabbids
