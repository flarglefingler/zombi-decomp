#pragma once

#include "rabbids/behaviours/behaviour_action.h"

namespace rabbids {

// Vtable 0x103244E0; factory 0x10090E80 (zombie behaviour 0x15).
class zd_BehaviourFall : public zd_BehaviourAction {
public:
    zd_BehaviourFall() { action_ = 0x3A; }
    i32 id() const override { return 0x15; }
    void enter(bool resumed) override;
    i32 update(f32 dt, bool abort) override;
};

}  // namespace rabbids
