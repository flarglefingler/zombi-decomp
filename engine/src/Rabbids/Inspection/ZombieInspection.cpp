// Tools only, not in the original DLL: what the tools read of the zombies and their spawners
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APP_CCTV.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Puppet/Outfits/enum_skin_set_manager.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Zombies/interest_manager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Zombies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"

namespace Rabbids::Inspection {

// The living zombie nearest the player (its body), for the test switches
const Puppet* Tools::nearestZombie() const {
    const BunnyActor* best = nearestZombieActor();
    return best ? best->puppet() : nullptr;
}

// ... and its actor
const BunnyActor* Tools::nearestZombieActor() const {
    const PlayerManager* m = PlayerManager::instance();
    if (!m || !m->puppet()) return nullptr;
    const Gear::Vec3 at = m->puppet()->position();
    const BunnyActor* best = nullptr;
    f32 bestD = 0.0f;

    auto consider = [&](const BunnyActor* a) {
        if (!a || !a->puppet() || !a->alive()) return;
        const Gear::Vec3 p = a->puppet()->position();
        const f32 d = (p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) + (p.z - at.z) * (p.z - at.z);
        if (!best || d < bestD) best = a, bestD = d;
    };

    for (const AI_Spawner_Template* sp : AI_Spawner_Template::allInstances())
        consider(sp->zombieObject() ? sp->zombie() : nullptr);

    // The enemy manager's live zombies too: a spawner a horde uses keeps only its last
    // (rabbids::AI_Horde)
    if (const EnemyManager* em = EnemyManager::instance())
        for (const EnemyManager::Enemy& e : em->alive())
            if (e.ref && g_AIFunctionTable->SCR_ObjRefResolve(e.ref)) consider(instanceOf<BunnyActor>(e.object));

    return best;
}

i32 Tools::zombiesGet(ZombieState* out, i32 max) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 n = 0;
    for (const AI_Spawner_Template* sp : AI_Spawner_Template::allInstances()) {
        if (n >= max) break;
        ZombieState& s = out[n++];
        s = ZombieState{};
        s.spawner = sp->object;
        s.applied = ai.OBJ_IsApply(sp->object) != 0;
        s.status = sp->status();
        s.timer = sp->timer();
        s.delay = sp->delay();
        s.zombieType = sp->tuning().zombieType;
        if (const BunnyActor* a = sp->zombieObject() ? sp->zombie() : nullptr) zombieFill(s, a);
    }

    return n;
}

bool Tools::zombieInspect(OBJ* object, ZombieState* out) {
    const BunnyActor* actor = instanceOf<BunnyActor>(object);
    if (!actor || !out) return false;
    *out = ZombieState{};
    zombieFill(*out, actor);
    out->decaying = actor->decaying();
    out->keepCadaver = actor->keepCadaver();
    if (Puppet* puppet = actor->puppet()) {
        out->decayClock = puppet->channelFloatGet(0xB, 0x1C);
        out->decayOpacity = puppet->channelFloatGet(0xB, 0x1E);
        out->decayThreshold = puppet->channelFloatGet(0xB, 0x1D);
    }

    return true;
}

i32 Tools::playerZombiesGet(ZombieState* out, i32 max) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 n = 0;
    for (const PlayerZombieSpawner* sp : PlayerZombieSpawner::allInstances()) {
        if (n >= max) break;
        ZombieState& s = out[n++];
        s = ZombieState{};
        s.spawner = sp->object;
        s.applied = ai.OBJ_IsApply(sp->object) != 0;
        if (const BunnyActor* a = sp->zombie()) zombieFill(s, a);
    }

    return n;
}

