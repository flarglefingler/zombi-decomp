#pragma once

#include "rabbids/behaviours/behaviour.h"

namespace rabbids {
class InteractiveBed;

// Behaviour 0x4A, scheduled by InteractiveBed (0x1017C9A0). The sleep timer and
// one-shot refill/save are 0x101030C0 and 0x100F5150.
class zd_BehaviourSleep final : public zd_Behaviour {
public:
    explicit zd_BehaviourSleep(InteractiveBed* bed = nullptr) : bed_(bed) {}
    i32 id() const override { return 0x4A; }
    void enter(bool) override { time_ = 0; saved_ = false; }
    i32 update(f32 dt, bool abort) override;

private:
    InteractiveBed* bed_ = nullptr;
    f32 time_ = 0;
    bool saved_ = false;
};
}  // namespace rabbids
