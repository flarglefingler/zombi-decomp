// Tools only, not in the original DLL: the fixtures that put the player somewhere, give it a weapon, hurt it or fill its torch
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
#include "Rabbids/UserInterface/GamePad/DoorPicking/AppDoorPicking.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelp/AimingHelper.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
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
#include "Rabbids/Effects/MatAnimGroup.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Library/Interfaces.h"

namespace Rabbids::Inspection {

void Tools::playerStartSet(const Gear::Mat4* start) {
    if (PlayerManager* m = PlayerManager::instance()) m->startOverrideSet(start);
}

void Tools::playerTeleport(const Gear::Mat4* to) {
    if (PlayerManager* m = PlayerManager::instance()) m->teleport(*to);
}

bool Tools::playerWeaponGive(u32 entityKey, i32 clip, i32 reserve) {
    PlayerManager* m = PlayerManager::instance();
    return m && m->actor() && m->actor()->weaponGive(entityKey, clip, reserve);
}

void Tools::playerPafSend(u32 type, f32 damage, i32 f2C, f32 fromDegrees) {
    const PlayerManager* m = PlayerManager::instance();
    if (!m || !m->actor() || !m->puppet()) return;
    const HumanPuppet& p = *m->puppet();
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(p.object, 0);
    Gear::Vec3 dir = p.sight();
    Gear::Vec3 pos = p.position();

    if (fromDegrees == fromDegrees) {
        // The sight turned clockwise by the angle (the flat sight; 0x10301500's convention)
        const Gear::Vec3 s = p.sight();
        const f32 a = fromDegrees * 0.017453292f;
        const Gear::Vec3 from{s.x * std::cos(a) + s.y * std::sin(a), s.y * std::cos(a) - s.x * std::sin(a), 0.0f};

        pos = {pos.x + from.x * 3.0f, pos.y + from.y * 3.0f, pos.z};
        dir = {-from.x, -from.y, 0.0f};
    }

    pafMessageSend(target, type, dir, damage, 0.0f, nullptr, pos, -1, f2C, 0, DamageInfoBodyPart{}, nullptr);
}

void Tools::criticalRollForce(bool on) { Weapon_Entity::criticalRollForced = on; }

i32 Tools::playerZombieLootTake() {
    for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
        if (BunnyActor* body = spawner->zombie()) return body->playerZombieLootTake();
    return 0;
}

void Tools::torchFull() {
    if (PlayerManager* pm = PlayerManager::instance())
        if (PlayableActor* actor = pm->actor()) actor->flashLightLoad(true, 99.0f);
}

}  // namespace Rabbids::Inspection
