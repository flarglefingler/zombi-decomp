// Tools only, not in the original DLL: what the tools read of the player: its actor, puppet, camera, weapons, shots, stimuli and score
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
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
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/enum_color_manager.h"
#include "Rabbids/Managers/enum_skin_set_manager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/Shape_Manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/PlayerZombieSpawner.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/StringStruct.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids::Inspection {

// A puppet's water fields (docs/gameplay/water.md 3)
WaterState waterState(const Puppet& p) {
    WaterState w;
    w.inWater = p.inWater();
    w.deep = p.deepWaterFlag();
    w.depth = p.waterDepth();
    w.level = p.waterLevel();
    w.material = p.waterMaterial();
    w.ripple = p.rippleHeld();
    w.deadRipple = p.deadRippleHeld();

    return w;
}

bool Tools::playerSpawned() {
    const PlayerManager* m = PlayerManager::instance();
    return m && m->spawned();
}

void Tools::aimSnapVector(const AimSnapCase& c, f32 out[2]) {
    std::array<AimingHelper::SnapBone, 4> bones;
    for (size_t k = 0; k < bones.size(); k++) {
        bones[k].id = c.boneId[k];
        bones[k].factor = c.boneFactor[k];
        bones[k].position = c.bonePosition[k];
    }

    Gear::Vec2 yawPitch;
    AimingHelper::snapVectorOf(&yawPitch, {c.point[0], c.point[1]}, c.view, bones, c.offsets, c.frame);
    out[0] = yawPitch.x;
    out[1] = yawPitch.y;
}

PlayerObjects Tools::playerObjectsGet() {
    PlayerObjects o;
    if (const PlayerManager* m = PlayerManager::instance(); m && m->actor()) {
        o.actor = m->actor()->object;
        o.puppet = m->puppet() ? m->puppet()->object : nullptr;  // (none until its spawn)
        o.camera = m->camera()->object;
    }

    return o;
}

SurvivorLook Tools::survivorLookGet() {
    SurvivorLook s;
    Universe* universe = Universe::instance();
    const SaveManager* saves = universe ? &universe->saves() : nullptr;
    const PlayerManager* pm = PlayerManager::instance();
    const PlayableActor* actor = pm ? pm->actor() : nullptr;

    if (saves) {
        s.index = saves->survivorIndex();
        s.family = saves->family();
        s.outfit = saves->kind();
        s.voiceIndex = saves->voice();
        if (const CharactersCyclingManager* ccm = CharactersCyclingManager::instance()) {
            s.voiceBank = ccm->soundBankWog(s.outfit, s.voiceIndex);
            if (const ai::Model* bank = ccm->soundBankObject(); bank && bank->object)
                s.boundVoiceObject = bank->object->saveKeyGet();
        }
    }

    if (actor) {
        s.first = actor->puppetContextObject(0);
        s.third = actor->puppetContextObject(1);
        if (const Shape_Manager* shapes = s.first ? instanceOf<Shape_Manager>(s.first) : nullptr) {
            s.arms = shapes->partObjectGet(4);
            i32 upMat, upColor, lowMat, lowColor;
            bool hat;
            shapes->lookGet(&s.firstSkinSet, &s.firstSkinColor, &upMat, &upColor, &lowMat, &lowColor, &hat);
            if (const CharactersCyclingManager* ccm = CharactersCyclingManager::instance()) {
                if (const EnumSkinSetManager* sets = ccm->skinSets())
                    if (const EnumSkinSetManager::SkinSet* set = sets->find(s.firstSkinSet))
                        s.firstSkinHead = set->head;
                if (const EnumColorManager* colors = ccm->colorManager(); colors && s.firstSkinColor)
                    s.firstSkinRgba = colors->color(s.firstSkinColor);
            }
        }

        if (const Shape_Manager* shapes = s.third ? instanceOf<Shape_Manager>(s.third) : nullptr) {
            s.head = shapes->headObject();
            s.accessory = shapes->accessoryObject();
            s.upper = shapes->partObjectGet(4);
            s.lower = shapes->partObjectGet(2);
            s.headId = shapes->headId();
            s.accessoryId = shapes->accessoryId();
            i32 upMat, upColor, lowMat, lowColor;
            bool hat;
            shapes->lookGet(&s.skinSet, &s.skinColor, &upMat, &upColor, &lowMat, &lowColor, &hat);
        }
    }

    if (pm) {
        s.cine = pm->cinePlayerObject();
        s.cineBagLevel = pm->cineBackpackLevel();
        if (const Shape_Manager* shapes = s.cine ? instanceOf<Shape_Manager>(s.cine) : nullptr) {
            s.cineHead = shapes->headObject();
            s.cineAccessory = shapes->accessoryObject();
            s.cineHeadId = shapes->headId();
            s.cineBag = shapes->partObjectGet(8);
            s.cineUpper = shapes->partObjectGet(4);
            s.cineLower = shapes->partObjectGet(2);
            s.cineBagVisible = s.cineBag && s.cineBag->controlRenderGet();
        }
    }

    const GameFlow* flow = GameFlow::instance();
    const SaveManager::LastZombie* record = saves && flow ? saves->lastZombieForMap(flow->mapId()) : nullptr;
    if (record) {
        s.corpseInfected = record->infected;
        s.corpseBagLevel = record->backpackLevel;
        for (const PlayerZombieSpawner* sp : PlayerZombieSpawner::allInstances())
            if (const BunnyActor* corpse = sp->zombie()) {
                if (const Puppet* body = corpse->puppet()) {
                    s.corpse = body->object;
                    if (const Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) {
                        s.corpseHead = shapes->headObject();
                        s.corpseAccessory = shapes->accessoryObject();
                        s.corpseUpper = shapes->partObjectGet(4);
                        s.corpseLower = shapes->partObjectGet(2);
                        s.corpseHeadId = shapes->headId();
                        i32 upMat, upColor, lowMat, lowColor;
                        bool hat;
                        shapes->lookGet(&s.corpseSkinSet, &s.corpseSkinColor, &upMat, &upColor, &lowMat, &lowColor,
                                        &hat);
                        s.corpseBag = shapes->partObjectGet(8);
                        s.corpseTorch = shapes->torchObjectGet();
                        s.corpseBagVisible = s.corpseBag && s.corpseBag->controlRenderGet();
                        s.corpseTorchVisible = s.corpseTorch && s.corpseTorch->controlRenderGet();
                    }
                }

                break;
            }
    }

    return s;
}

