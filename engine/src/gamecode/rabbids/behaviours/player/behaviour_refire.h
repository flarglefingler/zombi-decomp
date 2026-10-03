#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x5F (vtable 0x1031A278, 8 bytes, made by 0x100EB560; prio 4, channels 0x41, blocked
// 0x40, as the shot's): the chambering of a manual-action gun (weapon types 2, the pump shotgun,
// 0x11 and 0x12, the bolt-action rifles) after a shot whose arms' action didn't reach its signal
// list 6013, which disarms it (the weapon's +0x4B9, HumanPuppetFPS::autoRefireSignals). The aim's
// update starts it while the weapon in use is armed with a round (0x100FA8F0), and the weapon
// controller instead of the shot (0x100F1A90). Its enter replays the arms' shot action and its
// weapon puppet's 1 Shoot from their chambering part (the actor's 0x100E19E0); its update ends with
// the arms' action, or at once when the weapon may chain into its next shot. docs/gameplay/
// firearms.md 3.5.
namespace rabbids {

class zd_BehaviourRefire final : public zd_Behaviour {
public:
    i32 id() const override { return 0x5F; }   // vt+0x20 (0x1000E220)
    void enter(bool resumed) override;         // 0x1025E4A0
    i32 update(f32 dt, bool abort) override;   // 0x1025E8A0
};

}  // namespace rabbids
