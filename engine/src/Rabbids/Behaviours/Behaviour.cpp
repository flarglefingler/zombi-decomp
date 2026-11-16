#include "Rabbids/Behaviours/Behaviour.h"

#include <array>

#include "Rabbids/Behaviours/Player/behaviour_mounted_weapon.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Behaviours/Player/behaviour_fatal_fall.h"
#include "Rabbids/Behaviours/Player/behaviour_melee_attack.h"
#include "Rabbids/Behaviours/Player/behaviour_push.h"
#include "Rabbids/Behaviours/Player/behaviour_refire.h"
#include "Rabbids/Behaviours/Player/behaviour_reload.h"
#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Behaviours/Player/behaviour_crouch_in.h"
#include "Rabbids/Behaviours/Player/behaviour_crouched.h"
#include "Rabbids/Behaviours/DeathBehaviours.h"
#include "Rabbids/Behaviours/Player/behaviour_finish_him.h"
#include "Rabbids/Behaviours/Player/behaviour_player_hit_explosion.h"
#include "Rabbids/Behaviours/Player/behaviour_player_hit_third.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/Behaviours/Player/behaviour_paired_player.h"
#include "Rabbids/Behaviours/Player/behaviour_slide.h"
#include "Rabbids/Behaviours/Player/behaviour_run.h"
#include "Rabbids/Behaviours/Player/behaviour_sleep.h"
#include "Rabbids/Behaviours/Player/behaviour_shoot.h"
#include "Rabbids/Behaviours/Player/behaviour_shoot_release.h"
#include "Rabbids/Behaviours/Player/behaviour_stamina_refill.h"
#include "Rabbids/Behaviours/Player/behaviour_stand_still.h"
#include "Rabbids/Behaviours/Player/behaviour_uturn.h"
#include "Rabbids/Behaviours/Player/behaviour_walk.h"
#include "Rabbids/Behaviours/Player/behaviour_forced_move.h"
#include "Rabbids/Behaviours/Player/behaviour_weapon_current.h"
#include "Rabbids/Behaviours/Player/behaviour_weapon_clear.h"
#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"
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

