#pragma once

#include "rabbids/behaviours/behaviour.h"

// The aim's end, behaviour 0x33 (vtable 0x1031A9D4, made by 0x100EB660; prio 3, channels 0,
// blocked 0x50): started by the controller when the aim is no longer asked for, it displaces the
// aim (0x32, whose stop lowers the weapon) and is done at once (its update 0x1000E9D0 returns 1).
// docs/gameplay/melee.md 3.2.
namespace rabbids {

class zd_BehaviourAimEnd final : public zd_Behaviour {
public:
    i32 id() const override { return 0x33; }

    // 0x1000E9D0
    i32 update(f32, bool) override { return kDone; }
};

}  // namespace rabbids
