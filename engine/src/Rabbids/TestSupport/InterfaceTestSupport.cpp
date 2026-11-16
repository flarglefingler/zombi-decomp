// Tools only, not in the original DLL: the fixtures of the inventory, the DRC, the weather and the material animation channels
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of). Test fixtures: they set state for the check scripts.

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelp/AimingHelper.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/Shape_Manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/PlayerZombieSpawner.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/Gameplay/Props/workbench.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Effects/MatAnimGroup.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids::Inspection {

void Tools::inventoryStateSet(const InventoryStateInfo* state) {
    PlayerManager* m = PlayerManager::instance();
    if (!m) return;
    if (!state) {
        m->inventoryStateSet(nullptr);
        return;
    }

    InventoryLayout l;
    l.nbSlot = state->nbSlot;
    l.nbHolster = state->nbHolster;
    l.hotkeys = state->hotkeys;
    for (i32 i = 0; i < state->itemCount && i < 30; i++)
        l.items.push_back({state->items[i].type, state->items[i].count, state->items[i].countMax});
    l.currentItem = state->currentItem;
    m->inventoryStateSet(&l);
}

bool Tools::inventoryItemGive(i32 type, i32 count, i32 countMax) {
    // Exec_InventoryAddItem's body (0x10020C60; the save's 0x101BB530 first: [I] not mirrored)
    PlayerManager* m = PlayerManager::instance();
    PlayableActor* a = m ? m->actor() : nullptr;
    Inventory* inv = a ? a->inventory() : nullptr;

    if (!inv || !inv->fits(type, count)) return false;  // 0x1024A290
    inv->add(type, count, countMax, true);  // 0x1024A1C0
    return true;
}

bool Tools::drcLevelSet(i32 level) {
    PlayerManager* m = PlayerManager::instance();
    Player* gp = m ? m->slot(0) : nullptr;
    if (!gp) return false;
    gp->drcLevelSet(level);  // 0x1019A820

    return true;
}

bool Tools::weatherSet(i32 target) {
    WeatherManager* w = WeatherManager::instance();
    if (!w || target < 0 || target > 2) return false;
    w->stateSet(target);
    return true;
}

i32 Tools::matAnimChannelSet(i32 target, i32 channel, bool on) {
    const PlayerManager* m = PlayerManager::instance();
    if (!m || !m->actor() || !m->puppet()) return -1;
    matAnimPuppet_ = nullptr;
    matAnimLevels_.clear();
    matAnimChannel_ = channel;
    if (target == 0 || target == 2) {
        // Through the puppet's Shape_Manager's channel calls, as the gamecode makes them: the zombie's
        // as its decay's start does (0x10265D90: 0x102742D0(channel, 1, 0x7F), then 0x102742F0(channel,
        // 0x1C, 0)), the arms' as the player's close headshot does (0x100DC660: 0x1027B550(0xE, 1, 4),
        // then 0x1027B490(0xE, 0x1C, 0))
        Puppet* body = target == 0 ? const_cast<Puppet*>(nearestZombie()) : m->puppet();
        const Shape_Manager* sm = body ? instanceOf<Shape_Manager>(body->object) : nullptr;
        if (!sm) return -1;
        const u32 regions = target == 0 ? 0x7F : 4;
        body->channelSet(channel, on, regions);
        if (on) body->channelFloatSet(channel, 0x1C, 0.0f);
        matAnimPuppet_ = body;

        return sm->channelEntries(channel, regions);
    }

    // The weapon in use's weapon puppet (vt+0x1D4, its +0xBC's vt+0x94(0), its object +0x1C), as
    // 0x100DC660 reaches it: 0x1005C470 with its calls, the level on (SetInt 0x10000001) and its clock
    // at 0 (SetFloat 0x1C); off, the switch alone (0x10010E20's). The levels matched are kept for the
    // reads.
    const Weapon_Entity* w = m->actor()->weaponInUse();
    const Weapon_Puppet* wp = w ? w->weaponPuppet(0) : nullptr;
    if (!wp) return -1;
    OBJ* o = wp->object;
    std::vector<MatAnimCall> calls{matAnimSetIntCall(0x10000001, on ? 1 : 0)};
    if (on) calls.push_back(matAnimSetFloatCall(0x1C, 0.0f));
    calls.push_back([this, o](i64 inst, i64 level) { matAnimLevels_.push_back({o, inst, level}); });

    return matAnimGroupApply(o, 0, channel, calls, false);
}

}  // namespace Rabbids::Inspection
