#pragma once

#include "rabbids/behaviours/behaviour.h"

// The behaviours that play an action or a generic action on the actor's puppet (0x1C bytes: +8
// the action, +0xC the kit action it played, +0x10 the generic action, +0x14 a sound item, +0x18 /
// +0x19 PlayAction's two flags; zd_: the class's name isn't known): the base of the zombies'
// generic action behaviours (rabbids/behaviours/bunny/behaviour_generic_action.h) and of the start's delayed action
// (rabbids/behaviours/bunny/behaviour_delayed_action.h). Its enter plays (0x1000E600) and its update ends once
// what it plays has ended (0x1000E770). docs/gameplay/zombies.md 4.3.
namespace rabbids {

class Puppet;

class zd_BehaviourPlayAction : public zd_Behaviour {
public:
    // 0x1000E600: an action (+8) after a StopAction of the puppet's (0x1025BFC0, vt+0x12C) and
    // played (0x1025BF60: vt+0x128 with the flags), its kit action kept (+0xC); else a generic action
    // (+0x10) the same way (0x1000EC20 -> 0x1025BF90: vt+0x140); then the sound item (+0x14) on the
    // puppet's own list (0x10274E90)
    void enter(bool resumed) override;

    // 0x1000E770: 3 when aborted; 1 once the generic action (without an action) or the action
    // (without a generic one) has ended (0x1025BEA0, 0x1025BE80); else 0
    i32 update(f32 dt, bool abort) override;

protected:
    Puppet* puppet() const;

    // 0x1000EBC0: the action set and played now, its kit action kept
    void actionPlay(i32 action, bool b1, bool b2);

    // 0x1025BEA0: the puppet's generic action `generic` is done (0x102734D0); true without a puppet
    bool genericEnded(i32 generic) const;

    // 0x1025BE80: the puppet's action `action` isn't playing (0x10273350); true without a puppet
    bool actionEnded(i32 action) const;

    i32 action_ = -1;      // +8
    i32 kitAction_ = -1;   // +0xC
    i32 generic_ = -1;     // +0x10
    i32 soundItem_ = -1;   // +0x14
    bool b1_ = false;      // +0x18
    bool b2_ = false;      // +0x19
};

}  // namespace rabbids
