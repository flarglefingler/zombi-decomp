#pragma once

#include <memory>

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x43 (vtable 0x1031A55C, 0x14 bytes; prio 4, channels 0x31, blocked 0x32): the
// backpack's search, which the DRC manager's switch starts directly when it turns the inventory
// application on (0x102AC4F0). The weapon put away, the camera to its custom third person (mode 5
// on the actor's object), the puppet's BackPack_Search_Start (330), BackPack_Search (331) while the
// inventory is shown (0x102ABDD0), BackPack_Search_End (332) once it isn't, the camera back; the
// bag (the actor's puppet's backpack object, linked to its bone 0x9BD6CFAB) shown while a
// third-person puppet exists: the custom camera's third person makes the actor's puppet the third
// person's (docs/player.md, The swap). docs/gameplay/inventory.md 9.3.
namespace rabbids {

class PlayableActor;

class zd_BehaviourBackpack final : public zd_Behaviour {
public:
    i32 id() const override { return 0x43; }

    // 0x100F6CC0: the weapon lowered (0x100E5A40(1)); the bag's reference (+0xC) let go, its link
    // (+0x10) none, the state (+8) 0
    void enter(bool resumed) override;

    // 0x100FADD0 (docs/gameplay/inventory.md 9.3): failed without the DRC manager; aborted, the
    // manager's current application none when of group 1 (0x102AAB50), and 3 returned
    i32 update(f32 dt, bool abort) override;

    // 0x100F8E00: the bag hidden and unlinked; aborted, the manager's close (0x102ACC00); the
    // weapon raised (0x100E5870(1)); the camera's first person (0x101935F0(1)); not aborted, the
    // puppet looks along its object's sight (vt+0x108)
    void exit(bool aborted) override;

    // 0x10105E30: the DRC manager's start (0x102AC4F0) while it runs: in its closing states (3 and 4)
    // the search begins again (state 0)
    void restart() {
        if (state_ == 3 || state_ == 4) state_ = 0;
    }

private:
    i32 state_ = 0;            // +8

    // The bag hidden, unlinked and let go (0x100FADD0's state 3, 0x100F8E00)
    void bagRelease(PlayableActor& a);
    zd_OBJ* bag_ = nullptr;    // +0xC: the bag's reference
    i32 bagLink_ = -1;         // +0x10: its link to the third-person puppet's bone
};

// 0x102A9C40: the actor's table's 0x43 when it has a factory (the player's hasn't), else this class
std::unique_ptr<zd_Behaviour> zd_BehaviourBackpackMake();

}  // namespace rabbids
