// EnemyManager.cpp: the manager of all the zombies (see EnemyManager.h). rabbids::EnemyManager (registration
// 0x10293ED0) lists the zombies alive, dead and cadavers, rates each one every frame (calm, aware, attacking, dead),
// drives the music's stress and the threat sound parameters from the rating, sorts and retires the cadavers, and
// answers the level scripts' questions (EnemiesZombiSeePlayer...) in the script methods at the end of the file.
// Was: enemy_manager.cpp, enemy_manager_methods.cpp (wave 4.2; the methods' part is last, as it was a file of its own).
// Specified in docs/gameplay/zombies.md 3.2 and 5.9, docs/formats/motion.md 5.3 and 5.4.

#include "Rabbids/Bunnies/EnemyManager.h"

#include <algorithm>
#include <cstdio>

#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/UserInterface/Menus/debug_text.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Triggers/methods.h"

namespace Rabbids {

namespace {

// The component classes asked of OBJ_MDFGet.
constexpr i64 kModelModifierType = 0x45;  // an object's AI modifier, the enemy's model (0x10291350)
constexpr i64 kZoneModifierType = 0x13;  // a zone object's ZDE modifier, class 19 (0x10292A50)

// The water-curtain zones (0x10292A50): the objects of the level's list 7, at most 0xFF counted.
constexpr i64 kZoneListId = 7;
constexpr i64 kZoneCountMask = 0xFF;

// The rating of an enemy (Enemy::state, rated by the update 0x10292D70).
constexpr i32 kStateCalm = 0;
constexpr i32 kStateAware = 1;  // also the state at the registration
constexpr i32 kStateAttacking = 2;
constexpr i32 kStateDead = 3;

// The entity type (Entity::type, +0x54 m_type) of the zombies, whose count the update keeps (0x10292D70).
constexpr i32 kZombieEntityType = 9;

// The stimulus type of the interest manager's last-known-position emit (ActorDetector.cpp has the same constant):
// a zombie whose detector perceives it is aware (0x10292D70).
constexpr u32 kStimulusLastKnownPosition = 0x2000;

// The global sound parameters of instance 0 that the update sets (0x10292D70): globals 1 to 3.
constexpr u32 kParamNearestThreat = 0x97;  // global 1: the nearest threat's distance
constexpr u32 kParamZombiesAlive = 0x98;  // global 2: the alive registered
constexpr u32 kParamThreats = 0x99;  // global 3: the aware or attacking in range

// The music switches the update sets (0x10292D70).
constexpr i32 kSwitchMusicState = 7;  // MC_State: 1 Stress, 0 Normal
constexpr i32 kSwitchWeaponLevel = 9;  // Weapon_Level: the handling level of player 0's weapon

// The nearest threat's distance when there is none, and the easing back to it (0x10292D70).
constexpr f32 kNoThreatDistance = 100.0f;
constexpr f32 kThreatEaseDelay = 3.0f;  // the seconds without a threat before the parameter eases back
constexpr f32 kThreatEaseRate = 0.8f;  // the easing's factor per second
constexpr f32 kThreatHeightMax = 2.0f;  // a threat's height difference to player 0 at most, to be the nearest

// The distance a cheap cadaver is scaled by when the cadavers are sorted (0x10291710).
constexpr f32 kCheapDistanceFactor = 1.1f;

// The `float max` the decompiler shows (3.402822e+38, not FLT_MAX exactly) of the nearest-actor search (0x10291FC0).
constexpr f32 kNoActorDistance = 3.402822e+38f;

// The room entitiesOfType makes in its list (0x10291E90).
constexpr size_t kEntitiesOfTypeReserve = 4;

// The weather states that rain (WeatherManager: 1 light, 2 heavy) are the channels the enemies' rain effect takes;
// any other channel is a material channel of the puppet (0x10292900).
constexpr i32 kWeatherChannelLightRain = 1;
constexpr i32 kWeatherChannelHeavyRain = 2;

// The regions a weather channel switches: all of them (0x1027B550's mask, 0x10292900).
constexpr u32 kAllRegions = 0x7F;

// The defaults of the reflected fields (the constructor 0x10293E60).
constexpr f32 kDefaultStressMusicZombieDistance = 30.0f;
constexpr u32 kDefaultMaxCadaverCount = 8;
constexpr u32 kDefaultMaxNonCheapCadaverCount = 2;

// The Universe's m_DebugMode_EnemyCount text (0x10292D70's tail): its buffer, colour and the two lines' places.
constexpr size_t kDebugTextSize = 160;
constexpr u32 kDebugTextColor = 0xFFFFFFFF;
constexpr f32 kDebugTextX = 0.01f;
constexpr f32 kDebugTextEnemiesY = 0.1f;
constexpr f32 kDebugTextRagdollsY = 0.14f;

}  // namespace

void EnemyManager::zonesRebuild() {
    // 0x10292A50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zones_.clear();

    const i64 count = ai.LST_ObjectNbGet(kZoneListId, 0) & kZoneCountMask;
    for (i64 i = 0; i < count; ++i) {
        OBJ* object = ai.LST_ObjectGet(kZoneListId, 0, i, 0);
        zones_.push_back({object ? ai.OBJ_ObjRefGet(object) : nullptr,
                          object ? ai.OBJ_MDFGet(object, kZoneModifierType, 0) : nullptr});
    }
}

bool EnemyManager::inZone(Gear::Vec3 position) const {
    // 0x10291840: the first zone whose object lives, with a zone that holds the position
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    for (const Zone& zone : zones_) {
        if (zone.ref && ai.SCR_ObjRefResolve(zone.ref) && zone.zde && ai.ZDE_OverlapBvPos(zone.zde, &position) != 0)
            return true;
    }

    return false;
}

void EnemyManager::actorsWithin(Gear::Vec3 position, f32 range, std::vector<Entity*>& out) const {
    // 0x10291D10
#pragma clang fp contract(off)
    out.clear();
    const f32 rangeSquared = range * range;

    for (const Enemy& enemy : alive_) {
        if (!enemy.modifier) continue;

        auto* actor = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier));
        if (!actor) continue;

