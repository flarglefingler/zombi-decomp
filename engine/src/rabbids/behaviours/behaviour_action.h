#pragma once

#include "rabbids/behaviours/behaviour.h"

// The behaviours that play an action or a generic action on their actor's puppet (the gamecode's
// common base of the arms' 0x12, the hit behaviours 7 / 8 and others; its methods 0x1000E600,
// 0x1000E720, 0x1000EBC0, 0x1000EC20): what it asked for (+8 the action, +0xC the kit action it
// resolved to, +0x10 a generic action, +0x14 a sound, +0x18 / +0x19 PlayAction's b1 / b2), asked
// for again when it's entered (resumed), stopped when it exits. docs/player.md, Behaviours.
namespace rabbids {

class Puppet;

class zd_BehaviourAction : public zd_Behaviour {
public:
    // 0x1000E600: the action asked for before (or else the generic action) asked for again after
    // the puppet's current action is stopped (0x1025BFC0), then the sound (0x10274E90)
    void enter(bool resumed) override;

    // 0x1000E720: unless b2, the action stopped (0x1025BFC0, only when it's still the wanted one),
    // or else the generic action (0x1025BFE0)
    void exit(bool aborted) override;

protected:
    // 0x1000EBC0: an action played (0x1025BF60 -> the puppet's vt+0x128), the kit action kept
    void play(i32 action, bool b1, bool b2);

    // 0x1000EC20: a generic action played (0x1025BF90 -> the puppet's vt+0x140), the kit action kept
    void playGeneric(i32 generic, bool b1, bool b2);

    // The actor's puppet (+4 -> +0xBC; vt+0x94(0): itself for the player's first-person one)
    Puppet* puppet() const;

    i32 action_ = -1;     // +8
    i32 kitAction_ = -1;  // +0xC
    i32 generic_ = -1;    // +0x10
    i32 sound_ = -1;      // +0x14
    bool b1_ = false;     // +0x18
    bool b2_ = false;     // +0x19
};

}  // namespace rabbids
