#pragma once

#include "rabbids/behaviours/bunny/behaviour_path_move.h"

// Behaviour 0x17 of the zombies' table (constructor 0x100AA410, 0x320 bytes, vtable 0x103262C0;
// prio 2, channels 0x13, blocked 0x12; base the path move, rabbids/behaviours/bunny/behaviour_path_move.h; zd_: the
// class's name isn't known): a path move to the command's target, then a generic action played
// there (+0x304), facing a given sight (+0x310: the puppet's pending sight, +0xD4) or the command's
// own orientations; a sound item (+0x30C) at the start. Its phase (+0x300): 1 moving, 2 arrived,
// 3 playing. The brain's back-off takes it for its random reposition (docs/gameplay/zombies.md 4.4),
// and the scripted phases' move is one (rabbids/behaviours/bunny/behaviour_scripted_move.h).
namespace rabbids {

class zd_BehaviourMoveAndPlay : public zd_BehaviourPathMove {
public:
    explicit zd_BehaviourMoveAndPlay(i32 id = 0x17) : zd_BehaviourPathMove(id) {}

    // 0x100AA870(command, speed category, generic, sound item, sight): the path move's (run when
    // the category isn't 0), the generic action, the sound item, the sight
    void configure(const zd_EntityCommand& command, i32 speedCategory, i32 generic, i32 soundItem, core::Vec3 sight);

    // 0x100AA610: the path move's enter (0x100A77E0), phase 1, the sound item (0x10274E90)
    void enter(bool resumed) override;

    // 0x100AA6B0
    i32 update(f32 dt, bool abort) override;

    // 0x100AA670: the path move's exit; the generic action stopped (0x1025BFE0) when it was playing,
    // unless kept (+0x31C)
    void exit(bool aborted) override;

    i32 phase() const { return phase_; }

protected:
    // 0x100AA4D0: the sight held: without one (+0x310 zero) a command with the given one's
    // orientations submitted, else the puppet's pending sight (+0xD4)
    void face();

    i32 phase_ = 0;             // +0x300
    i32 generic_ = -1;          // +0x304
    i32 kitAction_ = -1;        // +0x308
    i32 soundItem_ = -1;        // +0x30C
    core::Vec3 sight_;          // +0x310
    bool keepGeneric_ = false;  // +0x31C
};

}  // namespace rabbids