        const Gear::Vec3 actorPosition = actor->object->posGet();
        const f32 distanceSquared = (position.x - actorPosition.x) * (position.x - actorPosition.x) +
                                    (position.y - actorPosition.y) * (position.y - actorPosition.y);

        if (distanceSquared < rangeSquared) out.push_back(actor);
    }
}

void EnemyManager::entitiesOfType(i32 type, std::vector<Entity*>& out) const {
    // 0x10291E90
    out.clear();
    out.reserve(kEntitiesOfTypeReserve);

    for (const Enemy& enemy : alive_) {
        if (!enemy.modifier) continue;

        auto* entity = dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(enemy.modifier));
        if (entity && entity->type() == type) out.push_back(entity);
    }
}

void EnemyManager::deadActorsAppend(std::vector<Entity*>& out) const {
    // 0x10291550
    for (const Enemy& enemy : dead_) {
        if (!enemy.modifier) continue;

        if (auto* actor = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier))) out.push_back(actor);
    }
}

void EnemyManager::cadaverActorsAppend(std::vector<Entity*>& out) const {
    // 0x10291480
    for (const Enemy& enemy : cadavers_) {
        if (!enemy.modifier) continue;

        if (auto* actor = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier))) out.push_back(actor);
    }
}

Entity* EnemyManager::nearest(Gear::Vec3 position, f32* distance, bool /*any*/) const {
    // 0x10291FC0 (vt+0x10C: the registered zombies' 0x1000B910 is false, so `any` changes nothing)
#pragma clang fp contract(off)
    Entity* best = nullptr;
    f32 bestDistanceSquared = kNoActorDistance;

    for (const Enemy& enemy : alive_) {
        if (!enemy.modifier) continue;

        auto* actor = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier));
        if (!actor) continue;

        const Gear::Vec3 actorPosition = actor->object->posGet();
        const f32 distanceSquared = (position.y - actorPosition.y) * (position.y - actorPosition.y) +
                                    (position.x - actorPosition.x) * (position.x - actorPosition.x);

        if (distanceSquared < bestDistanceSquared) {
            bestDistanceSquared = distanceSquared;
            best = actor;
        }
    }

    *distance = best ? std::sqrt(bestDistanceSquared) : kNoActorDistance;
    return best;
}

