#pragma once

#include "rabbids/behaviours/bunny/behaviour_play_action.h"

// Behaviour 0x24 of the zombies' table (vtable 0x10324234, 0x24 bytes; prio 2, channels 0, blocked
// 0xB7; base rabbids/behaviours/bunny/behaviour_play_action.h): an action played after a delay (+0x1C the time
// left, +0x20 started). The zombie's start starts it directly (BunnyActor vt+0x208, 0x10095C00:
// action 0x4C when the actor's +0x2EC is 1, else none, no delay), which blocks every other
// behaviour's channels until it ends. docs/gameplay/zombies.md 4.3.
namespace rabbids {

class zd_BehaviourDelayedAction final : public zd_BehaviourPlayAction {
public:
    i32 id() const override { return 0x24; }

    // 0x10091DE0: the action and the delay; started at once without one
    void configure(i32 action, f32 delay);

    // 0x10091710: the play (0x1000E600) with no action until started
    void enter(bool resumed) override;

    // 0x10091C10: the delay counted down; aborted 3; not started: the action played once the delay
    // is out (0x1000EBC0); started: the base's (0x1000E770)
    i32 update(f32 dt, bool abort) override;

private:
    f32 delay_ = 0;         // +0x1C
    bool started_ = false;  // +0x20
};

}  // namespace rabbids
