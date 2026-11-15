#pragma once

#include "rabbids/behaviours/behaviour.h"

// The player's aim, behaviour 0x32 (vtable 0x1031A9A0, made by 0x100EB600; prio 3, channels 0x31,
// blocked 0x30): with a weapon in hand and action 7 (aim) held, the weapon raised (47
// Weapon_Pickaxe_NeutreToAim for the bat) and held up while the aim lasts: the actor aiming
// (0x100DC1F0: the behaviours' channel 0x40, which the swing needs), the gait 2 and the puppet's
// category 5; its stop lowers it (48 AimToNeutre). The controller starts it and the aim's end
// (behaviour 0x33) ends it. docs/gameplay/melee.md 3.2.
namespace rabbids {

class zd_BehaviourAim final : public zd_Behaviour {
public:
    i32 id() const override { return 0x32; }

    // +8: the way it starts (the controller's: 1 from a fire-arm's reload, else 2; 0 the take-out's)
    void modeSet(i32 m) { mode_ = m; }

    // 0x100F6AD0
    void enter(bool resumed) override;

    // 0x100FA8F0
    i32 update(f32 dt, bool abort) override;

    // 0x100F8C10
    i32 stop(i32 reason) override;

private:
    i32 mode_ = 2;      // +8
    f32 blend_ = 1.0f;  // +0xC: the take-out's blend into the aim (mode 0)
    bool hud_ = false;  // +0x10: the DRC's aim application shown
};

}  // namespace rabbids