EnemyManager::EnemyManager(const reflx::View& values) {
    // 0x10293E60 (0x10293ED0's field this code reads)
    stressDistance_ = values.f32Field("ms_StressMusicZombieDistance").value_or(kDefaultStressMusicZombieDistance);
    maxCadavers_ = values.u32Field("ms_MaxCadaverCount").value_or(kDefaultMaxCadaverCount);
    maxNonCheapCadavers_ = values.u32Field("ms_MaxNonCheapCadaverCount").value_or(kDefaultMaxNonCheapCadaverCount);
}

void EnemyManager::cadaversSort() {
    // 0x1028FD60's insertion: an entry before the first goes first, else it moves down while it
    // comes before its predecessor
#pragma clang fp contract(off)
    PlayerManager* playerManager = PlayerManager::instance();

    const auto before = [&](const Enemy& first, const Enemy& second) {
        // 0x10291710
        const auto* firstActor =
            first.modifier ? dynamic_cast<const Actor*>(g_ai_EngineInterface->modelGet(first.modifier)) : nullptr;
        const auto* secondActor =
            second.modifier ? dynamic_cast<const Actor*>(g_ai_EngineInterface->modelGet(second.modifier)) : nullptr;

        if (!firstActor || !secondActor) return true;

        f32 firstDistance = 0.0f, secondDistance = 0.0f;
        if (playerManager) {
            playerManager->nearestPlayer(firstActor->object->posGet(),
                                         &firstDistance);  // 0x102DB110 (FLT_MAX without one)
            playerManager->nearestPlayer(secondActor->object->posGet(), &secondDistance);
        }

        if (firstActor->cheap()) firstDistance = firstDistance * kCheapDistanceFactor;
        if (secondActor->cheap()) secondDistance = secondDistance * kCheapDistanceFactor;

        return firstDistance < secondDistance;
    };

    for (size_t i = 1; i < cadavers_.size(); i++) {
        Enemy inserted = cadavers_[i];

        if (before(inserted, cadavers_[0])) {
            for (size_t k = i; k > 0; k--) cadavers_[k] = cadavers_[k - 1];
            cadavers_[0] = inserted;
            continue;
        }

        size_t k = i;
        while (before(inserted, cadavers_[k - 1])) {
            cadavers_[k] = cadavers_[k - 1];
            k--;
        }

        cadavers_[k] = inserted;
    }
}

