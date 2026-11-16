#include "Rabbids/Behaviours/Behaviour.h"

#include <array>

#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Behaviours/Player/PlayerMovement.h"
#include "Rabbids/Behaviours/Player/PlayerShooting.h"
#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Behaviours/DeathBehaviours.h"
#include "Rabbids/Behaviours/Player/PlayerFinishHim.h"
#include "Rabbids/Behaviours/Player/PlayerHit.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/Behaviours/Player/PlayerPaired.h"
#include "Rabbids/Behaviours/Zombies/behaviour_chase.h"
#include "Rabbids/Behaviours/Zombies/behaviour_fall.h"
#include "Rabbids/Behaviours/HitBehaviours.h"
#include "Rabbids/Behaviours/Zombies/behaviour_burn.h"
#include "Rabbids/Behaviours/Zombies/behaviour_delayed_action.h"
#include "Rabbids/Behaviours/Zombies/behaviour_finish_him_freeze.h"
#include "Rabbids/Behaviours/Zombies/behaviour_generic_action.h"
#include "Rabbids/Behaviours/Zombies/behaviour_environment_grab.h"
#include "Rabbids/Behaviours/Zombies/behaviour_grab.h"
#include "Rabbids/Behaviours/Zombies/behaviour_hit_explosion.h"
#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction_down.h"
#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction_ragdoll.h"
#include "Rabbids/Behaviours/Zombies/behaviour_move_and_play.h"
#include "Rabbids/Behaviours/Zombies/behaviour_paired_bunny.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Behaviours/Zombies/behaviour_play_generic.h"
#include "Rabbids/Behaviours/Zombies/behaviour_prepare_attack.h"
#include "Rabbids/Behaviours/Zombies/behaviour_punch.h"
#include "Rabbids/Behaviours/Zombies/behaviour_scream.h"
#include "Rabbids/Behaviours/Zombies/behaviour_scripted_move.h"
#include "Rabbids/Behaviours/Zombies/behaviour_spit.h"
#include "Rabbids/Behaviours/Zombies/behaviour_teleport.h"
#include "Rabbids/Behaviours/Zombies/behaviour_wait_upright.h"

// The behaviours' slot tables: what each actor kind may start. A behaviour is made from a slot of its actor's table (an
// id, a factory, a priority, the channels it uses and the channels it blocks); `BehaviourManager` (BehaviourManager.h)
// schedules by them. Two tables are filled here, both from the DLL's own registration functions: the player's
// (0x1000CF80: 53 slots) and the zombies' (0x10090620: 42 slots). The factories of the behaviours that are not mirrored
// are null: a start of one is dropped. The table's rows are [V] the DLL's values; the first column is the id as
// `BehaviourId` (Behaviour.h) names it. docs/player.md and docs/gameplay/zombies.md 4.3 say what each slot is.
//
// Was: BehaviourTable.cpp (the table class and the player's table) and ZombieBehaviourTable.cpp (the zombies' table,
// which was in behaviours/bunny).