bool Tools::actionHeld(u32 action) {
    const PlayerManager* m = PlayerManager::instance();
    return m && m->held(action);
}

PlayerState Tools::playerStateGet() {
    PlayerState s;
    const PlayerManager* m = PlayerManager::instance();
    if (!m || !m->actor() || !m->puppet()) return s;  // (no puppet until the actor's spawn)
    const PlayableActor& a = *m->actor();
    const HumanPuppet& p = *m->puppet();

    // (the first-person puppet's own readings: the roll, the air and landing times)
    const HumanPuppetFPS* f = p.puppetOfType(1);
    s.behaviour = a.controllerState();
    s.gait = p.gait();
    s.pitch = p.pitch();
    s.stamina = a.stamina();
    s.staminaLow = a.staminaLow();
    s.breathItem = a.breathSounds().item;
    s.breathInstance = a.breathSounds().instances.empty() ? 0 : a.breathSounds().instances[0];
    s.wallBumped = a.wallBumped();
    s.anxiousItem = a.anxiousSounds().item;
    s.anxiousInstance = a.anxiousSounds().instances.empty() ? 0 : a.anxiousSounds().instances[0];
    s.roll = f ? f->roll() : 0.0f;
    s.handIkRuns = f ? f->handIkRuns() : 0;
    s.handIkGap = f ? f->handIkGap() : 0.0f;
    s.groundTimer = p.groundTimer();
    s.airTime = f ? f->airTime() : 0.0f;
    s.landingTime = f ? f->landingTime() : 0.0f;

    {
        const PlayerController& c = a.controller();
        s.lookYaw = c.look().x;
        s.lookPitch = c.look().y;
        s.yawRate = c.yawRate();
        s.pitchRate = c.pitchRate();
        s.assistStrength = c.assist();
        s.assistBlend = c.assistBlend();
        s.assistStrafe = c.strafe();
        s.assistTurnFactor = c.turnFactor();
        s.assistSnapTimer = c.snapTimer();
        s.assistSnapOn = c.snapOn();
        if (const AimingHelpManager* m = AimingHelpManager::instance()) {
            s.assistHelpers = i32(m->helperCount());
            if (const AimingHelper* t = m->best()) {
                s.assistTarget = true;
                s.assistDistance = t->distance();
                s.assistRatio = t->ratio();
            }
        }
    }

    s.torchOn = a.flashLightOn();
    s.torchHighBeam = a.flashLightHighBeam();
    s.torchBattery = a.flashLightBattery();
    s.torchFactor = a.flashLightFactor();
    s.cinematicLocksInputs = m->cinematicLocksInputs();
    s.thirdPerson = a.flashLightThirdPerson();
    s.actionSet = m->actionSet();
    s.action = p.actions().action();
    s.shakeCount = i32(a.shakeCount());
    s.shakeAction = a.shakeFront();
    s.hitMarks = i32(a.hitMarkCount());
    s.hitCopies = i32(a.hitMarkCopyCount());
    s.vomiting = a.vomiting();
    s.vomitTime = a.vomitTime();
    if (const CAM_PlayableActorCamera* camera = a.camera(); camera && camera->object) {
        const ai::AIFunctionTable& table = *g_AIFunctionTable;
        if (MDF* kit = table.OBJ_MDFGet(camera->object, 0xF, 0)) s.cameraKitAction = i32(table.ACT_CurGet(kit));
    }

    s.puppetKind = p.kind();
    s.puppetViews = p.viewportMask() & 0xF;
    s.animSpeed = p.animationSpeed();
    if (const Hud* hud = gameHud()) {
        std::string prompt;
        for (size_t i = 0; i < 4; i++)
            if (!hud->slot(i).empty()) prompt += (prompt.empty() ? "" : " / ") + hud->slot(i);
        std::snprintf(s.prompt, sizeof(s.prompt), "%s", prompt.c_str());
    }

    const InteractiveObjectsManager* iom = nullptr;
    if (const AIManager* am = AIManager::instance(); am && am->interactiveObjects()) {
        iom = am->interactiveObjects();
        s.selectedObject = iom->selection(0).object;
    }

    const PlayableActor& actor = *m->actor();

    // (+0xE40 stays after its interaction; a pickup's template goes with its object, so it's read
    // only while it's alive)
    if (const InteractiveTemplate* t = actor.currentTemplate(); t && actor.currentTemplateAlive())
        s.interactionObject = t->object;
    if (const CrouchArea* c = actor.crouchArea()) s.crouchAreaObject = c->object;
    std::snprintf(s.behaviours, sizeof(s.behaviours), "%s", actor.behaviours().text().c_str());
    if (const Puppet* main = const_cast<HumanPuppet&>(p).puppetOfKind(0)) s.water = waterState(*main);
    s.water.lens = actor.waterScreenOn();
    s.water.lensTime = actor.waterScreenTime();
    s.health = actor.health();
    s.maxHealth = actor.maxHealth();
    s.dead = actor.dead();
    s.heartbeatItem = actor.heartbeatSounds().item;
    s.aiming = actor.aiming();
    s.actionSpeed = p.actions().speed();

    auto weapon = [&](const Weapon_Entity* w, OBJ*& o, i32& state, i32& action, u32& shots, u32& reached) {
        if (!w) return;
        o = w->object;
        state = w->machine().leaf();
        action = w->puppet() ? w->puppet()->actions().action() : -1;
        shots = w->successfulShots();
        reached = w->entitiesHit();
        if (const auto* h = dynamic_cast<const Weapon_Entity_HandToHand*>(w); h && h->lastSweep().valid) {
            const auto& sw = h->lastSweep();
            s.sweep = true;
            s.sweepAxis = sw.axis;
            s.sweepCentre = sw.centre;
            s.sweepDirection = sw.direction;
            s.sweepRadius = sw.radius;
            s.sweepHalfLength = sw.halfLength;
            s.sweepLength = sw.length;
            s.sweepHits = sw.hits;
        }
    };

    weapon(actor.frontKick(), s.kickObject, s.kickState, s.kickPuppetAction, s.kickShots, s.kickEntitiesHit);
    weapon(actor.weaponInUse(), s.weaponObject, s.weaponState, s.weaponPuppetAction, s.weaponShots,
           s.weaponEntitiesHit);
    if (const Weapon_Entity* w = actor.weaponInUse(); w && w->puppet()) s.weaponPuppetObject = w->puppet()->object;
    if (const Weapon_Entity* w = actor.weaponInUse())
        if (const auto* wp = dynamic_cast<const Weapon_Puppet*>(w->puppet())) {
            for (int i = 0; i < 4; i++) s.weaponCartridges[i] = wp->cartridge(i);
            s.weaponCartridgeLeftShown = wp->leftShown();
            s.weaponCartridgeRightShown = wp->rightShown();
        }

    if (const Weapon_Entity* w = actor.weaponInUse(); w && w->computePafOnShoot()) {
        s.weaponFireArm = true;
        s.weaponClip = w->clip();
        s.weaponClipCapacity = w->clipCapacity();
        s.weaponCategory = w->handlingCategory();
        s.weaponLevel = actor.player() ? i32(actor.player()->weaponLevel(u32(w->handlingCategory()))) : 0;
        s.weaponReserve = w->reserve();
        s.weaponFlags = actor.weaponFlags();
        s.reloadRequested = actor.reloadRequested();
        if (const HumanPuppetFPS* fp = actor.puppet() ? actor.puppet()->puppetOfType(1) : nullptr) {
            s.recoilGauge = fp->recoilGaugeNow();
            s.recoilGaugeAtShot = fp->recoilGaugeAtShot();
            s.recoilPitch = fp->recoilPitch();
            s.recoilYaw = fp->recoilYaw();
        }
    }

    return s;
}

