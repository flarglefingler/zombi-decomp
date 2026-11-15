#pragma once

#include <memory>

#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x47 (vtable 0x1031AA3C, 0x24 bytes, factory 0x1000E020 in 0x1000CF80's table: prio 4,
// channels 0x31, blocked 0x32): the scanner, which the controller starts while the scanner's key
// (action 24, C) is held (0x100F33D9..0x100F3507, 0x100EB7D0). The weapon put away, the pad raised
// (350 Scanner_TakeOut, 351 Scanner_Loop, the turns 354..357) with the DRC manager's scanner open
// (0x102ACAF0) while the key stays held; its release lowers it (352's wait, 0.3 s) and the exit
// closes the scanner (0x102ACDC0). docs/gameplay/scanner.md 3.
namespace rabbids {

class PlayableActor;

class zd_BehaviourScanner final : public zd_Behaviour {
public:
    i32 id() const override { return 0x47; }  // vt+0x20 (0x1000E420)

    // vt+0x10 (0x100F8050)
    void enter(bool resumed) override;

    // vt+0x14 (0x10102830)
    i32 update(f32 dt, bool abort) override;

    // vt+0x1C (0x100F9FB0)
    void exit(bool aborted) override;

    // 0x100E2350: the scanner's key held: (action 1 held with the players list's +0x106F: [I] the flag
    // clear, no exit) the puppet on the ground (the actor's vt+0xCC), the game manager's stick
    // (0x10288D60: [I] true), and action 24 held in the controller's set 0 (its mask's 0x1000000)
    static bool keyHeld(const PlayableActor& a);

private:
    // The scanner's model taken off the third-person puppet's bone (0x102722D0 on the puppet of +0x10,
    // when it's still there) and hidden (vt+0x74(0))
    void modelUnlink();

    i32 state_ = 0;               // +8: 0 waiting for the weapon down, 1 raised, 2 released, 3 lowered
    i32 link_ = -1;               // +0xC: the scanner model's link to the third-person puppet's bone
    zd_OBJRef* linked_ = nullptr; // +0x10: that model's reference
    core::Vec3 aim_;              // +0x14: the scanner's sight (the application's +0x1FC, 0x101D7F00)
    f32 timer_ = 0;               // +0x20
};

// 0x100EB7D0: the actor's table's 0x47 when it has a factory, else this class
std::unique_ptr<zd_Behaviour> zd_BehaviourScannerMake();

}  // namespace rabbids