void EnemyManager::cadaversUpdate() {
    // 0x10292D70 from 0x1029361A. (The debug display's names, DAT_10379E8C +0x1080, and texts aren't
    // mirrored)
    const auto actorOf = [](const Enemy& enemy) -> Actor* {
        return enemy.modifier ? dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier)) : nullptr;
    };

    // The dead whose death is over become cadavers; those without an actor are dropped
    for (auto it = dead_.begin(); it != dead_.end();) {
        Actor* actor = actorOf(*it);
        if (!actor) {
            it = dead_.erase(it);
            continue;
        }

        if (actor->deathOver()) {  // vt+0x18C
            cadavers_.push_back(*it);
            it = dead_.erase(it);
            continue;
        }

        ++it;
    }

    cadaversSort();

    // The cadavers past the maximum are released; the others are made cheap while enough stay full
    u32 keptCount = 0, fullCount = 0;
    for (auto it = cadavers_.begin(); it != cadavers_.end();) {
        Actor* actor = actorOf(*it);
        if (!actor) {
            it = cadavers_.erase(it);
            continue;
        }

        if (maxCadavers_ <= keptCount) {
            actor->corpseSet(false);  // vt+0x1A0(0)
            actor->releasedSet(true);  // 0x10254CB0
            it = cadavers_.erase(it);
            continue;
        }

        keptCount++;
        const bool cheap = actor->cheapAllowed() && maxNonCheapCadavers_ <= fullCount;  // 0x10254F20
        actor->corpseSet(cheap);  // vt+0x1A0
        if (!cheap) fullCount++;

        // 0x10293864: only versus play retires a cadaver by m_AutoDeathTimer.
        const GameFlow* flow = GameFlow::instance();
        if (flow && (flow->flags() & GameFlow::kFlagMultiplayer) && actor->autoDeathOver()) {
            actor->corpseSet(false);
            actor->releasedSet(true);
            it = cadavers_.erase(it);
            continue;
        }

        ++it;
    }

    cadaversFull_ = fullCount;
}

void EnemyManager::countsDisplay() const {
    // 0x10292D70's tail, with m_DebugMode_EnemyCount (+0x1080): the game's text displayer
    // (BasicGlobal.m_TextDisplayer, 0x1014F8E0) shows "Enemies alive=%d dead=%d cadaver=%d//%d
    // (non-cheap=%d//%d)\nRagdolls=%d//%d" at (0.01, 0.1). [I] The text displayer isn't mirrored: the
    // developer features' text printer draws it
    char text[kDebugTextSize];

    std::snprintf(text, sizeof(text), "Enemies alive=%u dead=%u cadaver=%u//%u (non-cheap=%u//%u)", u32(alive_.size()),
                  u32(dead_.size()), u32(cadavers_.size()), maxCadavers_, cadaversFull_, maxNonCheapCadavers_);
    DebugText::print(kDebugTextX, kDebugTextEnemiesY, kDebugTextColor, text);

    std::snprintf(text, sizeof(text), "Ragdolls=%u//%u", ragdolls_, ragdollMax_);
    DebugText::print(kDebugTextX, kDebugTextRagdollsY, kDebugTextColor, text);
}