void Tools::zombieFill(ZombieState& s, const BunnyActor* a) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    {
        s.actor = a->object;
        s.actorApplies = ai.OBJ_IsApply(a->object) != 0;
        s.actorRank = i32(ai.OBJ_ApplyRankGet(a->object));
        s.health = a->health();
        s.maxHealth = a->maxHealth();
        s.registered = a->registered();
        s.speedCategory = a->speedCategory();
        if (const BunnyController* c = a->controller()) {
            s.brainState = c->machine().leaf();
            if (const BehaviourRecord* r = c->handle().record()) {
                s.behaviour = r->behaviour ? r->behaviour->id() : -1;
                s.behaviourFlags = r->flags;
                if (auto* pm = dynamic_cast<const BehaviourPathMove*>(r->behaviour.get())) {
                    s.pathOutcome = pm->outcome();
                    s.pathCrossing = pm->crossingState();
                    s.waypoint = pm->waypoint();
                }
            }

            if (const Entity* t = c->target(false)) s.target = t->object;
            s.pointValid = c->pointValid();
            s.point = c->point();
            s.pointStimulus = c->pointStimulus();
            s.phase = c->phase();
        }

        const std::string bt = a->behaviours().text();
        std::snprintf(s.behaviours, sizeof s.behaviours, "%s", bt.c_str());
        s.perceived = a->perceived();
        s.slotFlags = a->slot(0).flags;
        s.slotTimer = a->slot(0).timer;
        s.detectorRun = a->detectorRun();
        if (const Entity* b = a->bestTarget(true, true)) s.bestTarget = b->object;
        s.rage = a->rage();
        s.maxSpeed = a->maxSpeed();
        if (const BaseEnemy_Puppet* bp = a->body()) {
            s.puppetSpeedCategory = bp->speedCategory();
            s.lookAtWeight = bp->lookAtWeight();
            s.lookType = bp->target().i4C;
            if (const auto* bunny = dynamic_cast<const BunnyPuppet*>(bp)) {
                s.penetrationReach = bunny->penetrationReach();
                s.penetrationShift = bunny->penetrationShift();
            }
        }

        s.hits = a->lastHit().count;
        s.boltLootCount = a->boltLootCount();
        s.hanging = a->hanging();
        s.ropeVisible = a->ropeObject() && ai.OBJ_IsRender(a->ropeObject());
        s.underWaterCurtain = a->underWaterCurtain();
        if (const BaseEnemy_Puppet* body = a->body()) s.water = waterState(*body);
        if (const BaseEnemy_Puppet* body = a->body()) {
            s.stuckBolts = i32(body->effects().stuckProjectileCount());
            for (size_t i = 0; i < body->effects().stuckProjectileCount(); ++i) {
                if (OBJ* bolt = body->effects().stuckProjectileObject(i)) {
                    ++s.liveBolts;
                    if (ai.OBJ_IsRender(bolt)) ++s.visibleBolts;
                }
            }

            s.rainChannel = body->effects().rainChannel();
            s.rainVisible = body->effects().rainVisible();
            s.rainFxCount = body->effects().rainFxCount();
            s.curtainOn = body->effects().curtainOn();
            s.curtainFxCount = body->effects().curtainFxCount();
            if (OBJ* bolt = body->effects().stuckProjectileObject(0)) s.firstBoltPosition = bolt->posGet();
        }

        s.lastHitBone = a->lastHit().bone;
        s.lastHitDamage = a->lastHit().damage;
        s.lastHitLevel = a->lastHit().level;
        s.lastHitDown = a->lastHit().down;
        s.lastHitHeadshot = a->lastHit().headshot;
        s.lastHitBehaviour = a->lastHit().behaviour;
        s.lastHitGeneric = a->lastHit().generic;
        s.lastHitFall = a->lastHit().fall;
        s.lastHitFront = a->lastHit().front;
        s.comboLevel = a->comboLevel();
        s.comboCount = a->comboCount();
        s.finishHimEnabled = a->finishHimOffered();
        s.jammer = a->jammer();
        s.jammerDamage = a->jammerDamageTaken();
        if (auto* body = dynamic_cast<BaseEnemy_Puppet*>(a->enemyPuppet())) {
            std::string hooks;
            for (const char* h : body->effectHooksTake()) hooks += (hooks.empty() ? "" : ", ") + std::string(h);
            std::snprintf(s.effects, sizeof(s.effects), "%s", hooks.c_str());
        }

        s.timeDead = a->timeDead();
        s.cheap = a->cheap();
        s.released = a->released();
        if (const EnemyManager* em = EnemyManager::instance()) {
            s.ragdollsAwake = em->ragdolls();
            s.ragdollMax = em->ragdollMax();
            s.deadCount = u32(em->dead().size());
            s.cadaverCount = u32(em->cadavers().size());
        }

        if (Puppet* rp = a->puppet()) {
            std::string cmds;
            for (const auto& [c, v] : rp->ragdollCommandsTake()) {
                char one[32];
                std::snprintf(one, sizeof one, "%s0x%X(%.3f)", cmds.empty() ? "" : " ", u32(c), v);
                cmds += one;
            }

            std::snprintf(s.ragdollCommands, sizeof(s.ragdollCommands), "%s", cmds.c_str());
            s.ragdollFlags = rp->ragdollFlagsGet();
            rp->ragdollBodies(s);
        }

        const Puppet* p = a->puppet();
        if (!p) return;
        s.puppet = p->object;
        s.puppetApplies = ai.OBJ_IsApply(p->object) != 0;
        s.puppetRank = i32(ai.OBJ_ApplyRankGet(p->object));
        s.position = p->position();
        s.sight = p->sight();
        s.action = p->actions().action();
        s.nodeAction = p->actions().kit() ? i32(ai.ACT_NodeActionGet(p->actions().kit(), 0, p->actions().node())) : -1;
        s.category = p->categoryCurrent();
        s.groundTimer = p->groundTimer();
        s.speed = p->animationSpeed();

        if (const Shape_Manager* m = instanceOf<Shape_Manager>(p->object)) {
            s.family = m->family();
            s.outfit = m->outfit();
            s.shape = m->shapeIndex();
            s.variant = m->variantIndex();
            s.head = m->headId();
            s.accessory = m->accessoryId();
            s.headObject = m->headObject();
            s.upperObject = m->partObjectGet(4);
            s.lowerObject = m->partObjectGet(2);
            m->lookGet(&s.skinSet, &s.skinColor, &s.upBodyMat, &s.upBodyColor, &s.lowBodyMat, &s.lowBodyColor, &s.hat);
            s.upSkinSub = m->partSubGet(4, 0);
            s.upClothSub = m->partSubGet(4, 1);
            s.lowSkinSub = m->partSubGet(2, 0);
            s.lowClothSub = m->partSubGet(2, 1);
        }
    }
}

}  // namespace Rabbids::Inspection
