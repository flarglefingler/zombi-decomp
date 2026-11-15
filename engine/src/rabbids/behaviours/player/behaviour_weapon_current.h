#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x26 (vtable 0x1031A8D0, 0x14 bytes; prio 3, channels 0x11, blocked 0x10): two item
// types (+0xC, +0x10) made the inventory's current type in turn, each with its weapon's HUD state
// refreshed when it's the weapon in hand's (0x100E5740); done once the switch is over. The actor's
// spawn starts it with the Browning and 0 when the inventory holds a Browning (0x100E2BD0:
// 0x100D85B0, 0x10105F60(1, 0)). docs/gameplay/inventory.md 4.3.
namespace rabbids {

class zd_BehaviourWeaponCurrent final : public zd_Behaviour {
public:
    // 0x100D85B0 (+8 1, the types −1), then 0x10105F60(first, second): +0xC, +0x10, +8 = second
    zd_BehaviourWeaponCurrent() = default;
    zd_BehaviourWeaponCurrent(i32 first, i32 second) : sound_(u8(second) != 0), types_{first, second} {}

    i32 id() const override { return 0x26; }
    void enter(bool resumed) override;        // 0x100F69E0
    i32 update(f32 dt, bool abort) override;  // 0x100FA8B0

private:
    bool sound_ = true;         // +8: (0x100E5740's last argument) the effects kit's sound 0x14
    i32 types_[2] = {-1, -1};   // +0xC, +0x10
};

}  // namespace rabbids
