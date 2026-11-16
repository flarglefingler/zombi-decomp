#pragma once

#include "Rabbids/behaviours/behaviour.h"

namespace rabbids {

// 0x1010C290, vtable 0x1031A3BC: released corpse decay, behaviour 3.
class BehaviourDecay final : public Behaviour {
public:
    i32 id() const override { return 3; }
    void enter(bool resumed) override;
    i32 update(f32 dt, bool abort) override;
    void exit(bool aborted) override;

private:
    f32 clock_ = 0; // +8
};

} // namespace rabbids
