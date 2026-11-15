#include "rabbids/behaviours/behaviour_table.h"
#include "rabbids/behaviours/player/behaviour_mounted_weapon.h"

#include <array>

#include "rabbids/behaviours/player/behaviour_after_raise.h"
#include "rabbids/behaviours/player/behaviour_fatal_fall.h"
#include "rabbids/behaviours/player/behaviour_aim.h"
#include "rabbids/behaviours/player/behaviour_aim_end.h"
#include "rabbids/behaviours/player/behaviour_arms.h"
#include "rabbids/behaviours/player/behaviour_arms_aim.h"
#include "rabbids/behaviours/player/behaviour_melee_attack.h"
#include "rabbids/behaviours/player/behaviour_push.h"
#include "rabbids/behaviours/player/behaviour_refire.h"
#include "rabbids/behaviours/player/behaviour_reload.h"
#include "rabbids/behaviours/player/behaviour_commode.h"
#include "rabbids/behaviours/player/behaviour_crouch_in.h"
#include "rabbids/behaviours/player/behaviour_crouched.h"
#include "rabbids/behaviours/player/behaviour_deep_water.h"
#include "rabbids/behaviours/player/behaviour_deep_water.h"
#include "rabbids/behaviours/behaviour_death.h"
#include "rabbids/behaviours/player/behaviour_finish_him.h"
#include "rabbids/behaviours/player/behaviour_player_hit_explosion.h"
#include "rabbids/behaviours/player/behaviour_player_hit_third.h"
#include "rabbids/behaviours/player/behaviour_interaction.h"
#include "rabbids/behaviours/player/behaviour_ladder.h"
#include "rabbids/behaviours/player/behaviour_obstacle.h"
#include "rabbids/behaviours/player/behaviour_paired_player.h"
#include "rabbids/behaviours/player/behaviour_player_action.h"
#include "rabbids/behaviours/player/behaviour_slide.h"
#include "rabbids/behaviours/player/behaviour_run.h"
#include "rabbids/behaviours/player/behaviour_scanner.h"
#include "rabbids/behaviours/player/behaviour_sleep.h"
#include "rabbids/behaviours/player/behaviour_shoot.h"
#include "rabbids/behaviours/player/behaviour_shoot_release.h"
#include "rabbids/behaviours/player/behaviour_stamina_refill.h"
#include "rabbids/behaviours/player/behaviour_stand_still.h"
#include "rabbids/behaviours/player/behaviour_uturn.h"
#include "rabbids/behaviours/player/behaviour_walk.h"
#include "rabbids/behaviours/player/behaviour_forced_move.h"
#include "rabbids/behaviours/player/behaviour_weapon_current.h"
#include "rabbids/behaviours/player/behaviour_weapon_clear.h"
#include "rabbids/behaviours/player/behaviour_weapon_switch.h"

