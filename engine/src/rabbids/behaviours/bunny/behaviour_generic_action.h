#pragma once

#include "rabbids/behaviours/bunny/behaviour_play_action.h"
#include "rabbids/entity/entity_command.h"

// The zombies' generic action behaviour (constructor 0x10263580, 0xF4 bytes; base rabbids/
// behaviours/bunny/behaviour_play_action.h): a generic action played with a move command submitted every frame,
// for a duration or until the generic action ends. One class under several vtables, one per table
// id: 0 (0x1034657C: the idle, the waits), 0x14 (0x103242D8: the detection reactions), 6
// (0x10324340), 0x51 (0x103242A4), 0x40 / 0x41 (0x103246C0 / 0x103246F4: the wolf trap's). Its
// fields: +0x1C the duration, +0x20 the time left, +0x24 the mode (4: the idle's generic 0x10000 by
// the puppet's speed category), +0x28 "until the generic action ends", +0x2C the command.
// docs/gameplay/zombies.md 4.3.
namespace rabbids {

class zd_BehaviourGenericAction : public zd_BehaviourPlayAction {
public:
    explicit zd_BehaviourGenericAction(i32 id) : id_(id) {}
    i32 id() const override { return id_; }

    // 0x10263860(generic, sound item, command, b1, b2, duration): no action (+8 = −1); the
    // command copied (0x10259F00, 0x10259C50)
    void configure(i32 generic, i32 soundItem, const zd_EntityCommand& command, bool b1, bool b2, f32 duration);

    // +0x24: 4 turns the generic action 0x10000 into the puppet's speed category's (0x10263630)
    void modeSet(i32 mode) { mode_ = mode; }

    // 0x10263630: the generic 0x10000 by the mode (4: the puppet's speed category, +0x944) into
    // 0x10000 / 0x10001 / 0x10002; the play (0x1000E600); not resumed: the time left = the duration,
    // +0x28 = (duration == 0) unless there's neither an action nor a generic one
    void enter(bool resumed) override;

    // 0x102636F0: the time counted down; aborted 3; with an action or a generic one, 1 once it has
    // ended; else the command submitted (0x1025B880) and 1 once the time is out (unless +0x28)
    i32 update(f32 dt, bool abort) override;

protected:
    i32 id_;
    f32 duration_ = 0;      // +0x1C
    f32 timer_ = 0;         // +0x20
    i32 mode_ = 4;          // +0x24
    bool untilEnd_ = true;  // +0x28
    zd_EntityCommand command_;  // +0x2C
};

}  // namespace rabbids
