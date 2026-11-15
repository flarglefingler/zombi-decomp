#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x21 (vtable 0x1031A2E4, 8 bytes, made by the table's 0x1000DAA0 or the weapon
// controller's 0x100D8570; prio 5, channel 1, blocked 0x40): a continuous attack's release. The
// weapon controller starts it when the fire button is up during a continuous gun's shot
// (0x100F2A1C, once an automatic has fired two rounds of the burst); on channel 1 with a higher
// priority it aborts the shot, behaviour 0x20, whose stop leaves the arms' attack action playing
// while it runs (0x1025E690). Its enter (0x1000E6F0) ends the weapon's shot (the actor's
// 0x10256110: vt+0x158, event 9); its update (0x1000E980) is done once a reload could start (the
// actor's vt+0x1F0: the attack action over and the weapon ready) or the next shot could follow
// (vt+0x1F8); its stop is the base's (0x1000E700, its exit 0x1019F8A0: nothing). A press while it
// runs kills it and shoots (0x100F24AD). docs/gameplay/firearms.md 8.6.
namespace rabbids {

class zd_BehaviourShootRelease final : public zd_Behaviour {
public:
    i32 id() const override { return 0x21; }  // vt+0x20 (0x1000E240)
    void enter(bool resumed) override;        // 0x1000E6F0
    i32 update(f32 dt, bool abort) override;  // 0x1000E980
};

}  // namespace rabbids
