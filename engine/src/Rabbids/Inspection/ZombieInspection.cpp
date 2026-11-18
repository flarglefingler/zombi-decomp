// Tools only, not in the original DLL: what the tools read of the zombies and their spawners
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "Abi/Inspection.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Bunnies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Hazards/Traps.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/APP_CCTV.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"

namespace Rabbids::Inspection {

namespace {

// The Shape_Manager's body parts (rabbids::ObjectDefinition::m_BodyPartType bits, Shape_Manager.cpp)
constexpr i32 kInspectBodyPartLower = 2;  // the lower body
constexpr i32 kInspectBodyPartUpper = 4;  // the arms (the upper body)

// The sub-materials of a body part's visual (rabbids::ObjectSubId::m_SubEnum, Shape_Manager.h): the skin's and the
// garment's
constexpr i32 kInspectSubSkin = 0;
constexpr i32 kInspectSubCloth = 1;

// The zombie's decay, read through Puppet::channelFloatGet: the material-animation channel it runs on [I] (the
// channel Shape_Manager::channelFloatSet takes) and its parameters (0x10265D90 starts it: its clock is 0x1C, as
// TestSupport/InterfaceTestSupport.cpp sets it)
constexpr i32 kInspectDecayChannel = 0xB;
constexpr i32 kInspectDecayClockParam = 0x1C;
constexpr i32 kInspectDecayThresholdParam = 0x1D;  // [I]
constexpr i32 kInspectDecayOpacityParam = 0x1E;    // [I]

// The room of one ragdoll command in the text ZombieState::ragdollCommands lists ("0x33(1.320)")
constexpr size_t kInspectRagdollCommandChars = 32;

}  // namespace

// The living zombie nearest the player (its body), for the test switches
const Puppet* Tools::nearestZombie() const {
    const BunnyActor* best = nearestZombieActor();

    return best ? best->puppet() : nullptr;
}

// ... and its actor
const BunnyActor* Tools::nearestZombieActor() const {
    const PlayerManager* players = PlayerManager::instance();
    if (!players || !players->puppet()) return nullptr;
    const Gear::Vec3 playerPosition = players->puppet()->position();
    const BunnyActor* best = nullptr;
    f32 bestDistance = 0.0f;

    auto consider = [&](const BunnyActor* actor) {
        if (!actor || !actor->puppet() || !actor->alive()) return;
        const Gear::Vec3 position = actor->puppet()->position();
        const f32 distance = (position.x - playerPosition.x) * (position.x - playerPosition.x) +
                             (position.y - playerPosition.y) * (position.y - playerPosition.y) +
                             (position.z - playerPosition.z) * (position.z - playerPosition.z);

        if (!best || distance < bestDistance) {
            best = actor;
            bestDistance = distance;
        }
    };

    for (const AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances())
        consider(spawner->zombieObject() ? spawner->zombie() : nullptr);

    // The enemy manager's live zombies too: a spawner a horde uses keeps only its last
    // (rabbids::AI_Horde)
    if (const EnemyManager* enemyManager = EnemyManager::instance())
        for (const EnemyManager::Enemy& enemy : enemyManager->alive())
            if (enemy.ref && g_AIFunctionTable->SCR_ObjRefResolve(enemy.ref))
                consider(instanceOf<BunnyActor>(enemy.object));

    return best;
}

i32 Tools::zombiesGet(ZombieState* out, i32 max) {
    const ai::AIFunctionTable& table = *g_AIFunctionTable;
    i32 count = 0;
    for (const AI_Spawner_Template* spawner : AI_Spawner_Template::allInstances()) {
        if (count >= max) break;
        ZombieState& state = out[count++];
        state = ZombieState{};
        state.spawner = spawner->object;
        state.applied = table.OBJ_IsApply(spawner->object) != 0;
        state.status = spawner->status();
        state.timer = spawner->timer();
        state.delay = spawner->delay();
        state.zombieType = spawner->tuning().zombieType;
        if (const BunnyActor* actor = spawner->zombieObject() ? spawner->zombie() : nullptr) zombieFill(state, actor);
    }

    return count;
}

bool Tools::zombieInspect(OBJ* object, ZombieState* out) {
    const BunnyActor* actor = instanceOf<BunnyActor>(object);
    if (!actor || !out) return false;
    *out = ZombieState{};
    zombieFill(*out, actor);
    out->decaying = actor->decaying();
    out->keepCadaver = actor->keepCadaver();
    if (Puppet* puppet = actor->puppet()) {
        out->decayClock = puppet->channelFloatGet(kInspectDecayChannel, kInspectDecayClockParam);
        out->decayOpacity = puppet->channelFloatGet(kInspectDecayChannel, kInspectDecayOpacityParam);
        out->decayThreshold = puppet->channelFloatGet(kInspectDecayChannel, kInspectDecayThresholdParam);
    }

    return true;
}

i32 Tools::playerZombiesGet(ZombieState* out, i32 max) {
    const ai::AIFunctionTable& table = *g_AIFunctionTable;
    i32 count = 0;
    for (const PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances()) {
        if (count >= max) break;
        ZombieState& state = out[count++];
        state = ZombieState{};
        state.spawner = spawner->object;
        state.applied = table.OBJ_IsApply(spawner->object) != 0;
        if (const BunnyActor* actor = spawner->zombie()) zombieFill(state, actor);
    }

    return count;
}

void Tools::zombieFill(ZombieState& state, const BunnyActor* actor) {
    const ai::AIFunctionTable& table = *g_AIFunctionTable;

    // The actor
    state.actor = actor->object;
    state.actorApplies = table.OBJ_IsApply(actor->object) != 0;
    state.actorRank = i32(table.OBJ_ApplyRankGet(actor->object));
    state.health = actor->health();
    state.maxHealth = actor->maxHealth();
    state.registered = actor->registered();
    state.speedCategory = actor->speedCategory();

    // Its brain: the machine's state, the behaviour running, the target and the point it goes to
    if (const BunnyController* controller = actor->controller()) {
        state.brainState = controller->machine().leaf();
        if (const BehaviourRecord* record = controller->handle().record()) {
            state.behaviour = record->behaviour ? record->behaviour->id() : -1;
            state.behaviourFlags = record->flags;
            if (auto* pathMove = dynamic_cast<const BehaviourPathMove*>(record->behaviour.get())) {
                state.pathOutcome = pathMove->outcome();
                state.pathCrossing = pathMove->crossingState();
                state.waypoint = pathMove->waypoint();
            }
        }

        if (const Entity* target = controller->target(false)) state.target = target->object;
        state.pointValid = controller->pointValid();
        state.point = controller->point();
        state.pointStimulus = controller->pointStimulus();
        state.phase = controller->phase();
    }

    const std::string behavioursText = actor->behaviours().text();
    std::snprintf(state.behaviours, sizeof state.behaviours, "%s", behavioursText.c_str());
    state.perceived = actor->perceived();
    state.slotFlags = actor->slot(0).flags;
    state.slotTimer = actor->slot(0).timer;
    state.detectorRun = actor->detectorRun();
    if (const Entity* bestTarget = actor->bestTarget(true, true)) state.bestTarget = bestTarget->object;
    state.rage = actor->rage();
    state.maxSpeed = actor->maxSpeed();

    // Its body (the enemy puppet): look-at, the penetration of a bunny's, the bolts stuck in it
    if (const BaseEnemy_Puppet* enemyBody = actor->body()) {
        state.puppetSpeedCategory = enemyBody->speedCategory();
        state.lookAtWeight = enemyBody->lookAtWeight();
        state.lookType = enemyBody->target().i4C;
        if (const auto* bunny = dynamic_cast<const BunnyPuppet*>(enemyBody)) {
            state.penetrationReach = bunny->penetrationReach();
            state.penetrationShift = bunny->penetrationShift();
        }
    }

    state.hits = actor->lastHit().count;
    state.boltLootCount = actor->boltLootCount();
    state.hanging = actor->hanging();
    state.ropeVisible = actor->ropeObject() && table.OBJ_IsRender(actor->ropeObject());
    state.underWaterCurtain = actor->underWaterCurtain();
    if (const BaseEnemy_Puppet* body = actor->body()) state.water = waterState(*body);
    if (const BaseEnemy_Puppet* body = actor->body()) {
        state.stuckBolts = i32(body->effects().stuckProjectileCount());
        for (size_t i = 0; i < body->effects().stuckProjectileCount(); ++i) {
            if (OBJ* bolt = body->effects().stuckProjectileObject(i)) {
                ++state.liveBolts;
                if (table.OBJ_IsRender(bolt)) ++state.visibleBolts;
            }
        }

        state.rainChannel = body->effects().rainChannel();
        state.rainVisible = body->effects().rainVisible();
        state.rainFxCount = body->effects().rainFxCount();
        state.curtainOn = body->effects().curtainOn();
        state.curtainFxCount = body->effects().curtainFxCount();
        if (OBJ* bolt = body->effects().stuckProjectileObject(0)) state.firstBoltPosition = bolt->posGet();
    }

    // The last hit it took, its combos and the jammer's
    state.lastHitBone = actor->lastHit().bone;
    state.lastHitDamage = actor->lastHit().damage;
    state.lastHitLevel = actor->lastHit().level;
    state.lastHitDown = actor->lastHit().down;
    state.lastHitHeadshot = actor->lastHit().headshot;
    state.lastHitBehaviour = actor->lastHit().behaviour;
    state.lastHitGeneric = actor->lastHit().generic;
    state.lastHitFall = actor->lastHit().fall;
    state.lastHitFront = actor->lastHit().front;
    state.comboLevel = actor->comboLevel();
    state.comboCount = actor->comboCount();
    state.finishHimEnabled = actor->finishHimOffered();
    state.jammer = actor->jammer();
    state.jammerDamage = actor->jammerDamageTaken();
    if (auto* body = dynamic_cast<BaseEnemy_Puppet*>(actor->enemyPuppet())) {
        std::string hooks;
        for (const char* hook : body->effectHooksTake()) hooks += (hooks.empty() ? "" : ", ") + std::string(hook);
        std::snprintf(state.effects, sizeof(state.effects), "%s", hooks.c_str());
    }

    // Its death: the time dead, the enemy manager's ragdolls and cadavers, the ragdoll's commands and bodies
    state.timeDead = actor->timeDead();
    state.cheap = actor->cheap();
    state.released = actor->released();
    if (const EnemyManager* enemyManager = EnemyManager::instance()) {
        state.ragdollsAwake = enemyManager->ragdolls();
        state.ragdollMax = enemyManager->ragdollMax();
        state.deadCount = u32(enemyManager->dead().size());
        state.cadaverCount = u32(enemyManager->cadavers().size());
    }

    if (Puppet* ragdollPuppet = actor->puppet()) {
        std::string commands;
        for (const auto& [command, value] : ragdollPuppet->ragdollCommandsTake()) {
            char text[kInspectRagdollCommandChars];
            std::snprintf(text, sizeof text, "%s0x%X(%.3f)", commands.empty() ? "" : " ", u32(command), value);
            commands += text;
        }

        std::snprintf(state.ragdollCommands, sizeof(state.ragdollCommands), "%s", commands.c_str());
        state.ragdollFlags = ragdollPuppet->ragdollFlagsGet();
        ragdollPuppet->ragdollBodies(state);
    }

    // Its puppet: where it is, its action and its outfit
    const Puppet* puppet = actor->puppet();
    if (!puppet) return;
    state.puppet = puppet->object;
    state.puppetApplies = table.OBJ_IsApply(puppet->object) != 0;
    state.puppetRank = i32(table.OBJ_ApplyRankGet(puppet->object));
    state.position = puppet->position();
    state.sight = puppet->sight();
    state.action = puppet->actions().action();
    state.nodeAction = puppet->actions().kit()
                           ? i32(table.ACT_NodeActionGet(puppet->actions().kit(), 0, puppet->actions().node()))
                           : -1;
    state.category = puppet->categoryCurrent();
    state.groundTimer = puppet->groundTimer();
    state.speed = puppet->animationSpeed();

    if (const Shape_Manager* shapes = instanceOf<Shape_Manager>(puppet->object)) {
        state.family = shapes->family();
        state.outfit = shapes->outfit();
        state.shape = shapes->shapeIndex();
        state.variant = shapes->variantIndex();
        state.head = shapes->headId();
        state.accessory = shapes->accessoryId();
        state.headObject = shapes->headObject();
        state.upperObject = shapes->partObjectGet(kInspectBodyPartUpper);
        state.lowerObject = shapes->partObjectGet(kInspectBodyPartLower);
        shapes->lookGet(&state.skinSet, &state.skinColor, &state.upBodyMat, &state.upBodyColor, &state.lowBodyMat,
                        &state.lowBodyColor, &state.hat);
        state.upSkinSub = shapes->partSubGet(kInspectBodyPartUpper, kInspectSubSkin);
        state.upClothSub = shapes->partSubGet(kInspectBodyPartUpper, kInspectSubCloth);
        state.lowSkinSub = shapes->partSubGet(kInspectBodyPartLower, kInspectSubSkin);
        state.lowClothSub = shapes->partSubGet(kInspectBodyPartLower, kInspectSubCloth);
    }
}

}  // namespace Rabbids::Inspection
