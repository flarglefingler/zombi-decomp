#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x2D (vtable 0x1031A5F8, 8 bytes; prio 3, channels 0x13, blocked 0x92): the run. The
// controller's run state starts it (resumable) the tick after the run event; it sets the running
// gait and asks for the rush (generic 0x2002E: 44 Weapon_Rush_Begin, then 0x2002F: 53
// Weapon_Rush_Cycle), commands the move and the turn and drains the stamina, until the gait
// changes (2) or the stamina is low (1); its exit puts the walking gait back. docs/player.md,
// Movement and Behaviours.
namespace rabbids {

class zd_BehaviourRun final : public zd_Behaviour {
public:
    i32 id() const override { return 0x2D; }
    void enter(bool resumed) override;        // 0x100F7FD0
    i32 update(f32 dt, bool abort) override;  // 0x101027A0
    void exit(bool aborted) override;         // 0x100F9F30
};

}  // namespace rabbids
