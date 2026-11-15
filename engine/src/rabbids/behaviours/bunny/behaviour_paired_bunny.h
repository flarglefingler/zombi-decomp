#pragma once

#include "rabbids/behaviours/behaviour_paired_action.h"

// The zombies' paired action (behaviour 0x3D of their table: vtable 0x10324268, factory
// 0x10091270, also the default of 0x100A1920; prio 4, channels 0, blocked 0xB7): the zombie's side
// of a grab's phase, which places the zombie so that its reference bone meets the player's.
// docs/gameplay/zombies.md 4.4.
namespace rabbids {

class zd_BehaviourPairedBunny final : public zd_BehaviourPairedAction {
public:
    // (enter vt+0x10: 0x1019F8A0, nothing)
    // 0x10091A60
    i32 update(f32 dt, bool abort) override;

    // 0x10091790: the actor following itself again (+0x1A4 = 0), the puppet's update delegate
    // cleared (+0x220, +0x228); the generic action isn't stopped
    void exit(bool aborted) override;

private:
    // 0x10091EB0, the puppet's update delegate: the placement's matrix (its position, sight, up and
    // look) given to the puppet as a target block (0x100909D0, vt+0xD8)
    void place();
    static void placeThunk(void* self) { static_cast<zd_BehaviourPairedBunny*>(self)->place(); }
};

}  // namespace rabbids
