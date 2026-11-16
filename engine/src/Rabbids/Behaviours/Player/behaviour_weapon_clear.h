#pragma once

#include "Rabbids/Behaviours/Behaviour.h"

namespace rabbids {

// Behaviour 0x27, vtable 0x1031A904: remove weapon instances, then wait for the lowering action.
class BehaviourWeaponClear final : public Behaviour {
public:
    i32 id() const override { return 0x27; }
    void enter(bool resumed) override;        // 0x100F7F40
    i32 update(f32 dt, bool abort) override;  // 0x100FA8B0
};

}  // namespace rabbids