i32 Tools::bulletsGet(BulletInfo* out, i32 max) {
    i32 n = 0;
    for (const Projectile_Base::Event& e : Projectile_Base::eventsTake())
        if (n < max)
            out[n++] = {
                e.flight ? 2 : (e.impact ? 1 : 0), e.object, e.position, e.dir, e.speed, e.life, e.order, e.velocity};

    return n;
}

i32 Tools::shotsGet(ShotInfo* out, i32 max) {
    i32 n = 0;
    for (const Weapon_Entity::Press& p : Weapon_Entity::pressesTake()) {
        if (n >= max) break;
        ShotInfo& i = out[n++];
        i = ShotInfo{};
        i.weapon = p.weapon ? p.weapon->object : nullptr;
        i.shot = p.shot;
        i.origin = p.origin;
        i.aim = p.aim;
        i.aimPoint = p.aimPoint;
        i.dir = p.dir;
        i.angle = p.angle;
        i.tilt = p.tilt;
        i.roll = p.roll;
        i.rayHits = p.rayHits;
        i.criticalBonus = p.criticalBonus;
        auto add = [&](const ShotRecordInfo& r) {
            if (i.count < i32(std::size(i.records))) i.records[i.count++] = r;
        };

        if (!p.shot) {
            for (const WeaponHit& h : p.hits) {
                const Entity* e = h.entity.get();
                for (const HitEnvironment& env : h.environment)
                    add({nullptr, 0, -1, false, i32(i8(env.material)), env.position, env.normal, env.order, 0});
                for (const DamageInfoBodyPart& bp : h.parts)
                    add({e ? e->object : nullptr, bp.kind(), bp.part(), (bp.flags & 1) != 0, i32(bp.material),
                         bp.position, bp.normal, bp.count, 0});
            }
        } else {
            for (const WeaponPafRecord& r : p.records)
                add({r.entity ? r.entity->object : nullptr, r.entity ? r.part.kind() : 0, r.entity ? r.part.part() : -1,
                     r.entity && (r.part.flags & 1) != 0, i32(r.material), r.position, r.normal, r.order, r.distance});
        }
    }

    return n;
}

