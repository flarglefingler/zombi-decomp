#pragma once

#include "rabbids/behaviour_play_action.h"

// Behaviour 0x3E of the zombies' table (vtable 0x103241CC, 0x1C bytes, made by 0x10092E90: the
// table's slot or this class; prio 5, channels 0, blocked 2; base rabbids/behaviour_play_action.h;
// zd_: the class's name isn't known): a generic action played once, the play-action base's own
// enter (0x1000E600) and update (0x1000E770), and its exit (0x1000E720). Its init is 0x10091DB0
// (generic, b1, b2, sound). The finishing blow's use plays the zombie's 0x1000003 with it
// (0x10099080, docs/gameplay/melee.md 6); other users (0x100A1550...) aren't mirrored here.
namespace rabbids {

class zd_BehaviourPlayGeneric final : public zd_BehaviourPlayAction {
public:
    i32 id() const override { return 0x3E; }  // 0x10091420
    // 0x10091DB0: the generic action (+0x10), PlayAction's flags (+0x18, +0x19) and a sound item
    // (+0x14)
    void configure(i32 generic, bool b1, bool b2, i32 soundItem) {
        generic_ = generic;
        b1_ = b1;
        b2_ = b2;
        soundItem_ = soundItem;
    }
    // 0x1000E720: unless b2, the action stopped (0x1025BFC0), or else the generic action
    // (0x1025BFE0)
    void exit(bool aborted) override;
};

}  // namespace rabbids