void EnemyManager::managerUpdate(f32 dt) {
    // 0x10292D70. [I] Not mirrored: the Freaks' preload (+0x23C, +0x294: the data's 13 references are
    // null), the many-enemies latch (+0x128: set above 7 alive, cleared once all are dead; nothing reads it, a
    // scan of the DLL finds no other reader in the class), the debug texts
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // Player 0, when it plays: the zones' curtain is told whether it stands in one
    Gear::Vec3 playerPosition{};
    PlayerManager* playerManager = PlayerManager::instance();
    Player* player0 = playerManager ? playerManager->slot(0) : nullptr;
    const bool player0Active = player0 && player0->state == 0 && player0->actor;  // 0x102DB610

    if (player0Active) {
        playerPosition = player0->actor->object->posGet();
        player0->actor->underWaterCurtainSet(inZone(playerPosition));  // +0x310 (0x10291840)
    }

    // Rate every enemy of the alive list
    maxState_ = 0;
    f32 nearestDistance = kNoThreatDistance;
    i32 threatCount = 0;

    for (auto it = alive_.begin(); it != alive_.end();) {
        Enemy& enemy = *it;
        enemy.state = kStateDead;

        OBJ* object = enemy.ref ? ai.SCR_ObjRefResolve(enemy.ref) : nullptr;
        if (!object) {
            if (typeCounts_[kZombieEntityType] > 0) typeCounts_[kZombieEntityType]--;
            it = alive_.erase(it);
            continue;
        }

        enemy.position = object->posGet();
        Actor* actor = enemy.modifier ? dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier)) : nullptr;

        // Under a water curtain (+0x310, 0x10291840 at the entry's position): tested while alive
        // (+0x1B4 > 0), or dead while the main puppet (vt+0x94(0)) isn't of category 2 (0x102720B0);
        // else not
        if (actor) {
            Puppet* mainPuppet = actor->puppet() ? actor->puppet()->puppetOfKind(0) : nullptr;
            actor->underWaterCurtainSet((actor->alive() || (mainPuppet && !mainPuppet->category(2))) &&
                                        inZone(enemy.position));
        }

        // Alive, or (vt+0x180: a BunnyActor's 0x10098320) a jammer whose death isn't handled yet
        const auto* bunny = dynamic_cast<const BunnyActor*>(actor);
        if (actor && (actor->alive() || (bunny && bunny->jammerAlive()))) {
            auto* detector = dynamic_cast<ActorDetector*>(actor);
            enemy.state =
                (!detector || detector->hasTarget(true) || detector->perceived() == kStimulusLastKnownPosition)
                    ? kStateAware
                    : kStateCalm;

            // 0x10097A00: attacking (2) while the controller holds the player's grabber slot
            if (auto* bunnyActor = dynamic_cast<BunnyActor*>(actor); bunnyActor && bunnyActor->attacking())
                enemy.state = kStateAttacking;
        }

        // (+0x12C, the followed zombie's actor, compared by its address: [I] here also by its
        // reference, so a freed one's address reused isn't it, T178)
        const bool followed = tracked_ && actor && actor->object == tracked_ && trackedLive();
        if (followed) trackedState_ = enemy.state;

        // A dead one leaves the alive list for the dead
        if (enemy.state == kStateDead) {
            if (typeCounts_[kZombieEntityType] > 0) typeCounts_[kZombieEntityType]--;
            dead_.push_back(enemy);
            it = alive_.erase(it);
            continue;
        }

        // (+0xE2C m_removeFromMusicSystem: the tuning's, 0 for the subway's spawners)
        const f32 x = enemy.position.x - playerPosition.x, y = enemy.position.y - playerPosition.y,
                  z = enemy.position.z - playerPosition.z;
        const f32 distance = std::sqrt(y * y + x * x + z * z);

        if (stressDistance_ <= distance) {
            // Out of the stress range: the followed zombie is let go
            if (followed) {
                tracked_ = nullptr;
                trackedRef_ = nullptr;
                trackedState_ = 0;
            }
        } else if (enemy.state == kStateAware || enemy.state == kStateAttacking) {
            // An aware or attacking zombie in range: the one followed, a threat
            tracked_ = actor ? actor->object : nullptr;
            trackedRef_ = tracked_ ? ai.OBJ_ObjRefGet(tracked_) : nullptr;
            maxState_ = maxState_ < enemy.state ? enemy.state : maxState_;  // MTH_IntMax
            threatCount++;
            if (distance < nearestDistance && std::fabs(enemy.position.z - playerPosition.z) <= kThreatHeightMax)
                nearestDistance = distance;
        }

        ++it;
    }

    threats_ = threatCount;
    calm_ = maxState_ == 0 ? calm_ + dt : 0.0f;

    // Global 1 (0x97): the nearest threat, eased back to 100 after 3 s without one
    if (nearestDistance < kNoThreatDistance) {
        g_slib_ai->instanceParamSet(0, kParamNearestThreat, nearestDistance);
        sinceThreat_ = 0.0f;
        eased_ = nearestDistance;
    } else {
        sinceThreat_ = sinceThreat_ + dt;

        if (kThreatEaseDelay <= sinceThreat_) {
            f32 easeFactor = kThreatEaseRate * dt;

            // clamp(0, 1) as the DLL's nested select (an if chain compiles to other instructions)
            easeFactor = easeFactor < 0.0f ? 0.0f : (1.0f < easeFactor ? 1.0f : easeFactor);

            eased_ = eased_ + (kNoThreatDistance - eased_) * easeFactor;
            g_slib_ai->instanceParamSet(0, kParamNearestThreat, eased_);
        }
    }

    g_slib_ai->instanceParamSet(0, kParamZombiesAlive, f32(alive_.size()));  // global 2: the alive registered
    g_slib_ai->instanceParamSet(0, kParamThreats, f32(threatCount));  // global 3: the threats
    g_slib_ai->switchSet(nullptr, kSwitchMusicState, threatCount != 0 ? 1 : 0);  // MC_State: 1 Stress, 0 Normal

    // Weapon_Level (switch 9): the handling level (0x1019ABE0, the game player's kills in the weapon's
    // category) of the weapon player 0's actor holds (+0xDE0, category +0x5A4), else 0
    u32 weaponLevel = 0;
    if (player0Active) {
        if (const Weapon_Entity* weapon = player0->actor->weaponInHand()) {
            if (const Player* gamePlayer = player0->actor->player())
                weaponLevel = gamePlayer->weaponLevel(u32(weapon->handlingCategory()));
        }
    }

    g_slib_ai->switchSet(nullptr, kSwitchWeaponLevel, i32(weaponLevel));

    cadaversUpdate();

    if (const Universe* universe = Universe::instance(); universe && universe->cheats().enemyCount) countsDisplay();
}

