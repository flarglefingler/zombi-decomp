#pragma once

#include "rabbids/behaviours/behaviour.h"
#include "rabbids/sound/sound_kit_player.h"

// Behaviour 0x18 (vtable 0x1031A4C0, 0x20 bytes, constructor 0x1000CD80; prio 3, channels 3,
// blocked 2): the walk. The controller's walk state starts it (resumable); it commands the move and
// the turn every frame (0x100F5A50) until something displaces it (stand-still 0x1B once stopped,
// the run, an interaction), and plays the first move's foley and the crouched breath.
// docs/player.md, Movement and Behaviours.
namespace rabbids {

class zd_BehaviourWalk final : public zd_Behaviour {
public:
    i32 id() const override { return 0x18; }
    void enter(bool resumed) override;        // 0x100F7DF0
    i32 update(f32 dt, bool abort) override;  // 0x10100CC0
    void exit(bool aborted) override;         // 0x100F9930

private:
    f32 firstMoveTimer_ = -1;  // +8: −1 armed

    // +0xC: the crouched breath (voice 15). The constructor (0x1000CD80) makes it a tracked list
    // (one slot 0, item 0), so its instance is kept and stopped; an untracked one ({-1}, -1) would
    // play through SND_Play and never stop
    zd_SoundInstanceList breath_{{0}, 0};
};

}  // namespace rabbids
