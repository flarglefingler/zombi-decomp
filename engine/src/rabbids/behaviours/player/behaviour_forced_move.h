#pragma once

#include "rabbids/behaviours/behaviour.h"

namespace rabbids {

// 0x1000DF30, vtable 0x1031A4F4: consume the event's per-frame command.
class zd_BehaviourForcedMove final : public zd_Behaviour {
public:
    i32 id() const override { return 0x19; }
    i32 update(f32 dt, bool abort) override;

    // 0x1000E750: an interruption completes this behaviour rather than
    // leaving a resumable forced move behind after the event stops.
    i32 stop(i32 reason) override { return reason == kAborted ? kDone : reason; }
};

// 0x1000DF50, vtable 0x1031A528: the controller's completed handback.
class zd_BehaviourForcedMoveEnd final : public zd_Behaviour {
public:
    i32 id() const override { return 0x1A; }
    i32 update(f32, bool) override { return kDone; }  // 0x1000E9D0
};

}  // namespace rabbids
