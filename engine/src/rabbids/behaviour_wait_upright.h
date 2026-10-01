#pragma once

#include "rabbids/behaviour_generic_action.h"

// Behaviour 0x31 of the zombies' table, the wait until upright (the generic action class with its
// own enter: vtable 0x1032430C, factory 0x10090FC0; prio 2, channels 0x15, blocked 0x10): the brain's
// state 0x10 starts it with the generic 0x10000, which its enter turns into the puppet's get-up
// generic (0x100CEF30) before the generic action's enter. docs/gameplay/zombies.md 4.4.
namespace rabbids {

class zd_BehaviourWaitUpright final : public zd_BehaviourGenericAction {
public:
    zd_BehaviourWaitUpright() : zd_BehaviourGenericAction(0x31) {}
    // 0x10263520: the generic 0x10000 replaced by 0x100CEF30's (0 standing up, 1 from a crawl, with the
    // lying puppet's category set by the way it lies), then the generic action's enter
    // (0x10263630), then the puppet's +0x283 cleared and its category 2 (vt+0x120)
    void enter(bool resumed) override;
};

}  // namespace rabbids
