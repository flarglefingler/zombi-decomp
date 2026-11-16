// rabbids::PlayableActor's behaviours: the arms' behaviour started each frame (vt+0x48's end,
// 0x100DBC9A). (Their starts, 0x10253F60 direct and 0x10253DA0 resumable, are rabbids::Actor's; the
// resolution of the move command, vt+0x50 -> 0x102531D0 -> 0x1025B300, rabbids::Entity's.)
// docs/player.md, Behaviours.

#include "Rabbids/Behaviours/Player/behaviour_arms.h"
#include "Rabbids/Behaviours/behaviour_table.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

void PlayableActor::armsStart() {
    // 0x100DB340's 0x100DBC90..0x100DBD7A: the actor's puppet of kind 0 (+0xBC vt+0x94(0)) deeper
    // than 1.2 m (0x10273F90): the arms in deep water, 0x58, when it may start (CanDo(0x58, 0);
    // the table's factory, 0x1025D300, else the class made in place, vtable 0x1031A730;
    // docs/gameplay/water.md 4); else, unless 0x58 runs, 0x13 (the arms' with channel 0x40, which
    // the mask leaves out) or else 0x12 when it may start; the handle released at once
    BehaviourHandle h;
    const Puppet* main = puppet() ? puppet()->puppetOfKind(0) : nullptr;
    if (main && main->waterDepthOver(1.2f)) {
        if (canDo(0x58, false)) startDirect(h, behaviourCreate(0x58));
        return;
    }

    if (isRunning(0x58)) return;
    if (canDo(0x13, false)) {
        startDirect(h, behaviourCreate(0x13));
    } else if (canDo(0x12, false)) {
        startDirect(h, std::make_unique<BehaviourArms>());  // 0x100D8510
    }
}

}  // namespace rabbids
