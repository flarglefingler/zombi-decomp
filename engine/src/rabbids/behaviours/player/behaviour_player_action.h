#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x23 (vtable 0x1031A89C, 0xC bytes; factory 0x1000E040; prio 5, channels 0x10,
// blocked 0x10): a scripted action on the player's puppet, which Exec_StartPlayerAction
// (0x1001BD30 -> 0x10022D20 -> 0x100242E0) starts with its m_ActionId at +8. The rebirth and
// first-survival wake events ask for action 500, the first-person get-up from the Safe House bed
// (docs/gameplay/flow/death.md 3).
namespace rabbids {

class zd_BehaviourPlayerAction final : public zd_Behaviour {
public:
    explicit zd_BehaviourPlayerAction(i32 action = 0) : action_(action) {}
    i32 id() const override { return 0x23; }      // 0x100ADA50
    void enter(bool resumed) override;            // 0x100F8170
    i32 update(f32 dt, bool abort) override;      // 0x10103090
    void exit(bool aborted) override;             // 0x100FA1C0 (stop: the base 0x1000E700)
    i32 action() const { return action_; }

private:
    i32 action_ = 0;  // +8
};

}  // namespace rabbids
