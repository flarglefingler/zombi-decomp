#pragma once

#include "rabbids/behaviours/bunny/behaviour_generic_action.h"

// Behaviour 0x31 of the zombies' table, the wait until upright (the generic action class with its
// own enter: vtable 0x1032430C, factory 0x10090FC0, constructor 0x10263580; prio 2, channels 0x15,
// blocked 0x10): the brain's state 0x10 starts it with the generic 0x10000 (0x100B6E10), which its
// enter turns into the get-up of the lying pose the body's ragdoll gives (0x100CEF30: the lying
// category, generic 0, or 1 crawling), before the generic action's enter; then the body laid down
// (category 2) with its ragdoll flags cleared. The get-up actions' list 1007 signals stand it up;
// it ends with the action. docs/gameplay/zombies.md 4.4; docs/gameplay/melee.md 5.3.
namespace rabbids {

class zd_BehaviourWaitUpright final : public zd_BehaviourGenericAction {
public:
    zd_BehaviourWaitUpright() : zd_BehaviourGenericAction(0x31) {}

    // 0x10263520
    void enter(bool resumed) override;
};

}  // namespace rabbids
