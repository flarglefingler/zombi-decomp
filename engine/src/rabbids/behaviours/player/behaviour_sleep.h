#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"

namespace rabbids {
class InteractiveBed;

// Behaviour 0x4A (vtable 0x1031AAA4, 0x14 bytes; priority 3, channel 1), the sleep a bed's use
// starts (InteractiveBed's activation, 0x1017C9A0). It holds the bed's object's reference (+0xC),
// its time (+8) and whether the one-shot ran (+0x10). docs/gameplay/flow/saves.md 1.
class zd_BehaviourSleep final : public zd_Behaviour {
public:
    i32 id() const override { return 0x4A; }  // vt+0x20 (0x1000E430)

    // +0xC: the bed's object's reference (OBJ_ObjRefGet), which the activation writes
    void bedSet(zd_OBJRef* ref) { bed_ = ref; }

    // vt+0x10 (0x100F81A0): the HUD's displayFadeEvent(1), the player's controller's action set 3
    // (0x10196A90), the time and the one-shot cleared; the bed off (+0x338) and its cinematic's
    // object applied (0x1017CA40)
    void enter(bool resumed) override;

    // vt+0x14 (0x101030C0)
    i32 update(f32 dt, bool abort) override;

    // vt+0x18 (0x100FA230): the bed's cinematic's object off (0x1017CA60) and the bed on, the
    // controller's action set 0, the HUD's displayFadeEvent(0); done (1) when the one-shot ran,
    // else failed (2), whatever the reason. (Its vt+0x1C, 0x1019F8A0, is empty.)
    i32 stop(i32 reason) override;

private:
    // The bed: the reference resolved (SCR_ObjRefResolve) and its rabbids::InteractiveBed instance
    // (0x100F45A0); null for none
    InteractiveBed* bed() const;

    // 0x100F5150: once, with the bed: the refill (0x1001E290), the macro map's shelter, the
    // snapshot, the bed's resume state and the save request
    void oneShot();

    zd_OBJRef* bed_ = nullptr;  // +0xC
    f32 time_ = 0;              // +8
    bool done_ = false;         // +0x10
};
}  // namespace rabbids
