// rabbids::PlayableActor's behaviours: the arms' behaviour started each frame (vt+0x48's end,
// 0x100DBC9A). (Their starts, 0x10253F60 direct and 0x10253DA0 resumable, are rabbids::Actor's; the
// resolution of the move command, vt+0x50 -> 0x102531D0 -> 0x1025B300, rabbids::Entity's.)
// docs/player.md, Behaviours.

#include "rabbids/behaviours/player/behaviour_arms.h"
#include "rabbids/behaviours/behaviour_table.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

void PlayableActor::armsStart() {
    // 0x100DB340's 0x100DBC9A..0x100DBD7A: out of deep water (FUN_10273F90(pup, 1.2): no water
    // here), unless 0x58 (the arms in deep water) runs, 0x13 (the arms' with channel 0x40, which
    // the mask leaves out) or else 0x12 when it may start; the handle released at once
    if (isRunning(0x58)) return;
    zd_BehaviourHandle h;
    if (canDo(0x13, false)) {
        startDirect(h, zd_BehaviourCreate(0x13));
    } else if (canDo(0x12, false)) {
        startDirect(h, std::make_unique<zd_BehaviourArms>());  // 0x100D8510
    }
}

}  // namespace rabbids
