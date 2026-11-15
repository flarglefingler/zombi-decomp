#pragma once

#include "rabbids/behaviours/player/behaviour_shoot.h"

// The player's melee swing, behaviour 0x3F (vtable 0x1031AB40, made by 0x100EB890; prio 3,
// channels 0x41, blocked 0xC0: it needs the aim's channel 0x40): a shot of the hand-to-hand weapon
// in hand (rabbids/behaviours/player/behaviour_shoot.h) whose action (40 Strike_Loose for the bat) plays at the
// weapon's strain speed for the stamina (vt+0x11C), drains the stamina (the hand-to-hand bash
// rate), turns into its "Win" follow-up (41) once a hit has counted, and voices the hit (47
// ONO_EFF_KICKBAT). docs/gameplay/melee.md 3.3.
namespace rabbids {

class zd_BehaviourMeleeAttack final : public zd_BehaviourShoot {
public:
    i32 id() const override { return 0x3F; }

    // 0x100F8B60
    void enter(bool resumed) override;

    // 0x10105B70
    i32 update(f32 dt, bool abort) override;

private:
    u32 shotsAtEnter_ = 0;     // +0x28: the weapon's counted shots (+0x58C) at the enter
    f32 strain_ = 0;           // +0x2C: 1 − the stamina at the enter
    bool voiceAllowed_ = true; // +0x30
};

}  // namespace rabbids
