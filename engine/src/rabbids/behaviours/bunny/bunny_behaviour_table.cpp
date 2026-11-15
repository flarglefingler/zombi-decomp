#include "rabbids/behaviours/bunny/behaviour_chase.h"
#include "rabbids/behaviours/bunny/behaviour_fall.h"
#include "rabbids/behaviours/behaviour_hit_landing.h"
#include "rabbids/behaviours/bunny/behaviour_burn.h"
#include "rabbids/behaviours/behaviour_decay.h"
#include "rabbids/behaviours/behaviour_hit_surface.h"
#include "rabbids/behaviours/behaviour_death.h"
#include "rabbids/behaviours/bunny/behaviour_delayed_action.h"
#include "rabbids/behaviours/bunny/behaviour_finish_him_freeze.h"
#include "rabbids/behaviours/bunny/behaviour_generic_action.h"
#include "rabbids/behaviours/bunny/behaviour_environment_grab.h"
#include "rabbids/behaviours/bunny/behaviour_grab.h"
#include "rabbids/behaviours/bunny/behaviour_hit_explosion.h"
#include "rabbids/behaviours/bunny/behaviour_hit_reaction_down.h"
#include "rabbids/behaviours/bunny/behaviour_hit_reaction_ragdoll.h"
#include "rabbids/behaviours/bunny/behaviour_move_and_play.h"
#include "rabbids/behaviours/bunny/behaviour_paired_bunny.h"
#include "rabbids/behaviours/bunny/behaviour_path_move.h"
#include "rabbids/behaviours/bunny/behaviour_play_generic.h"
#include "rabbids/behaviours/bunny/behaviour_prepare_attack.h"
#include "rabbids/behaviours/bunny/behaviour_punch.h"
#include "rabbids/behaviours/bunny/behaviour_scream.h"
#include "rabbids/behaviours/bunny/behaviour_scripted_move.h"
#include "rabbids/behaviours/bunny/behaviour_spit.h"
#include "rabbids/behaviours/bunny/behaviour_teleport.h"
#include "rabbids/behaviours/behaviour_table.h"
#include "rabbids/behaviours/bunny/behaviour_wait_upright.h"

