#pragma once

#include "rabbids/behaviour.h"

// Behaviour 0x12 (vtable 0x1031A424, 0x1C bytes, made by 0x100D8510; prio 1, channels 0x11,
// blocked 0x10): the arms' locomotion action. The actor starts it every frame it may (vt+0x48);
// each update asks the puppet for 38 Weapon_Move while it moves on the ground, 39
// Weapon_Wait_WithBreathless otherwise, or 211 / 210 Crouch_Move / Crouch_Wait while Crouched runs
// in a crouch area. Any behaviour holding channel 0x10 with a higher priority (the run, the
// interactions) displaces it. docs/player.md, Behaviours; docs/formats/animation.md 5.4.
namespace rabbids {

class zd_BehaviourArms final : public zd_Behaviour {
public:
    i32 id() const override { return 0x12; }
    void enter(bool resumed) override;           // 0x1000E600
    i32 update(f32 dt, bool abort) override;     // 0x1000E8A0
    void exit(bool aborted) override;            // 0x1000E720

private:
    void play(i32 action, bool b1, bool b2);     // 0x1000EBC0

    i32 action_ = -1;      // +8: the action it asked for
    i32 kitAction_ = -1;   // +0xC
    i32 generic_ = -1;     // +0x10: a generic action to ask for again (none for the player's)
    i32 sound_ = -1;       // +0x14: a sound to play again (none)
    bool b1_ = false;      // +0x18
    bool b2_ = false;      // +0x19
};

}  // namespace rabbids
