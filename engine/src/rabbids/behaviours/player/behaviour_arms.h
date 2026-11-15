#pragma once

#include "rabbids/behaviours/behaviour_action.h"

// Behaviour 0x12 (vtable 0x1031A424, 0x1C bytes, made by 0x100D8510; prio 1, channels 0x11,
// blocked 0x10): the arms' locomotion action. The actor starts it every frame it may (vt+0x48);
// each update asks the puppet for 38 Weapon_Move while it moves on the ground, 39
// Weapon_Wait_WithBreathless otherwise, or 211 / 210 Crouch_Move / Crouch_Wait while Crouched runs
// in a crouch area. Any behaviour holding channel 0x10 with a higher priority (the run, the
// interactions, the aim) displaces it. Its enter and exit are the action behaviours' (0x1000E600,
// 0x1000E720). docs/player.md, Behaviours; docs/formats/animation.md 5.4.
namespace rabbids {

class zd_BehaviourArms final : public zd_BehaviourAction {
public:
    i32 id() const override { return 0x12; }
    i32 update(f32 dt, bool abort) override;     // 0x1000E8A0
};

}  // namespace rabbids