EnemyManager::~EnemyManager() {
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->enemies() == this)
        aiManager->enemiesSet(nullptr);
}

void EnemyManager::init() {
    if (AIManager* aiManager = AIManager::instance()) aiManager->enemiesSet(this);
}

void EnemyManager::start() {
    // 0x10292110. (Not mirrored: the two sound instances +0x27C / +0x280 stopped, g_slib_ai vt+0x68,
    // which nothing here plays; +0x148, the max X of the +0x4C curve; the list +0x154 and the parts
    // +0x1C / +0x114, 0x10039B30 / 0x10039B10; the Freaks' preload flags +0x23C and +0x294)
    weatherChannels_.clear();  // +0x28C = 0
    alive_.clear();  // +0x168 (0x10293AF0: each entry's reference let go)
    dead_.clear();  // +0x178
    cadavers_.clear();  // +0x188
    std::fill(std::begin(typeCounts_), std::end(typeCounts_), 0);  // +0x194 .. (+0x220)
    ragdolls_ = 0;  // +0x298
    ragdollMax_ = g_physics_Interface->ragdollMaxCountGet();  // +0x29C: physics vt+0x10C
    registrations_ = 0;  // +0x278
    trackedState_ = 0;  // +0x160
    tracked_ = nullptr;  // +0x12C
    trackedRef_ = nullptr;
    sinceThreat_ = 0;  // +0x130
    eased_ = kNoThreatDistance;  // +0x134
    zonesRebuild();  // 0x10292A50
}

bool EnemyManager::trackedLive() const {
    return trackedRef_ && g_AIFunctionTable->SCR_ObjRefResolve(trackedRef_) == tracked_;
}

EnemyManager* EnemyManager::instance() {
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->enemies() : nullptr;
}

void EnemyManager::registerEnemy(OBJ* object, i32 type, bool playerZombie) {
    // 0x10291350
    if (!object || type == -1) return;

    alive_.push_back({object, g_AIFunctionTable->OBJ_MDFGet(object, kModelModifierType, 0), object->posGet(),
                      kStateAware, g_AIFunctionTable->OBJ_ObjRefGet(object)});  // 0x10293DE0

    // 0x10292CE0: an enemy that starts after the rain has changed inherits
    // the manager's active channels.
    if (MDF* modifier = alive_.back().modifier) {
        if (auto* bunny = dynamic_cast<BunnyActor*>(g_ai_EngineInterface->modelGet(modifier))) {
            if (BaseEnemy_Puppet* body = bunny->body()) {
                for (i32 channel : weatherChannels_) body->effects().rainSet(true, channel);
            }
        }
    }

    if (!playerZombie && type >= 0 && type < kTypeSlots) typeCounts_[type]++;
    registrations_++;
}

