#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x1B (vtable 0x1031A590, 8 bytes; prio 3, channels 1, blocked 2): stand still. The
// controller's stopped idle state (0xE) starts it on entry (resumable, without CanDo); it commands
// the actor to stay where it is and ends once there (which displaces the walk that was still
// running). docs/player.md, Behaviours.
namespace rabbids {

class zd_BehaviourStandStill final : public zd_Behaviour {
public:
    i32 id() const override { return 0x1B; }
    i32 update(f32 dt, bool abort) override;  // 0x10104110
};

}  // namespace rabbids
