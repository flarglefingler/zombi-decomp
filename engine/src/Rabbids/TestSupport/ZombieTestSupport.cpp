// Tools only, not in the original DLL: the fixtures that act on the zombies and their spawners: reset the nearest
// zombie, send a paf to it or to an object, make a spawner's zombie omniscient, and set a spawner's evolved flag, its
// roaming radius or an item it carries before it has spawned (the spawner's own *ForCheck members).
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)
// Test fixtures: they set state for the check scripts.

#include "Rabbids/Inspection/Tools.h"

#include <cstdio>

#include "Abi/Inspection.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Bunnies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Weapons/DamageInfo.h"

namespace Rabbids::Inspection {

namespace {

// The size of the buffers zombieReset formats a zombie's flags into, before and after the reset.
constexpr size_t kZombieFlagsTextSize = 256;

// The impulse the paf sent to a zombie carries (the tools' own choice: no weapon's attack sets it here).
constexpr f32 kZombiePafImpulse = 20.0f;

}  // namespace

bool Tools::zombieReset(char* text, i32 size) {
    BunnyActor* zombie = const_cast<BunnyActor*>(nearestZombieActor());
    if (!zombie) return false;
    auto flagsFormat = [&](char* buffer, size_t bufferSize) {
        std::snprintf(
            buffer, bufferSize,
            "explosive %d spitter %d super %d evolved %d screamer %d armour %u doctor %d rage %.2f hit %d loop %d",
            zombie->explosive(), zombie->spitter(), zombie->superZombie(), zombie->evolved(), zombie->screamer(),
            zombie->armoured(), zombie->d2e(), f64(zombie->rage()), zombie->hitReceived(), zombie->phasesLoop());
    };

    char before[kZombieFlagsTextSize], after[kZombieFlagsTextSize];
    flagsFormat(before, sizeof(before));
    zombie->reset();
    flagsFormat(after, sizeof(after));
    std::snprintf(text, size_t(size), "before: %s | after: %s", before, after);

    return true;
}

bool Tools::zombiePafSend(u32 type, f32 damage, i32 weaponType, i32 part) {
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || !playerManager->actor() || !playerManager->puppet()) return false;
    const Puppet* body = nearestZombie();
    if (!body) return false;
    const Puppet& puppet = *body;
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(puppet.object, 0);
    Gear::Vec3 position = puppet.position();

    if (const auto* enemy = dynamic_cast<const BaseEnemy_Puppet*>(&puppet)) position = enemy->headPosition();
    DamageInfoBodyPart record;
    if (part >= 0) {
        record.flags = DamageInfoBodyPart::flagsOf(1, u8(part), true);
        record.position = position;
        record.count = 1;
    }

    pafMessageSend(target, type, playerManager->puppet()->sight(), damage, kZombiePafImpulse, playerManager->actor(),
                   position, weaponType, 0, 0, record, nullptr);
    return true;
}

bool Tools::objectPafSend(OBJ* object, u32 type, f32 damage, i32 weaponType, i32 part) {
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!object || !playerManager || !playerManager->actor() || !playerManager->puppet()) return false;
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (!target) return false;
    DamageInfoBodyPart record;
    if (part >= 0) {
        record.flags = DamageInfoBodyPart::flagsOf(1, u8(part), true);
        record.position = object->posGet();
        record.count = 1;
    }

    pafMessageSend(target, type, playerManager->puppet()->sight(), damage, 0.0f, playerManager->actor(),
                   object->posGet(), weaponType, 0, 0, record, nullptr);
    return true;
}

bool Tools::zombieOmniscientSet(OBJ* spawnerObject) {
    for (const AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (spawner->object != spawnerObject) continue;
        BunnyActor* zombie = spawner->zombieObject() ? const_cast<BunnyActor*>(spawner->zombie()) : nullptr;
        if (!zombie || !zombie->alive()) return false;
        zombie->omniscientSet(1, -1.0f);  // vt+0x150

        return true;
    }

    return false;
}

bool Tools::zombieSpawnerEvolvedSet(OBJ* spawnerObject) {
    for (AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (spawner->object != spawnerObject) continue;
        if (spawner->zombieObject()) return false;
        spawner->evolvedForCheckSet();
        return true;
    }

    return false;
}

bool Tools::zombieSpawnerRoamingRadiusSet(OBJ* spawnerObject, f32 radius) {
    for (AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (spawner->object != spawnerObject) continue;
        if (spawner->zombieObject()) return false;
        spawner->roamingRadiusForCheckSet(radius);
        return true;
    }

    return false;
}

bool Tools::zombieSpawnerItemAdd(OBJ* spawnerObject, i32 type, i32 count) {
    for (AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (spawner->object != spawnerObject) continue;
        if (spawner->zombieObject()) return false;
        spawner->itemForCheckAdd(type, count);
        return true;
    }

    return false;
}

}  // namespace Rabbids::Inspection