// The zombies' behaviour table (DAT_10366930, filled by 0x10090620: 0x60 slots, 42 registered).
// The factories of the behaviours that aren't mirrored are null: a start of one is dropped.
// docs/gameplay/zombies.md 4.3.
namespace rabbids {

namespace {
template <typename T>
std::unique_ptr<zd_Behaviour> make() {
    return std::make_unique<T>();
}

template <i32 Id>
std::unique_ptr<zd_Behaviour> prepare() {
    return std::make_unique<zd_BehaviourPrepareAttack>(Id);
}

template <i32 Id>
std::unique_ptr<zd_Behaviour> generic() {
    return std::make_unique<zd_BehaviourGenericAction>(Id);
}
}  // namespace

const zd_BehaviourTable& zd_BunnyBehaviourTable() {
    static const zd_BehaviourTable t = [] {
        zd_BehaviourTable table(0x60);

        // 0x1025D380(id, factory, prio, channels, blocked), in 0x10090620's order
        table.add(0x00, &generic<0x00>, 2, 0xB7, 0xB7);  // the idle, the waits (0x10090ED0)
        table.add(0x14, &generic<0x14>, 2, 0x15, 0x10);  // the detection reactions (0x10090F90)
        table.add(0x31, &make<zd_BehaviourWaitUpright>, 2, 0x15, 0x10);  // the not-upright wait (0x10090FC0)
        table.add(0x06, &generic<0x06>, 1, 0x15, 0x10);
        table.add(0x01, nullptr, 5, 0x01, 0xB7);
        table.add(0x02, &make<zd_BehaviourDeath>, 5, 0x01, 0x01);  // the death (0x1000D9D0)
        table.add(0x03, &make<zd_BehaviourDecay>, 6, 0xBF, 0xBF);  // the decay
        table.add(0x07, &make<zd_BehaviourHitReaction>, 5, 0x06, 0x06);         // the hit reaction (0x10090CC0)
        table.add(0x08, &make<zd_BehaviourHitReactionDown>, 5, 0x00, 0x00);     // dead or down (0x10090DD0)
        table.add(0x09, &make<zd_BehaviourHitReactionRagdoll>, 5, 0x06, 0x06);  // into the ragdoll (0x10090DA0)
        table.add(0x0A, &make<zd_BehaviourBurn>, 5, 0x00, 0x00);
        table.add(0x0B, &make<zd_BehaviourBurnDeath>, 5, 0x06, 0x06);
        table.add(0x0C, nullptr, 5, 0x02, 0x02);
        table.add(0x0D, &make<zd_BehaviourHitSurface>, 5, 0x06, 0x06);  // a surface's damage
        table.add(0x0E, &make<zd_BehaviourHitLanding>, 5, 0x06, 0x06);
        table.add(0x0F, &make<zd_BehaviourHitExplosion>, 5, 0x06, 0x06);  // an explosion's hit (0x10090D70)
        table.add(0x15, &make<zd_BehaviourFall>, 4, 0x12, 0x12);
        table.add(0x51, &generic<0x51>, 6, 0x16, 0x10);
        table.add(0x04, nullptr, 2, 0x03, 0x03);
        table.add(0x05, nullptr, 3, 0x08, 0x08);
        table.add(0x23, &make<zd_BehaviourScriptedMove>, 3, 0x03, 0x02);  // a scripted phase's move

        table.add(0x11, &make<zd_BehaviourPathMove>, 2, 0x03, 0x02);      // the path move
        table.add(0x17, &make<zd_BehaviourMoveAndPlay>, 2, 0x13, 0x12);   // a move, then a generic action
        table.add(0x1D, &make<zd_BehaviourChase>, 3, 0x0B, 0x0B);         // the chase
        table.add(0x1F, nullptr, 3, 0x13, 0x13);
        table.add(0x24, &make<zd_BehaviourDelayedAction>, 2, 0x00, 0xB7);  // the start's
        table.add(0x39, &make<zd_BehaviourGrab>, 4, 0x00, 0xB7);  // the grab-bite (0x10091110)
        table.add(0x52, &make<zd_BehaviourCrouchGrab>, 4, 0x00, 0xB7);
        table.add(0x5C, &make<zd_BehaviourLadderGrab>, 4, 0x00, 0xB4);
        table.add(0x3B, &prepare<0x3B>, 3, 0x13, 0x12);  // the prepare grab (0x10091330)
        table.add(0x3D, &make<zd_BehaviourPairedBunny>, 4, 0x00, 0xB7);  // the paired action (0x10091270)
        table.add(0x3E, &make<zd_BehaviourPlayGeneric>, 5, 0x00, 0x02);  // a generic action once (0x10090EF0)
        table.add(0x10, nullptr, 5, 0x06, 0x06);  // the wolf trap
        table.add(0x41, &generic<0x41>, 5, 0xB7, 0xB7);
        table.add(0x40, &generic<0x40>, 5, 0xB7, 0xB7);
        table.add(0x4D, &prepare<0x4D>, 3, 0x13, 0x12);  // the prepare punch (0x100913A0)
        table.add(0x4E, &make<zd_BehaviourPunch>, 3, 0x13, 0x13);  // the punch (0x100912A0)
        table.add(0x50, &make<zd_BehaviourJammerTeleport>, 5, 0x00, 0x06);  // the jammer's teleport (0x10091170)
        table.add(0x5A, &make<zd_BehaviourScream>, 5, 0x00, 0x02);  // the screamer's scream (0x100911B0)
        table.add(0x55, &make<zd_BehaviourSpit>, 4, 0x00, 0xB7);  // the spitter's spit (0x100911D0)
        table.add(0x59, &make<zd_BehaviourFinishHimFreeze>, 5, 0x12, 0x12);  // the finishing blow's freeze (0x100910F0)
        table.add(0x5D, nullptr, 4, 0x00, 0xB7);

        return table;
    }();

    return t;
}

}  // namespace rabbids
