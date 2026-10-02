#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x45 CrouchIn (vtable 0x1031A694, 0x10 bytes, made by 0x100EB6A0; prio 5, channels
// 0x13, blocked 0x32): the crouch into a crouch area. The controller's crouch-in state starts it
// (resumable) once the actor is in the area's interaction. It asks the puppet to crouch, lowers the
// weapon, and walks the player to the area's point facing its crawl direction while the view
// pitches toward a point 3 m ahead; on arrival the puppet starts testing the headroom and
// Crouched (0x46) starts. After 1 s without arriving it gives up and stands. docs/player.md, Crouch.
namespace rabbids {

class CrouchArea;

class zd_BehaviourCrouchIn final : public zd_Behaviour {
public:
    i32 id() const override { return 0x45; }
    void enter(bool resumed) override;        // 0x100F70D0
    i32 update(f32 dt, bool abort) override;  // 0x100FDB70
    i32 stop(i32 reason) override;            // 0x100F93D0 (its exit does nothing)

private:
    CrouchArea* area_ = nullptr;  // +8
    f32 timer_ = 0;               // +0xC
};

}  // namespace rabbids