void Tools::playerSurfaceGet(i32* material, f32* noiseRadius) {
    const PlayerManager* m = PlayerManager::instance();
    *material = m && m->actor() ? m->actor()->groundMaterial() : -1;
    *noiseRadius = -1.0f;
    if (const InterestManager* im = InterestManager::instance(); im && m && m->actor()) {
        const OBJRef* self = g_AIFunctionTable->OBJ_ObjRefGet(m->actor()->object);
        for (const auto& [priority, s] : im->stimuli())
            if (s.type == 0x10 && s.emitter == self) *noiseRadius = s.radius;
    }
}

i32 Tools::stimuliGet(StimulusInfo* out, i32 max) {
    i32 n = 0;
    for (const Weapon_Entity::Stimulus& st : Weapon_Entity::stimuliTake()) {
        if (n >= max) break;
        out[n++] = {st.position, st.type, st.timer, st.radius, st.priority};
    }

    return n;
}

i32 Tools::pafsGet(PafInfo* out, i32 max) {
    i32 n = 0;
    for (const DamageInfo& paf : pafsTake()) {
        if (n >= max) break;
        PafInfo& i = out[n++];
        i = PafInfo{};
        i.target = paf.target ? g_AIFunctionTable->MDF_OwnerGet(paf.target) : nullptr;
        const Entity* sender = paf.sender.get();
        i.sender = sender ? sender->object : nullptr;
        i.type = paf.type;
        i.damage = paf.damage;
        i.impulse = paf.impulse;
        i.pos = paf.pos;
        i.dir = paf.dir;
        i.weaponType = paf.weaponType;
        if (!paf.parts.empty()) {
            i.partFlags = paf.parts[0].flags;
            i.partNormal = paf.parts[0].normal;
            i.partMaterial = paf.parts[0].material;
        }
    }

    return n;
}

PlayerScore Tools::playerScoreGet() {
    PlayerScore out;
    const PlayerManager* pm = PlayerManager::instance();
    const Player* gp = pm ? pm->player(0) : nullptr;

    if (!gp) return out;
    out.present = true;
    out.score = gp->score;
    out.kills = gp->kills;
    out.deaths = gp->deaths;
    for (size_t i = 0; i < 6; i++) out.xp[i] = gp->weaponXp[i];

    return out;
}

}  // namespace Rabbids::Inspection
