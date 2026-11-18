// Tools only, not in the original DLL: the fixtures that put the player somewhere (the start override, a teleport),
// give it a weapon, hurt it (a paf sent to it), force the weapons' critical roll, take the player zombie's loot or fill
// the player's torch.
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)
// Test fixtures: they set state for the check scripts.

#include "Rabbids/Inspection/Tools.h"

#include <cmath>

#include "Abi/Inspection.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Bunnies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids::Inspection {

namespace {

// Degrees to radians, for the direction a paf comes from.
constexpr f32 kDegreesToRadians = 0.017453292f;

// How far from the player the attacker of a directed paf stands, in metres (playerPafSend in Abi/Inspection.h).
constexpr f32 kPafSourceDistance = 3.0f;

// The torch's battery when it is full (PlayableActor.h: the battery +0xEC0, 99 at the start, 0x100E2650).
constexpr f32 kTorchFullBattery = 99.0f;

}  // namespace

void Tools::playerStartSet(const Gear::Mat4* start) {
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->startOverrideSet(start);
}

void Tools::playerTeleport(const Gear::Mat4* to) {
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->teleport(*to);
}

bool Tools::playerWeaponGive(u32 entityKey, i32 clip, i32 reserve) {
    PlayerManager* playerManager = PlayerManager::instance();
    return playerManager && playerManager->actor() && playerManager->actor()->weaponGive(entityKey, clip, reserve);
}

void Tools::playerPafSend(u32 type, f32 damage, i32 field2C, f32 fromDegrees) {
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || !playerManager->actor() || !playerManager->puppet()) return;
    const HumanPuppet& puppet = *playerManager->puppet();
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(puppet.object, 0);
    Gear::Vec3 direction = puppet.sight();
    Gear::Vec3 position = puppet.position();

    // A NaN `fromDegrees` (it is not equal to itself) asks for no direction: the paf is sent from the player's own
    // position along its sight.
    if (fromDegrees == fromDegrees) {
        // The sight turned clockwise by the angle (the flat sight; 0x10301500's convention)
        const Gear::Vec3 sight = puppet.sight();
        const f32 angle = fromDegrees * kDegreesToRadians;
        const Gear::Vec3 from{sight.x * std::cos(angle) + sight.y * std::sin(angle),
                              sight.y * std::cos(angle) - sight.x * std::sin(angle), 0.0f};

        position = {position.x + from.x * kPafSourceDistance, position.y + from.y * kPafSourceDistance, position.z};
        direction = {-from.x, -from.y, 0.0f};
    }

    pafMessageSend(target, type, direction, damage, 0.0f, nullptr, position, -1, field2C, 0, DamageInfoBodyPart{},
                   nullptr);
}

void Tools::criticalRollForce(bool on) { Weapon_Entity::criticalRollForced = on; }

i32 Tools::playerZombieLootTake() {
    for (PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
        if (BunnyActor* body = spawner->zombie()) return body->playerZombieLootTake();
    return 0;
}

void Tools::torchFull() {
    if (PlayerManager* playerManager = PlayerManager::instance())
        if (PlayableActor* actor = playerManager->actor()) actor->flashLightLoad(true, kTorchFullBattery);
}

}  // namespace Rabbids::Inspection
