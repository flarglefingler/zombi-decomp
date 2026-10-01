#pragma once

#include "rabbids/behaviour_generic_action.h"

// The zombie's wait until upright, behaviour 0x31 (the generic action class under vtable
// 0x1032430C: the zombie's table's factory 0x10090FC0, constructor 0x10263580; enter 0x10263520,
// update 0x102636F0): the brain's not-upright state starts it with the generic 0x10000 (0x100B6E10),
// which its enter turns into the get-up of the lying pose the body's ragdoll gives (0x100CEF30: the
// lying category, generic 0, or 1 crawling), then the body laid down (category 2) with its ragdoll
// flags cleared. The get-up actions' list 1007 signals stand it up; it ends with the action.
// docs/gameplay/zombies.md 4.4; docs/gameplay/melee.md 5.3.
namespace rabbids {

class zd_BehaviourNotUpright final : public zd_BehaviourGenericAction {
public:
    zd_BehaviourNotUpright() : zd_BehaviourGenericAction(0x31) {}
    // 0x10263520
    void enter(bool resumed) override;
};

}  // namespace rabbids
