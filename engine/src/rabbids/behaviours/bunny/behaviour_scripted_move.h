#pragma once

#include "rabbids/behaviours/bunny/behaviour_move_and_play.h"

// Behaviour 0x23 of the zombies' table (constructor 0x100AD9F0, 0x330 bytes, vtable 0x103263A4;
// prio 3, channels 3, blocked 2; base the move-and-play, rabbids/behaviours/bunny/behaviour_move_and_play.h): a
// scripted phase's move (the brain's state 0xA): the puppet in the phase's stance, a path move to
// its destination at its speed, then its wait animation. Its fields: +0x320 the phase's index,
// +0x324 the stance, +0x328 the ragdoll. docs/gameplay/zombies.md 4.4.
namespace rabbids {

class zd_BehaviourScriptedMove final : public zd_BehaviourMoveAndPlay {
public:
    zd_BehaviourScriptedMove() : zd_BehaviourMoveAndPlay(0x23) {}

    // 0x100ADED0(command, speed category, animation, stance, ragdoll, sight, phase): the
    // move-and-play's (no sound item), the phase, the stance, the ragdoll
    void configure(const zd_EntityCommand& command, i32 speedCategory, i32 animation, i32 stance, bool ragdoll,
                   core::Vec3 sight, u32 phase);

    // 0x100ADA60
    void enter(bool resumed) override;

    // 0x100ADD30
    i32 update(f32 dt, bool abort) override;

    // 0x100ADC50: the move-and-play's exit, the channel 4 back (unless the phase cuts on a hit),
    // the steering's +0x1B4 cleared
    void exit(bool aborted) override;

private:
    u32 phaseIndex_ = 0;    // +0x320
    i32 stance_ = 0;        // +0x324
    bool ragdoll_ = false;  // +0x328
};

}  // namespace rabbids
