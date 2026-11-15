#pragma once

#include "rabbids/behaviours/behaviour_action.h"

// Behaviour 0x22 (vtable 0x1031A354, 0x1C bytes, made by 0x100EB500; prio 3, channels 0x11,
// blocked 0x10): the reload. Its enter asks the actor for the reload (vt+0x1DC: the arms' 34 / 64 /
// 81 / 82 at the handling level's ratio, the weapon's state 0xE); its update ends when the actor's
// vt+0x1EC says so, tells the weapon in use to move the rounds while the arms' signal list 1010 is
// live, and cancels the reload when aborted; its stop starts the aim (mode 1: 93 ReloadToAim) when
// the aim is wanted at the end. Its exit is the action behaviours' (0x1000E720). docs/gameplay/
// firearms.md 6.3.
namespace rabbids {

class zd_BehaviourReload final : public zd_BehaviourAction {
public:
    i32 id() const override { return 0x22; }
    void enter(bool resumed) override;      // 0x1025E480
    i32 update(f32 dt, bool abort) override;  // 0x1025E830
    i32 stop(i32 reason) override;          // 0x1025E5F0
};

}  // namespace rabbids
