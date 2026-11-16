#pragma once

#include "Rabbids/Behaviours/Behaviour.h"

// Behaviour 0x48 (vtable 0x1031A96C, 0xC bytes; prio 3, channels 0x11, blocked 0x10): what
// RaiseWeapon(true) starts (0x100E5870), holding the arms' channel while 30 Weapon_TakeOut plays.
// It ignores abort, so a run asked for meanwhile waits (and gets its command from it). With the
// aim held while the take-out plays it ends and its stop starts the aim (0x32, as the weapon
// switch's does: OT-1224). docs/player.md, Interactions.
namespace Rabbids {

class BehaviourAfterRaise final : public Behaviour {
public:
    i32 id() const override { return 0x48; }
    void enter(bool resumed) override { aimed_ = false; }  // 0x100F6D20
    i32 update(f32 dt, bool abort) override;               // 0x100FB390
    i32 stop(i32 reason) override;                         // 0x100F8F40 (no exit)

private:
    bool aimed_ = false;  // +8
};

}  // namespace Rabbids