namespace Rabbids {

namespace {

template <typename T>
std::unique_ptr<Behaviour> make() {
    return std::make_unique<T>();
}

// The size of both tables (0x60 slots: the ids run to 0x5F)
constexpr size_t kSlotCount = 0x60;

// One row of the player's table
struct Entry {
    i32 id;
    i32 priority;
    u32 channels;
    u32 blocked;
    std::unique_ptr<Behaviour> (*factory)();
};

// 0x1000CF80's 53 registrations (0x1025D380(id, factory, prio, channels, blocked)). The factories
// of the behaviours that aren't mirrored are null: a start of one is dropped.
// Columns:  id, priority, channels, blocked channels, factory
constexpr Entry kEntries[] = {
    {0x01, 5, 0x01, 0xB7, nullptr},  // not mirrored here
    {kBehaviourDeath, 5, 0x01, 0x01, &make<BehaviourDeath>},  // 2: the death (0x1000D9D0)
    {0x03, 6, 0xBF, 0xBF, nullptr},  // not mirrored here
    {kBehaviourPlayerHitThird, 5, 0x14, 0x14, &make<BehaviourPlayerHitThird>},  // 7: the hit, third person (0x1000D890)
    {kBehaviourPlayerHit, 5, 0x04, 0x04, &make<BehaviourPlayerHit>},  // 8: the hit, first person (0x1000DB70)
    {0x10, 5, 0x00, 0x02, nullptr},  // not mirrored here
    {0x11, 2, 0x03, 0x03, nullptr},  // not mirrored here
    {kBehaviourArms, 1, 0x11, 0x10, &make<BehaviourArms>},  // the arms' locomotion action
    {kBehaviourArmsAim, 2, 0x40, 0x40, &make<BehaviourArmsAim>},  // the arms while aiming (0x100D84B0)
    {kBehaviourWalk, 3, 0x03, 0x02, &make<BehaviourWalk>},
    {kBehaviourForcedMove, 5, 0x03, 0x02, &make<BehaviourForcedMove>},
    {kBehaviourForcedMoveEnd, 5, 0x02, 0x02, &make<BehaviourForcedMoveEnd>},
    {kBehaviourStandStill, 3, 0x01, 0x02, &make<BehaviourStandStill>},
    {0x1C, 3, 0x01, 0x10, nullptr},  // not mirrored here
    {kBehaviourShoot, 4, 0x41, 0x40, &make<BehaviourShoot>},  // the shot (0x100EB5A0)
    {kBehaviourShootRelease, 5, 0x01, 0x40,
     &make<BehaviourShootRelease>},  // a continuous attack's release (0x1000DAA0)
    {kBehaviourReload, 3, 0x11, 0x10, &make<BehaviourReload>},  // the reload (0x100EB500)
    {kBehaviourPlayerAction, 5, 0x10, 0x10,
     &make<BehaviourPlayerAction>},  // a scripted action (0x1000E040, Exec_StartPlayerAction)
    {kBehaviourWeaponSwitch, 4, 0x11, 0x10, &make<BehaviourWeaponSwitch>},  // the weapon switch (0x1000E120)
    {kBehaviourWeaponCurrent, 3, 0x11, 0x10, &make<BehaviourWeaponCurrent>},
    {kBehaviourWeaponClear, 3, 0x11, 0x10, &make<BehaviourWeaponClear>},
    {kBehaviourFatalFall, 5, 0x11, 0x12, &make<BehaviourFatalFall>},  // 0x1000CD00
    {0x2A, 5, 0x01, 0x00, nullptr},  // not mirrored here
    {kBehaviourPush, 4, 0x11, 0x90, &make<BehaviourPush>},  // 0x2B: the push (0x100EB6F0)
    {kBehaviourRun, 3, 0x13, 0x92, &make<BehaviourRun>},
    {0x2E, 3, 0x00, 0x10, nullptr},  // not mirrored here
    {kBehaviourUTurn, 4, 0x03, 0x02, &make<BehaviourUTurn>},  // 0x2F: the U-turn (0x1000E160)
    {kBehaviourAim, 3, 0x31, 0x30, &make<BehaviourAim>},  // the aim (0x100EB600)
    {kBehaviourAimEnd, 3, 0x00, 0x50, &make<BehaviourAimEnd>},  // the aim's end (0x100EB660)
    {kBehaviourInteraction, 5, 0x13, 0x32, &make<BehaviourInteraction>},
    {kBehaviourInteraction35, 5, 0x01, 0x00, &make<BehaviourInteraction35>},  // a door's use
    {kBehaviourStaminaRefill, 0, 0x81, 0x80, &make<BehaviourStaminaRefill>},
    {kBehaviourPairedPlayer, 5, 0x12, 0x12, &make<BehaviourPairedPlayer>},  // the paired action (0x1000DAC0)
    {kBehaviourMeleeAttack, 3, 0x41, 0xC0, &make<BehaviourMeleeAttack>},  // the melee swing (0x100EB890)
    {0x43, 4, 0x31, 0x32, nullptr},  // not mirrored here
    {kBehaviourLadder, 5, 0x13, 0x32, &make<BehaviourLadder>},  // the ladder
    {kBehaviourCrouchIn, 5, 0x13, 0x32, &make<BehaviourCrouchIn>},
    {kBehaviourCrouched, 3, 0x01, 0x00, &make<BehaviourCrouched>},
    {kBehaviourScanner, 4, 0x31, 0x32, &make<BehaviourScanner>},  // the scanner (0x1000E020)
    {kBehaviourAfterRaise, 3, 0x11, 0x10, &make<BehaviourAfterRaise>},
    {kBehaviourSlide, 5, 0x13, 0x32, &make<BehaviourSlide>},
    {kBehaviourSleep, 3, 0x01, 0x00, &make<BehaviourSleep>},
    {kBehaviourObstacle, 5, 0x13, 0x32, &make<BehaviourObstacle>},
    {kBehaviourCommode, 5, 0x13, 0x12, &make<BehaviourCommode>},  // a commode's push
    {0x4F, 4, 0x11, 0x10, nullptr},  // not mirrored here
    {kBehaviourFinishHim, 5, 0x13, 0x32, &make<BehaviourFinishHim>},  // the finishing blow (0x100D87F0)
    {0x54, 4, 0x31, 0x32, nullptr},  // not mirrored here
    {kBehaviourExtractVirucide, 5, 0x13, 0x32, &make<BehaviourExtractVirucide>},
    {kBehaviourPlayerHitExplosion, 5, 0x16, 0x16,
     &make<BehaviourPlayerHitExplosion>},  // an explosion's hit (0x1000DB40)
    {kBehaviourDeepWater, 2, 0x11, 0x10, &make<BehaviourDeepWater>},  // the arms in deep water (0x1000E1C0)
    {kBehaviourMountedWeapon, 5, 0x13, 0x32, &make<BehaviourMountedWeapon>},
    {0x5E, 4, 0x31, 0x32, nullptr},  // not mirrored here
    {kBehaviourRefire, 4, 0x41, 0x40, &make<BehaviourRefire>},
};

}  // namespace

void BehaviourTable::add(i32 id, Factory factory, i32 priority, u32 channels, u32 blocked) {
    // 0x1025D380
    if (id < 0 || size_t(id) >= slots_.size()) return;
    slots_[size_t(id)] = {factory, priority, channels, blocked, true};
}

const BehaviourSlot* BehaviourTable::slot(i32 id) const {
    if (id < 0 || size_t(id) >= slots_.size()) return nullptr;
    const BehaviourSlot& entry = slots_[size_t(id)];
    return entry.registered ? &entry : nullptr;
}

std::unique_ptr<Behaviour> BehaviourTable::create(i32 id) const {
    const BehaviourSlot* entry = slot(id);
    return entry && entry->factory ? entry->factory() : nullptr;
}

const BehaviourTable& playerBehaviourTable() {
    static const BehaviourTable playerTable = [] {
        BehaviourTable table(kSlotCount);
        for (const Entry& entry : kEntries) {
            table.add(entry.id, entry.factory, entry.priority, entry.channels, entry.blocked);
        }

        return table;
    }();

    return playerTable;
}

// The zombies' behaviour table (DAT_10366930, filled by 0x10090620: 0x60 slots, 42 registered).
// The factories of the behaviours that aren't mirrored are null: a start of one is dropped.
// docs/gameplay/zombies.md 4.3.
namespace {
// (`make`, which the zombies' table also uses, is the player's table's above: the two files each had this copy)
template <i32 Id>
std::unique_ptr<Behaviour> prepare() {
    return std::make_unique<BehaviourPrepareAttack>(Id);
}

template <i32 Id>
std::unique_ptr<Behaviour> generic() {
    return std::make_unique<BehaviourGenericAction>(Id);
}
}  // namespace

const BehaviourTable& bunnyBehaviourTable() {
    static const BehaviourTable zombieTable = [] {
        BehaviourTable table(kSlotCount);

        // 0x1025D380(id, factory, prio, channels, blocked), in 0x10090620's order
        table.add(0x00, &generic<0x00>, 2, 0xB7, 0xB7);  // the idle, the waits (0x10090ED0)
        table.add(0x14, &generic<0x14>, 2, 0x15, 0x10);  // the detection reactions (0x10090F90)
        table.add(kBehaviourWaitUpright, &make<BehaviourWaitUpright>, 2, 0x15,
                  0x10);  // the not-upright wait (0x10090FC0)
        table.add(0x06, &generic<0x06>, 1, 0x15, 0x10);
        table.add(0x01, nullptr, 5, 0x01, 0xB7);  // not mirrored here
        table.add(kBehaviourDeath, &make<BehaviourDeath>, 5, 0x01, 0x01);  // the death (0x1000D9D0)
        table.add(kBehaviourDecay, &make<BehaviourDecay>, 6, 0xBF, 0xBF);  // the decay
        table.add(kBehaviourHitReaction, &make<BehaviourHitReaction>, 5, 0x06, 0x06);  // the hit reaction (0x10090CC0)
        table.add(kBehaviourHitReactionDown, &make<BehaviourHitReactionDown>, 5, 0x00,
                  0x00);  // dead or down (0x10090DD0)
        table.add(kBehaviourHitReactionRagdoll, &make<BehaviourHitReactionRagdoll>, 5, 0x06,
                  0x06);  // into the ragdoll (0x10090DA0)
        table.add(kBehaviourBurn, &make<BehaviourBurn>, 5, 0x00, 0x00);
        table.add(kBehaviourBurnDeath, &make<BehaviourBurnDeath>, 5, 0x06, 0x06);
        table.add(0x0C, nullptr, 5, 0x02, 0x02);  // not mirrored here
        table.add(kBehaviourHitSurface, &make<BehaviourHitSurface>, 5, 0x06, 0x06);  // a surface's damage
        table.add(kBehaviourHitLanding, &make<BehaviourHitLanding>, 5, 0x06, 0x06);
        table.add(kBehaviourHitExplosion, &make<BehaviourHitExplosion>, 5, 0x06,
                  0x06);  // an explosion's hit (0x10090D70)
        table.add(kBehaviourFall, &make<BehaviourFall>, 4, 0x12, 0x12);
        table.add(0x51, &generic<0x51>, 6, 0x16, 0x10);
        table.add(0x04, nullptr, 2, 0x03, 0x03);  // not mirrored here
        table.add(0x05, nullptr, 3, 0x08, 0x08);  // not mirrored here
        table.add(kBehaviourScriptedMove, &make<BehaviourScriptedMove>, 3, 0x03, 0x02);  // a scripted phase's move

        table.add(kBehaviourPathMove, &make<BehaviourPathMove>, 2, 0x03, 0x02);  // the path move
        table.add(kBehaviourMoveAndPlay, &make<BehaviourMoveAndPlay>, 2, 0x13, 0x12);  // a move, then a generic action
        table.add(kBehaviourChase, &make<BehaviourChase>, 3, 0x0B, 0x0B);  // the chase
        table.add(0x1F, nullptr, 3, 0x13, 0x13);  // not mirrored here
        table.add(kBehaviourDelayedAction, &make<BehaviourDelayedAction>, 2, 0x00, 0xB7);  // the start's
        table.add(kBehaviourGrab, &make<BehaviourGrab>, 4, 0x00, 0xB7);  // the grab-bite (0x10091110)
        table.add(kBehaviourCrouchGrab, &make<BehaviourCrouchGrab>, 4, 0x00, 0xB7);
        table.add(kBehaviourLadderGrab, &make<BehaviourLadderGrab>, 4, 0x00, 0xB4);
        table.add(0x3B, &prepare<0x3B>, 3, 0x13, 0x12);  // the prepare grab (0x10091330)
        table.add(kBehaviourPairedBunny, &make<BehaviourPairedBunny>, 4, 0x00, 0xB7);  // the paired action (0x10091270)
        table.add(kBehaviourPlayGeneric, &make<BehaviourPlayGeneric>, 5, 0x00,
                  0x02);  // a generic action once (0x10090EF0)
        table.add(0x10, nullptr, 5, 0x06, 0x06);  // the wolf trap
        table.add(0x41, &generic<0x41>, 5, 0xB7, 0xB7);
        table.add(0x40, &generic<0x40>, 5, 0xB7, 0xB7);
        table.add(0x4D, &prepare<0x4D>, 3, 0x13, 0x12);  // the prepare punch (0x100913A0)
        table.add(kBehaviourPunch, &make<BehaviourPunch>, 3, 0x13, 0x13);  // the punch (0x100912A0)
        table.add(kBehaviourJammerTeleport, &make<BehaviourJammerTeleport>, 5, 0x00,
                  0x06);  // the jammer's teleport (0x10091170)
        table.add(kBehaviourScream, &make<BehaviourScream>, 5, 0x00, 0x02);  // the screamer's scream (0x100911B0)
        table.add(kBehaviourSpit, &make<BehaviourSpit>, 4, 0x00, 0xB7);  // the spitter's spit (0x100911D0)
        table.add(kBehaviourFinishHimFreeze, &make<BehaviourFinishHimFreeze>, 5, 0x12,
                  0x12);  // the finishing blow's freeze (0x100910F0)
        table.add(0x5D, nullptr, 4, 0x00, 0xB7);  // not mirrored here

        return table;
    }();

    return zombieTable;
}

}  // namespace Rabbids
