#pragma once

#include "Rabbids/Behaviours/behaviour.h"
#include "Rabbids/Weapons/weapon_hits.h"

// The player's push (the shove), behaviour 0x2B (vtable 0x1031A7CC, made by 0x100EB6F0; prio 4,
// channels 0x11, blocked 0x90): 46 Weapon_Pickaxe_Push (212 in a crouch area) played; once its
// signal list 1001 is live, the front kick's weapon (the boots, PA+0xE18) shoots its push attack
// (attack 1: the zone's capsule, Rabbids/Weapons/Weapon_Entity/weapon_entity_hand_to_hand.h); the voice 46
// ONO_EFF_PUSHBACK when it reached an entity; done once the action has played. Every frame: the
// action's speed by the push curve and the strain, the controller's move and turn factors
// (hthCoefFromTime_Move / _Rotate) and the push-back stamina drain. docs/gameplay/melee.md 3.4.
namespace rabbids {

class BehaviourPush final : public Behaviour {
public:
    i32 id() const override { return 0x2B; }

    // 0x10105F80: the hits found at the press (+0x1C list)
    void init(const WeaponHits& hits) { hits_ = hits; }

    // 0x100F7B50
    void enter(bool resumed) override;

    // 0x101001D0
    i32 update(f32 dt, bool abort) override;

    // 0x100F97A0 (the stop is the base's 0x1000E700)
    void exit(bool aborted) override;

private:
    i32 state_ = 0;            // +8: 0 the boots armed, 1 the push, 2 its end, 3 resumed
    f32 time_ = 0;             // +0xC
    i32 action_ = 0x2E;        // +0x10
    f32 strain_ = 0;           // +0x14
    bool voiceAllowed_ = true; // +0x18
    WeaponHits hits_;       // +0x1C
    bool shot_ = false;        // +0x2C: the push's shot made
};

}  // namespace rabbids