// Behaviour (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   BehaviourTable.cpp                 (no class of its own)
//   ZombieBehaviourTable.cpp           (no class of its own)
namespace Rabbids {

namespace {

template <typename T>
std::unique_ptr<Behaviour> make() {
    return std::make_unique<T>();
}

struct Entry {
    i32 id;
    i32 priority;
    u32 channels, blocked;
    std::unique_ptr<Behaviour> (*factory)();
};

// 0x1000CF80's 53 registrations (0x1025D380(id, factory, prio, channels, blocked)). The factories
// of the behaviours that aren't mirrored are null: a start of one is dropped.
constexpr Entry kEntries[] = {
    {0x01, 5, 0x01, 0xB7, nullptr},
    {0x02, 5, 0x01, 0x01, &make<BehaviourDeath>},  // 2: the death (0x1000D9D0)
    {0x03, 6, 0xBF, 0xBF, nullptr},
    {0x07, 5, 0x14, 0x14, &make<BehaviourPlayerHitThird>},  // 7: the hit, third person (0x1000D890)
    {0x08, 5, 0x04, 0x04, &make<BehaviourPlayerHit>},              // 8: the hit, first person (0x1000DB70)
    {0x10, 5, 0x00, 0x02, nullptr},
    {0x11, 2, 0x03, 0x03, nullptr},
    {0x12, 1, 0x11, 0x10, &make<BehaviourArms>},  // the arms' locomotion action
    {0x13, 2, 0x40, 0x40, &make<BehaviourArmsAim>},  // the arms while aiming (0x100D84B0)
    {0x18, 3, 0x03, 0x02, &make<BehaviourWalk>},
    {0x19, 5, 0x03, 0x02, &make<BehaviourForcedMove>},
    {0x1A, 5, 0x02, 0x02, &make<BehaviourForcedMoveEnd>},
    {0x1B, 3, 0x01, 0x02, &make<BehaviourStandStill>},
    {0x1C, 3, 0x01, 0x10, nullptr},
    {0x20, 4, 0x41, 0x40, &make<BehaviourShoot>},  // the shot (0x100EB5A0)
    {0x21, 5, 0x01, 0x40, &make<BehaviourShootRelease>},  // a continuous attack's release (0x1000DAA0)
    {0x22, 3, 0x11, 0x10, &make<BehaviourReload>},  // the reload (0x100EB500)
    {0x23, 5, 0x10, 0x10, &make<BehaviourPlayerAction>},  // a scripted action (0x1000E040, Exec_StartPlayerAction)
    {0x25, 4, 0x11, 0x10, &make<BehaviourWeaponSwitch>},  // the weapon switch (0x1000E120)
    {0x26, 3, 0x11, 0x10, &make<BehaviourWeaponCurrent>},
    {0x27, 3, 0x11, 0x10, &make<BehaviourWeaponClear>},
    {0x29, 5, 0x11, 0x12, &make<BehaviourFatalFall>},  // 0x1000CD00
    {0x2A, 5, 0x01, 0x00, nullptr},
    {0x2B, 4, 0x11, 0x90, &make<BehaviourPush>},  // 0x2B: the push (0x100EB6F0)
    {0x2D, 3, 0x13, 0x92, &make<BehaviourRun>},
    {0x2E, 3, 0x00, 0x10, nullptr},
    {0x2F, 4, 0x03, 0x02, &make<BehaviourUTurn>},  // 0x2F: the U-turn (0x1000E160)
    {0x32, 3, 0x31, 0x30, &make<BehaviourAim>},  // the aim (0x100EB600)
    {0x33, 3, 0x00, 0x50, &make<BehaviourAimEnd>},  // the aim's end (0x100EB660)
    {0x34, 5, 0x13, 0x32, &make<BehaviourInteraction>},
    {0x35, 5, 0x01, 0x00, &make<BehaviourInteraction35>},  // a door's use
    {0x3C, 0, 0x81, 0x80, &make<BehaviourStaminaRefill>},
    {0x3D, 5, 0x12, 0x12, &make<BehaviourPairedPlayer>},  // the paired action (0x1000DAC0)
    {0x3F, 3, 0x41, 0xC0, &make<BehaviourMeleeAttack>},  // the melee swing (0x100EB890)
    {0x43, 4, 0x31, 0x32, nullptr},
    {0x44, 5, 0x13, 0x32, &make<BehaviourLadder>},  // the ladder
    {0x45, 5, 0x13, 0x32, &make<BehaviourCrouchIn>},
    {0x46, 3, 0x01, 0x00, &make<BehaviourCrouched>},
    {0x47, 4, 0x31, 0x32, &make<BehaviourScanner>},  // the scanner (0x1000E020)
    {0x48, 3, 0x11, 0x10, &make<BehaviourAfterRaise>},
    {0x49, 5, 0x13, 0x32, &make<BehaviourSlide>},
    {0x4A, 3, 0x01, 0x00, &make<BehaviourSleep>},
    {0x4B, 5, 0x13, 0x32, &make<BehaviourObstacle>},
    {0x4C, 5, 0x13, 0x12, &make<BehaviourCommode>},  // a commode's push
    {0x4F, 4, 0x11, 0x10, nullptr},
    {0x53, 5, 0x13, 0x32, &make<BehaviourFinishHim>},  // the finishing blow (0x100D87F0)
    {0x54, 4, 0x31, 0x32, nullptr},
    {0x56, 5, 0x13, 0x32, &make<BehaviourExtractVirucide>},
    {0x57, 5, 0x16, 0x16, &make<BehaviourPlayerHitExplosion>},  // an explosion's hit (0x1000DB40)
    {0x58, 2, 0x11, 0x10, &make<BehaviourDeepWater>},  // the arms in deep water (0x1000E1C0)
    {0x5B, 5, 0x13, 0x32, &make<BehaviourMountedWeapon>},
    {0x5E, 4, 0x31, 0x32, nullptr},
    {0x5F, 4, 0x41, 0x40, &make<BehaviourRefire>},
};

}  // namespace

void BehaviourTable::add(i32 id, Factory factory, i32 priority, u32 channels, u32 blocked) {
    // 0x1025D380
    if (id < 0 || size_t(id) >= slots_.size()) return;
    slots_[size_t(id)] = {factory, priority, channels, blocked, true};
}

const BehaviourSlot* BehaviourTable::slot(i32 id) const {
    if (id < 0 || size_t(id) >= slots_.size()) return nullptr;
    const BehaviourSlot& s = slots_[size_t(id)];
    return s.registered ? &s : nullptr;
}

std::unique_ptr<Behaviour> BehaviourTable::create(i32 id) const {
    const BehaviourSlot* s = slot(id);
    return s && s->factory ? s->factory() : nullptr;
}

const BehaviourTable& playerBehaviourTable() {
    static const BehaviourTable t = [] {
        BehaviourTable table(0x60);
        for (const Entry& e : kEntries) table.add(e.id, e.factory, e.priority, e.channels, e.blocked);
        return table;
    }();

    return t;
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
    static const BehaviourTable t = [] {
        BehaviourTable table(0x60);

        // 0x1025D380(id, factory, prio, channels, blocked), in 0x10090620's order
        table.add(0x00, &generic<0x00>, 2, 0xB7, 0xB7);  // the idle, the waits (0x10090ED0)
        table.add(0x14, &generic<0x14>, 2, 0x15, 0x10);  // the detection reactions (0x10090F90)
        table.add(0x31, &make<BehaviourWaitUpright>, 2, 0x15, 0x10);  // the not-upright wait (0x10090FC0)
        table.add(0x06, &generic<0x06>, 1, 0x15, 0x10);
        table.add(0x01, nullptr, 5, 0x01, 0xB7);
        table.add(0x02, &make<BehaviourDeath>, 5, 0x01, 0x01);  // the death (0x1000D9D0)
        table.add(0x03, &make<BehaviourDecay>, 6, 0xBF, 0xBF);  // the decay
        table.add(0x07, &make<BehaviourHitReaction>, 5, 0x06, 0x06);         // the hit reaction (0x10090CC0)
        table.add(0x08, &make<BehaviourHitReactionDown>, 5, 0x00, 0x00);     // dead or down (0x10090DD0)
        table.add(0x09, &make<BehaviourHitReactionRagdoll>, 5, 0x06, 0x06);  // into the ragdoll (0x10090DA0)
        table.add(0x0A, &make<BehaviourBurn>, 5, 0x00, 0x00);
        table.add(0x0B, &make<BehaviourBurnDeath>, 5, 0x06, 0x06);
        table.add(0x0C, nullptr, 5, 0x02, 0x02);
        table.add(0x0D, &make<BehaviourHitSurface>, 5, 0x06, 0x06);  // a surface's damage
        table.add(0x0E, &make<BehaviourHitLanding>, 5, 0x06, 0x06);
        table.add(0x0F, &make<BehaviourHitExplosion>, 5, 0x06, 0x06);  // an explosion's hit (0x10090D70)
        table.add(0x15, &make<BehaviourFall>, 4, 0x12, 0x12);
        table.add(0x51, &generic<0x51>, 6, 0x16, 0x10);
        table.add(0x04, nullptr, 2, 0x03, 0x03);
        table.add(0x05, nullptr, 3, 0x08, 0x08);
        table.add(0x23, &make<BehaviourScriptedMove>, 3, 0x03, 0x02);  // a scripted phase's move

        table.add(0x11, &make<BehaviourPathMove>, 2, 0x03, 0x02);      // the path move
        table.add(0x17, &make<BehaviourMoveAndPlay>, 2, 0x13, 0x12);   // a move, then a generic action
        table.add(0x1D, &make<BehaviourChase>, 3, 0x0B, 0x0B);         // the chase
        table.add(0x1F, nullptr, 3, 0x13, 0x13);
        table.add(0x24, &make<BehaviourDelayedAction>, 2, 0x00, 0xB7);  // the start's
        table.add(0x39, &make<BehaviourGrab>, 4, 0x00, 0xB7);  // the grab-bite (0x10091110)
        table.add(0x52, &make<BehaviourCrouchGrab>, 4, 0x00, 0xB7);
        table.add(0x5C, &make<BehaviourLadderGrab>, 4, 0x00, 0xB4);
        table.add(0x3B, &prepare<0x3B>, 3, 0x13, 0x12);  // the prepare grab (0x10091330)
        table.add(0x3D, &make<BehaviourPairedBunny>, 4, 0x00, 0xB7);  // the paired action (0x10091270)
        table.add(0x3E, &make<BehaviourPlayGeneric>, 5, 0x00, 0x02);  // a generic action once (0x10090EF0)
        table.add(0x10, nullptr, 5, 0x06, 0x06);  // the wolf trap
        table.add(0x41, &generic<0x41>, 5, 0xB7, 0xB7);
        table.add(0x40, &generic<0x40>, 5, 0xB7, 0xB7);
        table.add(0x4D, &prepare<0x4D>, 3, 0x13, 0x12);  // the prepare punch (0x100913A0)
        table.add(0x4E, &make<BehaviourPunch>, 3, 0x13, 0x13);  // the punch (0x100912A0)
        table.add(0x50, &make<BehaviourJammerTeleport>, 5, 0x00, 0x06);  // the jammer's teleport (0x10091170)
        table.add(0x5A, &make<BehaviourScream>, 5, 0x00, 0x02);  // the screamer's scream (0x100911B0)
        table.add(0x55, &make<BehaviourSpit>, 4, 0x00, 0xB7);  // the spitter's spit (0x100911D0)
        table.add(0x59, &make<BehaviourFinishHimFreeze>, 5, 0x12, 0x12);  // the finishing blow's freeze (0x100910F0)
        table.add(0x5D, nullptr, 4, 0x00, 0xB7);

        return table;
    }();

    return t;
}

}  // namespace Rabbids