void EnemyManager::weatherChannelSet(i32 channel, bool on) {
    // 0x10292900: update +0x288's unique channel list before visiting +0x168.
    auto known = std::find(weatherChannels_.begin(), weatherChannels_.end(), channel);
    if (on && known == weatherChannels_.end()) weatherChannels_.push_back(channel);
    if (!on && known != weatherChannels_.end()) weatherChannels_.erase(known);

    for (const Enemy& enemy : alive_) {
        if (!enemy.modifier) continue;

        auto* bunny = dynamic_cast<BunnyActor*>(g_ai_EngineInterface->modelGet(enemy.modifier));
        if (!bunny) continue;

        BaseEnemy_Puppet* body = bunny->body();
        if (!body) continue;

        if (channel == kWeatherChannelLightRain || channel == kWeatherChannelHeavyRain)
            body->effects().rainSet(on, channel);  // 0x10269EA0
        else
            body->channelSet(channel, on, kAllRegions);  // 0x1027B550
    }
}

std::vector<Actor*> EnemyManager::actorsWithin(Gear::Vec3 position, f32 radius) const {
    // 0x10291D10
#pragma clang fp contract(off)
    std::vector<Actor*> out;
    const f32 radiusSquared = radius * radius;

    for (const Enemy& enemy : alive_) {
        if (!enemy.modifier) continue;

        auto* actor = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(enemy.modifier));
        if (!actor) continue;

        const Gear::Vec3 actorPosition = actor->object->posGet();
        if ((position.x - actorPosition.x) * (position.x - actorPosition.x) +
                (position.y - actorPosition.y) * (position.y - actorPosition.y) <
            radiusSquared)
            out.push_back(actor);
    }

    return out;
}

void EnemyManager::playerZombiesRemove() {
    // 0x10291AB0: 0x102918D0 on the alive (+0x164), the dead (+0x174) and the cadavers (+0x184) in turn:
    // each entry whose handle resolves and whose modifier (+4) has an AI instance that is a
    // rabbids::BunnyActor (the registrator's test on 0xDDE20F06, [I] C++'s here) of a former survivor
    // (+0xE7A) has its object queued for destruction (0x102A7010)
    EntityManager* entities = EntityManager::instance();

    for (const std::vector<Enemy>* list : {&alive_, &dead_, &cadavers_}) {
        for (const Enemy& enemy : *list) {
            if (!enemy.ref || !g_AIFunctionTable->SCR_ObjRefResolve(enemy.ref) || !enemy.modifier) continue;

            auto* bunny = dynamic_cast<BunnyActor*>(g_ai_EngineInterface->modelGet(enemy.modifier));
            if (bunny && bunny->playerZombie() && entities) entities->destroyAdd(bunny);
        }
    }
}

void EnemyManager::unregisterEnemy(OBJ* object) {
    // 0x10292B70
    for (auto it = alive_.begin(); it != alive_.end();) {
        if (it->object != object) {
            ++it;
            continue;
        }

        // 0x10090330: the object's actor; its type's count unless a player's zombie (none here)
        const auto* actor =
            it->modifier ? dynamic_cast<const Actor*>(g_ai_EngineInterface->modelGet(it->modifier)) : nullptr;
        if (actor && actor->type() >= 0 && actor->type() < kTypeSlots) typeCounts_[actor->type()]--;
        it = alive_.erase(it);
    }

    for (std::vector<Enemy>* list : {&dead_, &cadavers_}) {
        list->erase(
            std::remove_if(list->begin(), list->end(), [&](const Enemy& enemy) { return enemy.object == object; }),
            list->end());
    }
}

