#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x46 Crouched (vtable 0x1031A6C8, 0x14 bytes, made by 0x100F4550; prio 3, channels 1,
// blocked 0): crouched in a crouch area. CrouchIn's stop starts it (resumable). It keeps finding
// the area whose volume the player is in, and once the puppet's headroom test passes asks it to
// stand and ends; meanwhile the walk halves its move and the run is refused. Its exit raises the
// weapon. docs/player.md, Crouch.
namespace rabbids {

class CrouchArea;

class zd_BehaviourCrouched final : public zd_Behaviour {
public:
    i32 id() const override { return 0x46; }
    void keepWeaponLowered() { raise_ = false; }  // 0x100F64F0
    void enter(bool resumed) override;        // 0x100F7070
    i32 update(f32 dt, bool abort) override;  // 0x100FDAA0
    void exit(bool aborted) override;         // 0x100F92D0

private:
    // 0x101060B0: the actor's +0xC98, the crouch area (of the manager's type-2 templates) whose
    // zone with ID 0 holds the actor object's position, the nearest by its object's position
    void areaFind();

    i32 state_ = 0;               // +8
    CrouchArea* area_ = nullptr;  // +0xC
    bool raise_ = true;           // +0x10: raise the weapon on exit
};

}  // namespace rabbids
