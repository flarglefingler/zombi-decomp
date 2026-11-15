#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x50 of the zombies' table, the radar jammer's teleport (constructor 0x100A5DC0, 0x14
// bytes, vtable 0x103261EC, factory 0x10091170; prio 5, channels 0, blocked 6; the brain's state
// 0x1C starts it, 0x100B7DD0): her hit-teleport reaction (generic 0x8002F, 602), then she's gone:
// her body hidden and switched off, her look off, a ghost running off with its trail; every second
// a whisper from one of her teleport points; after m_JammerTimeBeforeReappearing plus a draw (4 to
// 11 s) she's back at a point at least 2 m from the player and off his view (any point when none
// is), facing him, with her look and a flash. While it runs the paf receiver skips her (no damage).
// docs/gameplay/zombie_types.md 8.2.
namespace rabbids {

class zd_BehaviourJammerTeleport final : public zd_Behaviour {
public:
    i32 id() const override { return 0x50; }

    // vt+0x34 (0x100A6780): the target (its object's reference, +0x10)
    void configure(zd_OBJRef* target) { target_ = target; }

    // 0x100A5EA0: the clocks −1, the puppet's action stopped (0x1025BFC0) and the hit-teleport
    // played (0x1025BF90(0x8002F, 0, 0)), the actor following its puppet (+0x1A4 = 2)
    void enter(bool resumed) override;

    // 0x100A5FE0: 3 aborted. Before she's gone (+0xC < 0): once the reaction's over (0x1025BEA0),
    // she goes; after (+0xC ≥ 0): both clocks run, past the reappearance's time she's back (done),
    // else each second a whisper
    i32 update(f32 dt, bool abort) override;

    // 0x100A5F00: the next reappearance's and re-attack's draws (+0xCC8, +0xCCC); her body shown and
    // switched on again, the ghost ended
    void exit(bool aborted) override;

private:
    // 0x100A5FE0's vanishing: her body hidden and off, her look off, the ghost made facing the
    // target (else along her sight), her disappearing voice (item 0x39)
    void vanish();

    // 0x100A5FE0's reappearance: the ghost ended, a teleport point drawn, she's placed there facing
    // the player, her look back, item 0x38 and the flash
    void reappear();

    f32 whisperClock_ = -1;     // +8: the whisper's second
    f32 goneClock_ = -1;        // +0xC: −1 before she's gone
    zd_OBJRef* target_ = nullptr;  // +0x10
};

}  // namespace rabbids