namespace rabbids {

namespace {

template <typename T>
std::unique_ptr<zd_Behaviour> make() {
    return std::make_unique<T>();
}

struct Entry {
    i32 id;
    i32 priority;
    u32 channels, blocked;
    std::unique_ptr<zd_Behaviour> (*factory)();
};

// 0x1000CF80's 53 registrations (0x1025D380(id, factory, prio, channels, blocked)). The factories
// of the behaviours that aren't mirrored are null: a start of one is dropped.
constexpr Entry kEntries[] = {
    {0x01, 5, 0x01, 0xB7, nullptr},
    {0x02, 5, 0x01, 0x01, &make<zd_BehaviourDeath>},  // 2: the death (0x1000D9D0)
    {0x03, 6, 0xBF, 0xBF, nullptr},
    {0x07, 5, 0x14, 0x14, &make<zd_BehaviourPlayerHitThird>},  // 7: the hit, third person (0x1000D890)
    {0x08, 5, 0x04, 0x04, &make<zd_BehaviourPlayerHit>},              // 8: the hit, first person (0x1000DB70)
    {0x10, 5, 0x00, 0x02, nullptr},
    {0x11, 2, 0x03, 0x03, nullptr},
    {0x12, 1, 0x11, 0x10, &make<zd_BehaviourArms>},  // the arms' locomotion action
    {0x13, 2, 0x40, 0x40, &make<zd_BehaviourArmsAim>},  // the arms while aiming (0x100D84B0)
    {0x18, 3, 0x03, 0x02, &make<zd_BehaviourWalk>},
    {0x19, 5, 0x03, 0x02, &make<zd_BehaviourForcedMove>},
    {0x1A, 5, 0x02, 0x02, &make<zd_BehaviourForcedMoveEnd>},
    {0x1B, 3, 0x01, 0x02, &make<zd_BehaviourStandStill>},
    {0x1C, 3, 0x01, 0x10, nullptr},
    {0x20, 4, 0x41, 0x40, &make<zd_BehaviourShoot>},  // the shot (0x100EB5A0)
    {0x21, 5, 0x01, 0x40, &make<zd_BehaviourShootRelease>},  // a continuous attack's release (0x1000DAA0)
    {0x22, 3, 0x11, 0x10, &make<zd_BehaviourReload>},  // the reload (0x100EB500)
    {0x23, 5, 0x10, 0x10, &make<zd_BehaviourPlayerAction>},  // a scripted action (0x1000E040, Exec_StartPlayerAction)
    {0x25, 4, 0x11, 0x10, &make<zd_BehaviourWeaponSwitch>},  // the weapon switch (0x1000E120)
    {0x26, 3, 0x11, 0x10, &make<zd_BehaviourWeaponCurrent>},
    {0x27, 3, 0x11, 0x10, &make<zd_BehaviourWeaponClear>},
    {0x29, 5, 0x11, 0x12, &make<zd_BehaviourFatalFall>},  // 0x1000CD00
    {0x2A, 5, 0x01, 0x00, nullptr},
    {0x2B, 4, 0x11, 0x90, &make<zd_BehaviourPush>},  // 0x2B: the push (0x100EB6F0)
    {0x2D, 3, 0x13, 0x92, &make<zd_BehaviourRun>},
    {0x2E, 3, 0x00, 0x10, nullptr},
    {0x2F, 4, 0x03, 0x02, &make<zd_BehaviourUTurn>},  // 0x2F: the U-turn (0x1000E160)
    {0x32, 3, 0x31, 0x30, &make<zd_BehaviourAim>},  // the aim (0x100EB600)
    {0x33, 3, 0x00, 0x50, &make<zd_BehaviourAimEnd>},  // the aim's end (0x100EB660)
    {0x34, 5, 0x13, 0x32, &make<zd_BehaviourInteraction>},
    {0x35, 5, 0x01, 0x00, &make<zd_BehaviourInteraction35>},  // a door's use
    {0x3C, 0, 0x81, 0x80, &make<zd_BehaviourStaminaRefill>},
    {0x3D, 5, 0x12, 0x12, &make<zd_BehaviourPairedPlayer>},  // the paired action (0x1000DAC0)
    {0x3F, 3, 0x41, 0xC0, &make<zd_BehaviourMeleeAttack>},  // the melee swing (0x100EB890)
    {0x43, 4, 0x31, 0x32, nullptr},
    {0x44, 5, 0x13, 0x32, &make<zd_BehaviourLadder>},  // the ladder
    {0x45, 5, 0x13, 0x32, &make<zd_BehaviourCrouchIn>},
    {0x46, 3, 0x01, 0x00, &make<zd_BehaviourCrouched>},
    {0x47, 4, 0x31, 0x32, &make<zd_BehaviourScanner>},  // the scanner (0x1000E020)
    {0x48, 3, 0x11, 0x10, &make<zd_BehaviourAfterRaise>},
    {0x49, 5, 0x13, 0x32, &make<zd_BehaviourSlide>},
    {0x4A, 3, 0x01, 0x00, &make<zd_BehaviourSleep>},
    {0x4B, 5, 0x13, 0x32, &make<zd_BehaviourObstacle>},
    {0x4C, 5, 0x13, 0x12, &make<zd_BehaviourCommode>},  // a commode's push
    {0x4F, 4, 0x11, 0x10, nullptr},
    {0x53, 5, 0x13, 0x32, &make<zd_BehaviourFinishHim>},  // the finishing blow (0x100D87F0)
    {0x54, 4, 0x31, 0x32, nullptr},
    {0x56, 5, 0x13, 0x32, &make<zd_BehaviourExtractVirucide>},
    {0x57, 5, 0x16, 0x16, &make<zd_BehaviourPlayerHitExplosion>},  // an explosion's hit (0x1000DB40)
    {0x58, 2, 0x11, 0x10, &make<zd_BehaviourDeepWater>},  // the arms in deep water (0x1000E1C0)
    {0x5B, 5, 0x13, 0x32, &make<zd_BehaviourMountedWeapon>},
    {0x5E, 4, 0x31, 0x32, nullptr},
    {0x5F, 4, 0x41, 0x40, &make<zd_BehaviourRefire>},
};

}  // namespace

void zd_BehaviourTable::add(i32 id, Factory factory, i32 priority, u32 channels, u32 blocked) {
    // 0x1025D380
    if (id < 0 || size_t(id) >= slots_.size()) return;
    slots_[size_t(id)] = {factory, priority, channels, blocked, true};
}

const zd_BehaviourSlot* zd_BehaviourTable::slot(i32 id) const {
    if (id < 0 || size_t(id) >= slots_.size()) return nullptr;
    const zd_BehaviourSlot& s = slots_[size_t(id)];
    return s.registered ? &s : nullptr;
}

std::unique_ptr<zd_Behaviour> zd_BehaviourTable::create(i32 id) const {
    const zd_BehaviourSlot* s = slot(id);
    return s && s->factory ? s->factory() : nullptr;
}

const zd_BehaviourTable& zd_PlayerBehaviourTable() {
    static const zd_BehaviourTable t = [] {
        zd_BehaviourTable table(0x60);
        for (const Entry& e : kEntries) table.add(e.id, e.factory, e.priority, e.channels, e.blocked);
        return table;
    }();

    return t;
}

}  // namespace rabbids
