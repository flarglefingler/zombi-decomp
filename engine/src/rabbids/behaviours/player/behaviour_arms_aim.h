#pragma once

#include "rabbids/behaviours/behaviour_action.h"

// Behaviour 0x13 (vtable 0x1031A458, 0x1C bytes, made by 0x100D84B0; prio 2, channels 0x40,
// blocked 0x40): the arms while aiming. The actor starts it every frame it may, before 0x12
// (playable_actor_behaviours.cpp); only the aim sets its channel 0x40 (0x100DC1F0), so it runs
// beside the aim behaviour, and the shot (0x20, prio 4) displaces it. Each update asks the puppet
// for 43 IronSight_Move while it moves on the ground, else 42 IronSight_Wait, unless the raise
// (47, 51, 62), the reload's return to the aim (93, 94) or a shot (40) is still playing or
// pending. The melee kit has no 42 / 43 (empty after the merge): with the bat the arms stay on
// 47's last frame. Its enter does nothing (0x1019F8A0); its exit is the action behaviours'
// (0x1000E720). docs/gameplay/firearms.md 3.4.
namespace rabbids {

class zd_BehaviourArmsAim final : public zd_BehaviourAction {
public:
    i32 id() const override { return 0x13; }
    void enter(bool resumed) override { (void)resumed; }  // 0x1019F8A0
    i32 update(f32 dt, bool abort) override;              // 0x1000E7D0
};

}  // namespace rabbids
