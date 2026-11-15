#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x3C (vtable 0x1031ACEC, 8 bytes; prio 0, channels 0x81, blocked 0x80): the stamina's
// refill. The explore state starts it (resumable) every tick it may, which is whenever it isn't
// running and the run isn't (the run blocks channel 0x80); the run's start kills it.
// docs/player.md, Stamina and breathing.
namespace rabbids {

class zd_BehaviourStaminaRefill final : public zd_Behaviour {
public:
    i32 id() const override { return 0x3C; }
    i32 update(f32 dt, bool abort) override;  // 0x101040D0
};

}  // namespace rabbids
