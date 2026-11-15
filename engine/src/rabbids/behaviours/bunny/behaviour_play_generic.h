#pragma once

#include "rabbids/behaviours/bunny/behaviour_play_action.h"

// Behaviour 0x3E of the zombies' table (vtable 0x103241CC, 0x1C bytes, factory 0x10090EF0, also
// the default of 0x10092E90; prio 5, channels 0, blocked 2): the play-action base itself (enter
// 0x1000E600, update 0x1000E770, exit 0x1000E720) with a generic action, done once it has played.
// The grab-bite starts it on the zombie over the player it killed (docs/gameplay/zombies.md 4.4),
// the finishing blow's use for the zombie's own reaction (0x10099080, docs/gameplay/melee.md 6).
namespace rabbids {

class zd_BehaviourPlayGeneric final : public zd_BehaviourPlayAction {
public:
    i32 id() const override { return 0x3E; }  // 0x10091420

    // 0x10091DB0(generic, b1, b2, sound item)
    void configure(i32 generic, bool b1, bool b2, i32 soundItem) {
        generic_ = generic;
        b1_ = b1;
        b2_ = b2;
        soundItem_ = soundItem;
    }

    // (exit 0x1000E720: with b2, as the grab and the finishing blow set it, nothing)
};

}  // namespace rabbids
