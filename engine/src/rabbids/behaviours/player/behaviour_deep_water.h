#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x58 (vtable 0x1031A730, 0x18 bytes, factory 0x1000E1C0; prio 2, channels 0x11, blocked
// 0x10): the arms in deep water. The actor's update starts it in place of the arms' behaviours
// while its puppet is deeper than 1.2 m (0x100DB340 at 0x100DBCAD); it puts the weapon away, takes
// the backpack out and holds it over the head (the first-person puppet's Backpack_Lift actions,
// 120 to 123, the bag linked to its bone RightProp1) until the water is no deeper than 1.08 m.
// While it runs the puppet is in deep water (+0x28D), which the weapon's, the run's, the
// interactions' and the applications' tests read. docs/gameplay/water.md 4.
namespace rabbids {

class Puppet;

class zd_BehaviourDeepWater final : public zd_Behaviour {
public:
    i32 id() const override { return 0x58; }

    // 0x100F8AF0: the actor's puppet of kind 0 (vt+0xA8(0)) kept (+0x14) and in deep water
    // (0x102722B0); the weapon lowered at 1.5 times (0x100E5A40(1.5)); the bag's reference (+0xC)
    // let go, its link (+0x10) none, the state (+8) 0
    void enter(bool resumed) override;

    // 0x10105900: 0 running, 1 done, 3 aborted
    i32 update(f32 dt, bool abort) override;

    // 0x100FA660: with the puppet, the bag (while its reference holds) hidden, unlinked (0x102722D0)
    // and let go, the puppet out of deep water (0x102722C0); the weapon raised (0x100E5870(1))
    void exit(bool aborted) override;

private:
    i32 state_ = 0;            // +8
    zd_OBJRef* bag_ = nullptr; // +0xC: the bag's reference
    i32 bagLink_ = -1;         // +0x10: its link to the puppet's bone
    Puppet* puppet_ = nullptr; // +0x14
};

}  // namespace rabbids
