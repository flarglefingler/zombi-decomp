// Tools only, not in the original DLL: the fixtures that act on the zombies and their spawners
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of). Test fixtures: they set state for the check scripts.

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/UserInterface/GamePad/DoorPicking/AppDoorPicking.h"
#include "Rabbids/UserInterface/GamePad/Digicode/APPDigicode.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelp/AimingHelper.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Triggers/Sequencer_LD.h"
#include "Rabbids/UserInterface/GamePad/Cctv/APP_CCTV.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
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
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/StringStruct.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Rabbids/Library/Interfaces.h"

namespace Rabbids::Inspection {

bool Tools::zombieReset(char* text, i32 size) {
    BunnyActor* a = const_cast<BunnyActor*>(nearestZombieActor());
    if (!a) return false;
    auto flags = [&](char* out, size_t n) {
        std::snprintf(
            out, n,
            "explosive %d spitter %d super %d evolved %d screamer %d armour %u doctor %d rage %.2f hit %d loop %d",
            a->explosive(), a->spitter(), a->superZombie(), a->evolved(), a->screamer(), a->armoured(), a->d2e(),
            f64(a->rage()), a->hitReceived(), a->phasesLoop());
    };

    char before[256], after[256];
    flags(before, sizeof(before));
    a->reset();
    flags(after, sizeof(after));
    std::snprintf(text, size_t(size), "before: %s | after: %s", before, after);

    return true;
}

bool Tools::zombiePafSend(u32 type, f32 damage, i32 weaponType, i32 part) {
    const PlayerManager* m = PlayerManager::instance();
    if (!m || !m->actor() || !m->puppet()) return false;
    const Puppet* body = nearestZombie();
    if (!body) return false;
    const Puppet& p = *body;
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(p.object, 0);
    Gear::Vec3 pos = p.position();

    if (const auto* e = dynamic_cast<const BaseEnemy_Puppet*>(&p)) pos = e->headPosition();
    DamageInfoBodyPart record;
    if (part >= 0) {
        record.flags = DamageInfoBodyPart::flagsOf(1, u8(part), true);
        record.position = pos;
        record.count = 1;
    }

    pafMessageSend(target, type, m->puppet()->sight(), damage, 20.0f, m->actor(), pos, weaponType, 0, 0, record,
                   nullptr);
    return true;
}

bool Tools::objectPafSend(OBJ* object, u32 type, f32 damage, i32 weaponType, i32 part) {
    const PlayerManager* m = PlayerManager::instance();
    if (!object || !m || !m->actor() || !m->puppet()) return false;
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (!target) return false;
    DamageInfoBodyPart record;
    if (part >= 0) {
        record.flags = DamageInfoBodyPart::flagsOf(1, u8(part), true);
        record.position = object->posGet();
        record.count = 1;
    }

    pafMessageSend(target, type, m->puppet()->sight(), damage, 0.0f, m->actor(), object->posGet(), weaponType, 0, 0,
                   record, nullptr);
    return true;
}

bool Tools::zombieOmniscientSet(OBJ* spawner) {
    for (const AI_Spawner_Template* sp : AI_Spawner_Template::allInstances()) {
        if (sp->object != spawner) continue;
        BunnyActor* a = sp->zombieObject() ? const_cast<BunnyActor*>(sp->zombie()) : nullptr;
        if (!a || !a->alive()) return false;
        a->omniscientSet(1, -1.0f);  // vt+0x150

        return true;
    }

    return false;
}

bool Tools::zombieSpawnerEvolvedSet(OBJ* spawner) {
    for (AI_Spawner_Template* sp : AI_Spawner_Template::allInstances()) {
        if (sp->object != spawner) continue;
        if (sp->zombieObject()) return false;
        sp->evolvedForCheckSet();
        return true;
    }

    return false;
}

bool Tools::zombieSpawnerRoamingRadiusSet(OBJ* spawner, f32 radius) {
    for (AI_Spawner_Template* sp : AI_Spawner_Template::allInstances()) {
        if (sp->object != spawner) continue;
        if (sp->zombieObject()) return false;
        sp->roamingRadiusForCheckSet(radius);
        return true;
    }

    return false;
}

bool Tools::zombieSpawnerItemAdd(OBJ* spawner, i32 type, i32 count) {
    for (AI_Spawner_Template* sp : AI_Spawner_Template::allInstances()) {
        if (sp->object != spawner) continue;
        if (sp->zombieObject()) return false;
        sp->itemForCheckAdd(type, count);
        return true;
    }

    return false;
}

}  // namespace Rabbids::Inspection
