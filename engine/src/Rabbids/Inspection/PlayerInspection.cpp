// Tools only, not in the original DLL: what the tools read of the player: its actor, puppet, camera, weapons, shots,
// stimuli and score (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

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
#include "Rabbids/Gameplay/Hazards/Destructible.h"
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
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Puppet/Outfits/EnumManagers.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/AppDoorPicking.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids::Inspection {

namespace {

// The Shape_Manager's body parts (rabbids::ObjectDefinition::m_BodyPartType bits, Shape_Manager.cpp)
constexpr i32 kInspectBodyPartLower = 2;     // the lower body
constexpr i32 kInspectBodyPartUpper = 4;     // the arms (the upper body)
constexpr i32 kInspectBodyPartBackpack = 8;  // the backpack (PlayerZombieSpawner.cpp)

// The kinds HumanPuppet::puppetOfKind and puppetOfType take (vt+0x94, 0x10072400)
constexpr int kInspectPuppetKindMain = 0;         // the actor's puppet in either person
constexpr int kInspectPuppetKindFirstPerson = 1;  // the first person's

// The actor's puppet contexts (PlayableActor::puppetContextObject)
constexpr int kInspectContextFirstPerson = 0;
constexpr int kInspectContextThirdPerson = 1;

// The camera object's action kit: OBJ_MDFGet's component class 0xF (CAM_PlayableActorCamera.cpp, MDF 0xF, +0x258)
constexpr i32 kInspectCameraActionKit = 0xF;

// The low bits of HumanPuppet::viewportMask the tools report: the four views [I]
constexpr u32 kInspectViewportBits = 0xF;

// The HUD prompt lines the tools join (Hud::slot) [I]
constexpr size_t kInspectHudSlotCount = 4;

// The cartridge effects of a Weapon_Puppet (Weapon_Puppet.h, cartridge_[4]); the Abi's weaponCartridges holds them
constexpr int kInspectCartridgeCount = 4;

// The weapon categories whose experience a player keeps (PlayerManagerState.h, kWeaponCategoryCount)
constexpr size_t kInspectWeaponCategoryCount = 6;

// The snap bones of an aiming helper (AimingHelper.h: four ShapeSnapBonesParams)
constexpr size_t kInspectSnapBoneCount = 4;

// A bullet record's kind in the Abi's BulletInfo
constexpr i32 kInspectBulletLaunched = 0;
constexpr i32 kInspectBulletImpact = 1;
constexpr i32 kInspectBulletInFlight = 2;  // the arrow's in-flight sample

// DamageInfoBodyPart::flags bit 0: the "one" argument of 0x10050600 (DamageInfo.h flagsOf)
constexpr u16 kInspectBodyPartFlagOne = 1;

// The stimulus type of a sound heard (InterestManager.cpp, kStimulusAudition): what the player's steps emit
constexpr u32 kInspectStimulusAudition = 0x10;

// The Abi's kind of a bullet record
i32 bulletKindOf(const Projectile_Base::Event& event) {
    if (event.flight) return kInspectBulletInFlight;
    if (event.impact) return kInspectBulletImpact;

    return kInspectBulletLaunched;
}

}  // namespace

// A puppet's water fields (docs/gameplay/water.md 3)
WaterState waterState(const Puppet& puppet) {
    WaterState water;
    water.inWater = puppet.inWater();
    water.deep = puppet.deepWaterFlag();
    water.depth = puppet.waterDepth();
    water.level = puppet.waterLevel();
    water.material = puppet.waterMaterial();
    water.ripple = puppet.rippleHeld();
    water.deadRipple = puppet.deadRippleHeld();

    return water;
}

bool Tools::playerSpawned() {
    const PlayerManager* players = PlayerManager::instance();

    return players && players->spawned();
}

void Tools::aimSnapVector(const AimSnapCase& snapCase, f32 out[2]) {
    std::array<AimingHelper::SnapBone, kInspectSnapBoneCount> bones;
    for (size_t k = 0; k < bones.size(); k++) {
        bones[k].id = snapCase.boneId[k];
        bones[k].factor = snapCase.boneFactor[k];
        bones[k].position = snapCase.bonePosition[k];
    }

    Gear::Vec2 yawPitch;
    AimingHelper::snapVectorOf(&yawPitch, {snapCase.point[0], snapCase.point[1]}, snapCase.view, bones,
                               snapCase.offsets, snapCase.frame);
    out[0] = yawPitch.x;
    out[1] = yawPitch.y;
}

PlayerObjects Tools::playerObjectsGet() {
    PlayerObjects objects;
    if (const PlayerManager* players = PlayerManager::instance(); players && players->actor()) {
        objects.actor = players->actor()->object;
        objects.puppet = players->puppet() ? players->puppet()->object : nullptr;  // (none until its spawn)
        objects.camera = players->camera()->object;
    }

    return objects;
}

SurvivorLook Tools::survivorLookGet() {
    SurvivorLook look;
    Universe* universe = Universe::instance();
    const SaveManager* saves = universe ? &universe->saves() : nullptr;
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;

    if (saves) {
        look.index = saves->survivorIndex();
        look.family = saves->family();
        look.outfit = saves->kind();
        look.voiceIndex = saves->voice();
        if (const CharactersCyclingManager* cyclingManager = CharactersCyclingManager::instance()) {
            look.voiceBank = cyclingManager->soundBankWog(look.outfit, look.voiceIndex);
            if (const ai::Model* bank = cyclingManager->soundBankObject(); bank && bank->object)
                look.boundVoiceObject = bank->object->saveKeyGet();
        }
    }

    if (actor) {
        look.first = actor->puppetContextObject(kInspectContextFirstPerson);
        look.third = actor->puppetContextObject(kInspectContextThirdPerson);
        if (const Shape_Manager* shapes = look.first ? instanceOf<Shape_Manager>(look.first) : nullptr) {
            look.arms = shapes->partObjectGet(kInspectBodyPartUpper);
            i32 upperMaterial, upperColor, lowerMaterial, lowerColor;
            bool hatShown;
            shapes->lookGet(&look.firstSkinSet, &look.firstSkinColor, &upperMaterial, &upperColor, &lowerMaterial,
                            &lowerColor, &hatShown);
            if (const CharactersCyclingManager* cyclingManager = CharactersCyclingManager::instance()) {
                if (const EnumSkinSetManager* skinSets = cyclingManager->skinSets())
                    if (const EnumSkinSetManager::SkinSet* skinSet = skinSets->find(look.firstSkinSet))
                        look.firstSkinHead = skinSet->head;
                if (const EnumColorManager* colors = cyclingManager->colorManager(); colors && look.firstSkinColor)
                    look.firstSkinRgba = colors->color(look.firstSkinColor);
            }
        }

        if (const Shape_Manager* shapes = look.third ? instanceOf<Shape_Manager>(look.third) : nullptr) {
            look.head = shapes->headObject();
            look.accessory = shapes->accessoryObject();
            look.upper = shapes->partObjectGet(kInspectBodyPartUpper);
            look.lower = shapes->partObjectGet(kInspectBodyPartLower);
            look.headId = shapes->headId();
            look.accessoryId = shapes->accessoryId();
            i32 upperMaterial, upperColor, lowerMaterial, lowerColor;
            bool hatShown;
            shapes->lookGet(&look.skinSet, &look.skinColor, &upperMaterial, &upperColor, &lowerMaterial, &lowerColor,
                            &hatShown);
        }
    }

    if (players) {
        look.cine = players->cinePlayerObject();
        look.cineBagLevel = players->cineBackpackLevel();
        if (const Shape_Manager* shapes = look.cine ? instanceOf<Shape_Manager>(look.cine) : nullptr) {
            look.cineHead = shapes->headObject();
            look.cineAccessory = shapes->accessoryObject();
            look.cineHeadId = shapes->headId();
            look.cineBag = shapes->partObjectGet(kInspectBodyPartBackpack);
            look.cineUpper = shapes->partObjectGet(kInspectBodyPartUpper);
            look.cineLower = shapes->partObjectGet(kInspectBodyPartLower);
            look.cineBagVisible = look.cineBag && look.cineBag->controlRenderGet();
        }
    }

    const GameFlow* flow = GameFlow::instance();
    const SaveManager::LastZombie* record = saves && flow ? saves->lastZombieForMap(flow->mapId()) : nullptr;
    if (record) {
        look.corpseInfected = record->infected;
        look.corpseBagLevel = record->backpackLevel;
        for (const PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances())
            if (const BunnyActor* corpse = spawner->zombie()) {
                if (const Puppet* body = corpse->puppet()) {
                    look.corpse = body->object;
                    if (const Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
                        look.corpseHead = shapes->headObject();
                        look.corpseAccessory = shapes->accessoryObject();
                        look.corpseUpper = shapes->partObjectGet(kInspectBodyPartUpper);
                        look.corpseLower = shapes->partObjectGet(kInspectBodyPartLower);
                        look.corpseHeadId = shapes->headId();
                        i32 upperMaterial, upperColor, lowerMaterial, lowerColor;
                        bool hatShown;
                        shapes->lookGet(&look.corpseSkinSet, &look.corpseSkinColor, &upperMaterial, &upperColor,
                                        &lowerMaterial, &lowerColor, &hatShown);
                        look.corpseBag = shapes->partObjectGet(kInspectBodyPartBackpack);
                        look.corpseTorch = shapes->torchObjectGet();
                        look.corpseBagVisible = look.corpseBag && look.corpseBag->controlRenderGet();
                        look.corpseTorchVisible = look.corpseTorch && look.corpseTorch->controlRenderGet();
                    }
                }

                break;
            }
    }

    return look;
}

bool Tools::actionHeld(u32 action) {
    const PlayerManager* players = PlayerManager::instance();

    return players && players->held(action);
}

PlayerState Tools::playerStateGet() {
    PlayerState state;
    const PlayerManager* players = PlayerManager::instance();
    if (!players || !players->actor() || !players->puppet()) return state;  // (no puppet until the actor's spawn)
    const PlayableActor& actor = *players->actor();
    const HumanPuppet& puppet = *players->puppet();

    // (the first-person puppet's own readings: the roll, the air and landing times)
    const HumanPuppetFPS* firstPerson = puppet.puppetOfType(kInspectPuppetKindFirstPerson);
    state.behaviour = actor.controllerState();
    state.gait = puppet.gait();
    state.pitch = puppet.pitch();
    state.stamina = actor.stamina();
    state.staminaLow = actor.staminaLow();
    state.breathItem = actor.breathSounds().item;
    state.breathInstance = actor.breathSounds().instances.empty() ? 0 : actor.breathSounds().instances[0];
    state.wallBumped = actor.wallBumped();
    state.anxiousItem = actor.anxiousSounds().item;
    state.anxiousInstance = actor.anxiousSounds().instances.empty() ? 0 : actor.anxiousSounds().instances[0];
    state.roll = firstPerson ? firstPerson->roll() : 0.0f;
    state.handIkRuns = firstPerson ? firstPerson->handIkRuns() : 0;
    state.handIkGap = firstPerson ? firstPerson->handIkGap() : 0.0f;
    state.groundTimer = puppet.groundTimer();
    state.airTime = firstPerson ? firstPerson->airTime() : 0.0f;
    state.landingTime = firstPerson ? firstPerson->landingTime() : 0.0f;

    {
        const PlayerController& controller = actor.controller();
        state.lookYaw = controller.look().x;
        state.lookPitch = controller.look().y;
        state.yawRate = controller.yawRate();
        state.pitchRate = controller.pitchRate();
        state.assistStrength = controller.assist();
        state.assistBlend = controller.assistBlend();
        state.assistStrafe = controller.strafe();
        state.assistTurnFactor = controller.turnFactor();
        state.assistSnapTimer = controller.snapTimer();
        state.assistSnapOn = controller.snapOn();
        if (const AimingHelpManager* aimingHelp = AimingHelpManager::instance()) {
            state.assistHelpers = i32(aimingHelp->helperCount());
            if (const AimingHelper* best = aimingHelp->best()) {
                state.assistTarget = true;
                state.assistDistance = best->distance();
                state.assistRatio = best->ratio();
            }
        }
    }

    state.torchOn = actor.flashLightOn();
    state.torchHighBeam = actor.flashLightHighBeam();
    state.torchBattery = actor.flashLightBattery();
    state.torchFactor = actor.flashLightFactor();
    state.cinematicLocksInputs = players->cinematicLocksInputs();
    state.thirdPerson = actor.flashLightThirdPerson();
    state.actionSet = players->actionSet();
    state.action = puppet.actions().action();
    state.shakeCount = i32(actor.shakeCount());
    state.shakeAction = actor.shakeFront();
    state.hitMarks = i32(actor.hitMarkCount());
    state.hitCopies = i32(actor.hitMarkCopyCount());
    state.vomiting = actor.vomiting();
    state.vomitTime = actor.vomitTime();
    if (const CAM_PlayableActorCamera* camera = actor.camera(); camera && camera->object) {
        const ai::AIFunctionTable& table = *g_AIFunctionTable;
        if (MDF* kit = table.OBJ_MDFGet(camera->object, kInspectCameraActionKit, 0))
            state.cameraKitAction = i32(table.ACT_CurGet(kit));
    }

    state.puppetKind = puppet.kind();
    state.puppetViews = puppet.viewportMask() & kInspectViewportBits;
    state.animSpeed = puppet.animationSpeed();
    if (const Hud* hud = gameHud()) {
        std::string prompt;
        for (size_t i = 0; i < kInspectHudSlotCount; i++)
            if (!hud->slot(i).empty()) prompt += (prompt.empty() ? "" : " / ") + hud->slot(i);
        std::snprintf(state.prompt, sizeof(state.prompt), "%s", prompt.c_str());
    }

    const InteractiveObjectsManager* interactiveObjects = nullptr;
    if (const AIManager* aiManager = AIManager::instance(); aiManager && aiManager->interactiveObjects()) {
        interactiveObjects = aiManager->interactiveObjects();
        state.selectedObject = interactiveObjects->selection(0).object;
    }

    // A second reference to the same actor, as the original code held (it keeps the compiler's register allocation)
    const PlayableActor& playerActor = *players->actor();

    // (+0xE40 stays after its interaction; a pickup's template goes with its object, so it's read
    // only while it's alive)
    if (const InteractiveTemplate* interaction = playerActor.currentTemplate();
        interaction && playerActor.currentTemplateAlive())
        state.interactionObject = interaction->object;
    if (const CrouchArea* crouchArea = playerActor.crouchArea()) state.crouchAreaObject = crouchArea->object;
    std::snprintf(state.behaviours, sizeof(state.behaviours), "%s", playerActor.behaviours().text().c_str());
    if (const Puppet* mainPuppet = const_cast<HumanPuppet&>(puppet).puppetOfKind(kInspectPuppetKindMain))
        state.water = waterState(*mainPuppet);
    state.water.lens = playerActor.waterScreenOn();
    state.water.lensTime = playerActor.waterScreenTime();
    state.health = playerActor.health();
    state.maxHealth = playerActor.maxHealth();
    state.dead = playerActor.dead();
    state.heartbeatItem = playerActor.heartbeatSounds().item;
    state.aiming = playerActor.aiming();
    state.actionSpeed = puppet.actions().speed();

    auto readWeapon = [&](const Weapon_Entity* weapon, OBJ*& object, i32& machineState, i32& puppetAction, u32& shots,
                          u32& entitiesHit) {
        if (!weapon) return;
        object = weapon->object;
        machineState = weapon->machine().leaf();
        puppetAction = weapon->puppet() ? weapon->puppet()->actions().action() : -1;
        shots = weapon->successfulShots();
        entitiesHit = weapon->entitiesHit();
        if (const auto* handToHand = dynamic_cast<const Weapon_Entity_HandToHand*>(weapon);
            handToHand && handToHand->lastSweep().valid) {
            const auto& sweep = handToHand->lastSweep();
            state.sweep = true;
            state.sweepAxis = sweep.axis;
            state.sweepCentre = sweep.centre;
            state.sweepDirection = sweep.direction;
            state.sweepRadius = sweep.radius;
            state.sweepHalfLength = sweep.halfLength;
            state.sweepLength = sweep.length;
            state.sweepHits = sweep.hits;
        }
    };

    readWeapon(playerActor.frontKick(), state.kickObject, state.kickState, state.kickPuppetAction, state.kickShots,
               state.kickEntitiesHit);
    readWeapon(playerActor.weaponInUse(), state.weaponObject, state.weaponState, state.weaponPuppetAction,
               state.weaponShots, state.weaponEntitiesHit);
    if (const Weapon_Entity* weapon = playerActor.weaponInUse(); weapon && weapon->puppet())
        state.weaponPuppetObject = weapon->puppet()->object;
    if (const Weapon_Entity* weapon = playerActor.weaponInUse())
        if (const auto* weaponPuppet = dynamic_cast<const Weapon_Puppet*>(weapon->puppet())) {
            for (int i = 0; i < kInspectCartridgeCount; i++) state.weaponCartridges[i] = weaponPuppet->cartridge(i);
            state.weaponCartridgeLeftShown = weaponPuppet->leftShown();
            state.weaponCartridgeRightShown = weaponPuppet->rightShown();
        }

    if (const Weapon_Entity* weapon = playerActor.weaponInUse(); weapon && weapon->computePafOnShoot()) {
        state.weaponFireArm = true;
        state.weaponClip = weapon->clip();
        state.weaponClipCapacity = weapon->clipCapacity();
        state.weaponCategory = weapon->handlingCategory();
        state.weaponLevel =
            playerActor.player() ? i32(playerActor.player()->weaponLevel(u32(weapon->handlingCategory()))) : 0;
        state.weaponReserve = weapon->reserve();
        state.weaponFlags = playerActor.weaponFlags();
        state.reloadRequested = playerActor.reloadRequested();
        if (const HumanPuppetFPS* actorFirstPerson =
                playerActor.puppet() ? playerActor.puppet()->puppetOfType(kInspectPuppetKindFirstPerson) : nullptr) {
            state.recoilGauge = actorFirstPerson->recoilGaugeNow();
            state.recoilGaugeAtShot = actorFirstPerson->recoilGaugeAtShot();
            state.recoilPitch = actorFirstPerson->recoilPitch();
            state.recoilYaw = actorFirstPerson->recoilYaw();
        }
    }

    return state;
}

i32 Tools::bulletsGet(BulletInfo* out, i32 max) {
    i32 count = 0;
    for (const Projectile_Base::Event& event : Projectile_Base::eventsTake())
        if (count < max)
            out[count++] = {bulletKindOf(event), event.object, event.position, event.dir,
                            event.speed,         event.life,   event.order,    event.velocity};

    return count;
}

i32 Tools::shotsGet(ShotInfo* out, i32 max) {
    i32 count = 0;
    for (const Weapon_Entity::Press& press : Weapon_Entity::pressesTake()) {
        if (count >= max) break;
        ShotInfo& info = out[count++];
        info = ShotInfo{};
        info.weapon = press.weapon ? press.weapon->object : nullptr;
        info.shot = press.shot;
        info.origin = press.origin;
        info.aim = press.aim;
        info.aimPoint = press.aimPoint;
        info.dir = press.dir;
        info.angle = press.angle;
        info.tilt = press.tilt;
        info.roll = press.roll;
        info.rayHits = press.rayHits;
        info.criticalBonus = press.criticalBonus;
        auto add = [&](const ShotRecordInfo& record) {
            if (info.count < i32(std::size(info.records))) info.records[info.count++] = record;
        };

        if (!press.shot) {
            for (const WeaponHit& hit : press.hits) {
                const Entity* entity = hit.entity.get();
                for (const HitEnvironment& environment : hit.environment)
                    add({nullptr, 0, -1, false, i32(i8(environment.material)), environment.position, environment.normal,
                         environment.order, 0});
                for (const DamageInfoBodyPart& bodyPart : hit.parts)
                    add({entity ? entity->object : nullptr, bodyPart.kind(), bodyPart.part(),
                         (bodyPart.flags & kInspectBodyPartFlagOne) != 0, i32(bodyPart.material), bodyPart.position,
                         bodyPart.normal, bodyPart.count, 0});
            }
        } else {
            for (const WeaponPafRecord& record : press.records)
                add({record.entity ? record.entity->object : nullptr, record.entity ? record.part.kind() : 0,
                     record.entity ? record.part.part() : -1,
                     record.entity && (record.part.flags & kInspectBodyPartFlagOne) != 0, i32(record.material),
                     record.position, record.normal, record.order, record.distance});
        }
    }

    return count;
}

void Tools::playerSurfaceGet(i32* material, f32* noiseRadius) {
    const PlayerManager* players = PlayerManager::instance();
    *material = players && players->actor() ? players->actor()->groundMaterial() : -1;
    *noiseRadius = -1.0f;
    if (const InterestManager* interests = InterestManager::instance(); interests && players && players->actor()) {
        const OBJRef* self = g_AIFunctionTable->OBJ_ObjRefGet(players->actor()->object);
        for (const auto& [priority, stimulus] : interests->stimuli())
            if (stimulus.type == kInspectStimulusAudition && stimulus.emitter == self) *noiseRadius = stimulus.radius;
    }
}

i32 Tools::stimuliGet(StimulusInfo* out, i32 max) {
    i32 count = 0;
    for (const Weapon_Entity::Stimulus& stimulus : Weapon_Entity::stimuliTake()) {
        if (count >= max) break;
        out[count++] = {stimulus.position, stimulus.type, stimulus.timer, stimulus.radius, stimulus.priority};
    }

    return count;
}

i32 Tools::pafsGet(PafInfo* out, i32 max) {
    i32 count = 0;
    for (const DamageInfo& paf : pafsTake()) {
        if (count >= max) break;
        PafInfo& info = out[count++];
        info = PafInfo{};
        info.target = paf.target ? g_AIFunctionTable->MDF_OwnerGet(paf.target) : nullptr;
        const Entity* sender = paf.sender.get();
        info.sender = sender ? sender->object : nullptr;
        info.type = paf.type;
        info.damage = paf.damage;
        info.impulse = paf.impulse;
        info.pos = paf.pos;
        info.dir = paf.dir;
        info.weaponType = paf.weaponType;
        if (!paf.parts.empty()) {
            info.partFlags = paf.parts[0].flags;
            info.partNormal = paf.parts[0].normal;
            info.partMaterial = paf.parts[0].material;
        }
    }

    return count;
}

PlayerScore Tools::playerScoreGet() {
    PlayerScore score;
    const PlayerManager* players = PlayerManager::instance();
    const Player* player = players ? players->player(0) : nullptr;

    if (!player) return score;
    score.present = true;
    score.score = player->score;
    score.kills = player->kills;
    score.deaths = player->deaths;
    for (size_t i = 0; i < kInspectWeaponCategoryCount; i++) score.xp[i] = player->weaponXp[i];

    return score;
}

}  // namespace Rabbids::Inspection
