#pragma once

#include "rabbids/behaviour.h"
#include "rabbids/weapon_hits.h"

// A shot of the actor's weapon in hand: the gamecode's common base of the player's fire-arm shot
// (behaviour 0x20, vtable 0x1031A2AC) and melee swing (0x3F): its init (0x1025EBF0: the attack,
// the hits found at the press, the action, PlayAction's b2), its enter (0x1025E4C0: the actor's
// shot, vt+0x1D8, unless the weapon waits for its animation's shot signal; the action played),
// its update (0x1025E900: done once the action has played) and its stop (0x1025E690: the
// weapon's shot ended, vt+0x158; aborted, the action stopped). docs/gameplay/melee.md 3.3.
namespace rabbids {

class zd_BehaviourShoot : public zd_Behaviour {
public:
    // 0x1025EBF0 (the hits list assigned, 0x1025E360)
    void init(i32 attack, const zd_WeaponHits& hits, i32 action, bool b2);
    // 0x1025E4C0
    void enter(bool resumed) override;
    // 0x1025E900
    i32 update(f32 dt, bool abort) override;
    // 0x1025E690
    i32 stop(i32 reason) override;

protected:
    i32 attack_ = 0;          // +8
    zd_WeaponHits hits_;      // +0xC
    i32 action_ = -1;         // +0x1C
    bool shot_ = false;       // +0x20: the actor's shot done (at once without m_SignalAnimation_HaveShootSignal)
    bool b2_ = false;         // +0x21
    bool continued_ = false;  // +0x22: a continuous fire's start
    i32 clip_ = 0;            // +0x24: the clip at the enter
};

}  // namespace rabbids