// rabbids::EnemyManager's script methods (registration 0x10293ED0, right after its class): what
// the level scripts ask of the enemies (docs/gameplay/flow/scripts.md 2). Each thunk (0x102907E0...)
// calls its body on the instance (+0x1C back to the class).
namespace {
i32 enemiesCountGet(ai::Model* instance, const reflx::MethodParams*) {
    // EnemiesCountGet (0x102907E0 -> 0x10291990): the alive list's count (+0x16C, the +0x164 list's
    // +8); no parameters
    auto* manager = dynamic_cast<EnemyManager*>(instance);
    return manager ? i32(manager->alive().size()) : 0;
}

// The music players' tests' parameters {m_Inverse, m_Delai} (class 0x664493D1, 8 bytes), decoded once
// into the trigger (+0x78) by 0x10290750. (The cue-stock path, param[2] 0xA423B612, reads the stock's
// words 0 and 5: not taken, the view is always a trigger's)
struct InverseDelay {
    bool inverse = false;
    f32 delay = 0;
};

const InverseDelay* inverseDelay(const reflx::MethodParams* params) {
    const reflx::View* view = methodParams(params);
    const ai::Trigger* trigger = ai::Trigger::from(params);
    if (!view || !trigger) return nullptr;

    return &trigger->state<InverseDelay>([view] {
        InverseDelay settings;
        settings.inverse =
            view->i32Field("m_Inverse").value_or(view->boolField("m_Inverse").value_or(false) ? 1 : 0) != 0;
        settings.delay = view->f32Field("m_Delai").value_or(0.0f);

        return settings;
    });
}

i32 enemiesZombiSeePlayer(ai::Model* instance, const reflx::MethodParams* params) {
    // EnemiesZombiSeePlayer (0x10290870 -> 0x10291A30): an aware or attacking zombie in the stress
    // range (+0x274 not 0); inverted, none and for m_Delai seconds at least (+0x234)
    auto* manager = dynamic_cast<EnemyManager*>(instance);
    const InverseDelay* settings = inverseDelay(params);
    if (!manager || !settings) return 0;

    if (settings->inverse) return (manager->maxState() == kStateCalm && settings->delay <= manager->calm()) ? 1 : 0;

    return manager->maxState() != kStateCalm ? 1 : 0;
}

i32 enemiesZombiGrabPlayer(ai::Model* instance, const reflx::MethodParams* params) {
    // EnemiesZombiGrabPlayer (0x10290810 -> 0x102919A0): one attacking in the range (+0x274 2);
    // inverted, not and for m_Delai seconds without an aware one (the same +0x234)
    auto* manager = dynamic_cast<EnemyManager*>(instance);
    const InverseDelay* settings = inverseDelay(params);
    if (!manager || !settings) return 0;

    if (settings->inverse)
        return (manager->maxState() != kStateAttacking && settings->delay <= manager->calm()) ? 1 : 0;

    return manager->maxState() == kStateAttacking ? 1 : 0;
}

i32 enemiesZombiLastOneIsDead(ai::Model* instance, const reflx::MethodParams*) {
    // EnemiesZombiLastOneIsDead (0x10290840 -> 0x10291A20): the followed threat's state (+0x160) is
    // 3, dead; no parameters read
    auto* manager = dynamic_cast<EnemyManager*>(instance);
    return manager && manager->trackedState() == kStateDead ? 1 : 0;
}

i32 removeAllPlayerZombies(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_RemoveAllPlayerZombies (0x102908A0 -> 0x10291AB0): no parameters read; 1
    if (auto* manager = dynamic_cast<EnemyManager*>(instance)) manager->playerZombiesRemove();
    return 1;
}

// The registration's order (0x10293ED0)
reflx::Method g_methods[] = {
    {"EnemiesCountGet", 0, 0, &enemiesCountGet},
    {"EnemiesZombiGrabPlayer", 0, 0, &enemiesZombiGrabPlayer},
    {"EnemiesZombiLastOneIsDead", 0, 0, &enemiesZombiLastOneIsDead},
    {"EnemiesZombiSeePlayer", 0, 0, &enemiesZombiSeePlayer},
    {"Exec_RemoveAllPlayerZombies", 0, 0, &removeAllPlayerZombies},  // 0x102908A0
};
}  // namespace

void EnemyManager::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
