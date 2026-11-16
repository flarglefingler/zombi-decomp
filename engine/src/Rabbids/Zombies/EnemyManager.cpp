#include "Rabbids/Zombies/EnemyManager.h"

#include <algorithm>
#include <cstdio>

#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/UserInterface/Menus/debug_text.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Triggers/methods.h"

// EnemyManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   enemy_manager.cpp                  (no class of its own)
//   enemy_manager_methods.cpp          (no class of its own)

namespace Rabbids {

void EnemyManager::zonesRebuild() {
    // 0x10292A50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zones_.clear();
    const i64 n = ai.LST_ObjectNbGet(7, 0) & 0xFF;
    for (i64 i = 0; i < n; ++i) {
        OBJ* o = ai.LST_ObjectGet(7, 0, i, 0);
        zones_.push_back({o ? ai.OBJ_ObjRefGet(o) : nullptr, o ? ai.OBJ_MDFGet(o, 0x13, 0) : nullptr});
    }
}

bool EnemyManager::inZone(Gear::Vec3 position) const {
    // 0x10291840: the first zone whose object lives, with a zone that holds the position
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const Zone& z : zones_)
        if (z.ref && ai.SCR_ObjRefResolve(z.ref) && z.zde && ai.ZDE_OverlapBvPos(z.zde, &position) != 0) return true;

    return false;
}

void EnemyManager::actorsWithin(Gear::Vec3 position, f32 range, std::vector<Entity*>& out) const {
    // 0x10291D10
#pragma clang fp contract(off)
    out.clear();
    const f32 r2 = range * range;
    for (const Enemy& e : alive_) {
        if (!e.modifier) continue;
        auto* a = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier));
        if (!a) continue;
        const Gear::Vec3 p = a->object->posGet();
        if ((position.x - p.x) * (position.x - p.x) + (position.y - p.y) * (position.y - p.y) < r2) out.push_back(a);
    }
}

void EnemyManager::entitiesOfType(i32 type, std::vector<Entity*>& out) const {
    // 0x10291E90
    out.clear();
    out.reserve(4);
    for (const Enemy& e : alive_) {
        if (!e.modifier) continue;
        auto* en = dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(e.modifier));
        if (en && en->type() == type) out.push_back(en);
    }
}

void EnemyManager::deadActorsAppend(std::vector<Entity*>& out) const {
    // 0x10291550
    for (const Enemy& e : dead_)
        if (e.modifier)
            if (auto* a = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier))) out.push_back(a);
}

void EnemyManager::cadaverActorsAppend(std::vector<Entity*>& out) const {
    // 0x10291480
    for (const Enemy& e : cadavers_)
        if (e.modifier)
            if (auto* a = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier))) out.push_back(a);
}

Entity* EnemyManager::nearest(Gear::Vec3 position, f32* distance, bool) const {
    // 0x10291FC0 (vt+0x10C: the registered zombies' 0x1000B910 is false, so `any` changes nothing)
#pragma clang fp contract(off)
    Entity* best = nullptr;
    f32 bestD2 = 3.402822e+38f;
    for (const Enemy& e : alive_) {
        if (!e.modifier) continue;
        auto* a = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier));
        if (!a) continue;
        const Gear::Vec3 p = a->object->posGet();
        const f32 d2 = (position.y - p.y) * (position.y - p.y) + (position.x - p.x) * (position.x - p.x);
        if (d2 < bestD2) {
            bestD2 = d2;
            best = a;
        }
    }

    *distance = best ? std::sqrt(bestD2) : 3.402822e+38f;
    return best;
}

EnemyManager::EnemyManager(const reflx::View& values) {
    // 0x10293E60 (0x10293ED0's field this code reads)
    stressDistance_ = values.f32Field("ms_StressMusicZombieDistance").value_or(30.0f);
    maxCadavers_ = values.u32Field("ms_MaxCadaverCount").value_or(8);
    maxNonCheapCadavers_ = values.u32Field("ms_MaxNonCheapCadaverCount").value_or(2);
}

void EnemyManager::cadaversSort() {
    // 0x1028FD60's insertion: an entry before the first goes first, else it moves down while it
    // comes before its predecessor
#pragma clang fp contract(off)
    PlayerManager* pm = PlayerManager::instance();
    const auto before = [&](const Enemy& a, const Enemy& b) {
        // 0x10291710
        const auto* x = a.modifier ? dynamic_cast<const Actor*>(g_ai_EngineInterface->modelGet(a.modifier)) : nullptr;
        const auto* y = b.modifier ? dynamic_cast<const Actor*>(g_ai_EngineInterface->modelGet(b.modifier)) : nullptr;

        if (!x || !y) return true;
        f32 dx = 0.0f, dy = 0.0f;
        if (pm) {
            pm->nearestPlayer(x->object->posGet(), &dx);  // 0x102DB110 (FLT_MAX without one)
            pm->nearestPlayer(y->object->posGet(), &dy);
        }

        if (x->cheap()) dx = dx * 1.1f;
        if (y->cheap()) dy = dy * 1.1f;
        return dx < dy;
    };

    for (size_t i = 1; i < cadavers_.size(); i++) {
        Enemy v = cadavers_[i];
        if (before(v, cadavers_[0])) {
            for (size_t k = i; k > 0; k--) cadavers_[k] = cadavers_[k - 1];
            cadavers_[0] = v;
            continue;
        }

        size_t k = i;
        while (before(v, cadavers_[k - 1])) {
            cadavers_[k] = cadavers_[k - 1];
            k--;
        }

        cadavers_[k] = v;
    }
}

void EnemyManager::cadaversUpdate() {
    // 0x10292D70 from 0x1029361A. (The debug display's names, DAT_10379E8C +0x1080, and texts aren't
    // mirrored)
    const auto actorOf = [](const Enemy& e) -> Actor* {
        return e.modifier ? dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier)) : nullptr;
    };
    for (auto it = dead_.begin(); it != dead_.end();) {
        Actor* a = actorOf(*it);
        if (!a) {
            it = dead_.erase(it);
            continue;
        }

        if (a->deathOver()) {  // vt+0x18C
            cadavers_.push_back(*it);
            it = dead_.erase(it);
            continue;
        }

        ++it;
    }

    cadaversSort();
    u32 kept = 0, full = 0;
    for (auto it = cadavers_.begin(); it != cadavers_.end();) {
        Actor* a = actorOf(*it);
        if (!a) {
            it = cadavers_.erase(it);
            continue;
        }

        if (maxCadavers_ <= kept) {
            a->corpseSet(false);     // vt+0x1A0(0)
            a->releasedSet(true);    // 0x10254CB0
            it = cadavers_.erase(it);
            continue;
        }

        kept++;
        const bool cheap = a->cheapAllowed() && maxNonCheapCadavers_ <= full;  // 0x10254F20
        a->corpseSet(cheap);  // vt+0x1A0
        if (!cheap) full++;

        // 0x10293864: only versus play retires a cadaver by m_AutoDeathTimer.
        const GameFlow* flow = GameFlow::instance();
        if (flow && (flow->flags() & GameFlow::kFlagMultiplayer) && a->autoDeathOver()) {
            a->corpseSet(false);
            a->releasedSet(true);
            it = cadavers_.erase(it);
            continue;
        }

        ++it;
    }

    cadaversFull_ = full;
}

void EnemyManager::countsDisplay() const {
    // 0x10292D70's tail, with m_DebugMode_EnemyCount (+0x1080): the game's text displayer
    // (BasicGlobal.m_TextDisplayer, 0x1014F8E0) shows "Enemies alive=%d dead=%d cadaver=%d//%d
    // (non-cheap=%d//%d)\nRagdolls=%d//%d" at (0.01, 0.1). [I] The text displayer isn't mirrored: the
    // developer features' text printer draws it
    char text[160];
    std::snprintf(text, sizeof(text), "Enemies alive=%u dead=%u cadaver=%u//%u (non-cheap=%u//%u)", u32(alive_.size()),
                  u32(dead_.size()), u32(cadavers_.size()), maxCadavers_, cadaversFull_, maxNonCheapCadavers_);
    DebugText::print(0.01f, 0.1f, 0xFFFFFFFF, text);
    std::snprintf(text, sizeof(text), "Ragdolls=%u//%u", ragdolls_, ragdollMax_);
    DebugText::print(0.01f, 0.14f, 0xFFFFFFFF, text);
}

void EnemyManager::managerUpdate(f32 dt) {
    // 0x10292D70. [I] Not mirrored: the Freaks' preload (+0x23C, +0x294: the data's 13 references are
    // null), the many-enemies latch (+0x128: set above 7 alive, cleared once all are dead; nothing reads it, a
    // scan of the DLL finds no other reader in the class), the debug texts
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 pp{};
    PlayerManager* pm = PlayerManager::instance();
    Player* p0 = pm ? pm->slot(0) : nullptr;
    const bool players = p0 && p0->state == 0 && p0->actor;  // 0x102DB610

    if (players) {
        pp = p0->actor->object->posGet();
        p0->actor->underWaterCurtainSet(inZone(pp));  // +0x310 (0x10291840)
    }

    maxState_ = 0;
    f32 nearest = 100.0f;
    i32 threats = 0;
    for (auto it = alive_.begin(); it != alive_.end();) {
        Enemy& e = *it;
        e.state = 3;
        OBJ* o = e.ref ? ai.SCR_ObjRefResolve(e.ref) : nullptr;
        if (!o) {
            if (typeCounts_[9] > 0) typeCounts_[9]--;
            it = alive_.erase(it);
            continue;
        }

        e.position = o->posGet();
        Actor* m = e.modifier ? dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier)) : nullptr;

        // Under a water curtain (+0x310, 0x10291840 at the entry's position): tested while alive
        // (+0x1B4 > 0), or dead while the main puppet (vt+0x94(0)) isn't of category 2 (0x102720B0);
        // else not
        if (m) {
            Puppet* main = m->puppet() ? m->puppet()->puppetOfKind(0) : nullptr;
            m->underWaterCurtainSet((m->alive() || (main && !main->category(2))) && inZone(e.position));
        }

        // Alive, or (vt+0x180: a BunnyActor's 0x10098320) a jammer whose death isn't handled yet
        const auto* bunny = dynamic_cast<const BunnyActor*>(m);
        if (m && (m->alive() || (bunny && bunny->jammerAlive()))) {
            auto* det = dynamic_cast<ActorDetector*>(m);
            e.state = (!det || det->hasTarget(true) || det->perceived() == 0x2000) ? 1 : 0;

            // 0x10097A00: attacking (2) while the controller holds the player's grabber slot
            if (auto* b = dynamic_cast<BunnyActor*>(m); b && b->attacking()) e.state = 2;
        }

        // (+0x12C, the followed zombie's actor, compared by its address: [I] here also by its
        // reference, so a freed one's address reused isn't it, T178)
        const bool followed = tracked_ && m && m->object == tracked_ && trackedLive();
        if (followed) trackedState_ = e.state;
        if (e.state == 3) {
            if (typeCounts_[9] > 0) typeCounts_[9]--;
            dead_.push_back(e);
            it = alive_.erase(it);
            continue;
        }

        // (+0xE2C m_removeFromMusicSystem: the tuning's, 0 for the subway's spawners)
        const f32 x = e.position.x - pp.x, y = e.position.y - pp.y, z = e.position.z - pp.z;
        const f32 d = std::sqrt(y * y + x * x + z * z);
        if (stressDistance_ <= d) {
            if (followed) {
                tracked_ = nullptr;
                trackedRef_ = nullptr;
                trackedState_ = 0;
            }
        } else if (e.state == 1 || e.state == 2) {
            tracked_ = m ? m->object : nullptr;
            trackedRef_ = tracked_ ? ai.OBJ_ObjRefGet(tracked_) : nullptr;
            maxState_ = maxState_ < e.state ? e.state : maxState_;  // MTH_IntMax
            threats++;
            if (d < nearest && std::fabs(e.position.z - pp.z) <= 2.0f) nearest = d;
        }

        ++it;
    }

    threats_ = threats;
    calm_ = maxState_ == 0 ? calm_ + dt : 0.0f;

    // Global 1 (0x97): the nearest threat, eased back to 100 after 3 s without one
    if (nearest < 100.0f) {
        g_slib_ai->instanceParamSet(0, 0x97, nearest);
        sinceThreat_ = 0.0f;
        eased_ = nearest;
    } else {
        sinceThreat_ = sinceThreat_ + dt;
        if (3.0f <= sinceThreat_) {
            f32 k = 0.8f * dt;
            k = k < 0.0f ? 0.0f : (1.0f < k ? 1.0f : k);
            eased_ = eased_ + (100.0f - eased_) * k;
            g_slib_ai->instanceParamSet(0, 0x97, eased_);
        }
    }

    g_slib_ai->instanceParamSet(0, 0x98, f32(alive_.size()));  // global 2: the alive registered
    g_slib_ai->instanceParamSet(0, 0x99, f32(threats));        // global 3: the threats
    g_slib_ai->switchSet(nullptr, 7, threats != 0 ? 1 : 0);    // MC_State: 1 Stress, 0 Normal

    // Weapon_Level (switch 9): the handling level (0x1019ABE0, the game player's kills in the weapon's
    // category) of the weapon player 0's actor holds (+0xDE0, category +0x5A4), else 0
    u32 weaponLevel = 0;
    if (players)
        if (const Weapon_Entity* weapon = p0->actor->weaponInHand())
            if (const Player* gamePlayer = p0->actor->player())
                weaponLevel = gamePlayer->weaponLevel(u32(weapon->handlingCategory()));
    g_slib_ai->switchSet(nullptr, 9, i32(weaponLevel));
    cadaversUpdate();
    if (const Universe* universe = Universe::instance(); universe && universe->cheats().enemyCount) countsDisplay();
}

EnemyManager::~EnemyManager() {
    if (AIManager* m = AIManager::instance(); m && m->enemies() == this) m->enemiesSet(nullptr);
}

void EnemyManager::init() {
    if (AIManager* m = AIManager::instance()) m->enemiesSet(this);
}

void EnemyManager::start() {
    // 0x10292110. (Not mirrored: the two sound instances +0x27C / +0x280 stopped, g_slib_ai vt+0x68,
    // which nothing here plays; +0x148, the max X of the +0x4C curve; the list +0x154 and the parts
    // +0x1C / +0x114, 0x10039B30 / 0x10039B10; the Freaks' preload flags +0x23C and +0x294)
    weatherChannels_.clear();  // +0x28C = 0
    alive_.clear();            // +0x168 (0x10293AF0: each entry's reference let go)
    dead_.clear();             // +0x178
    cadavers_.clear();         // +0x188
    std::fill(std::begin(typeCounts_), std::end(typeCounts_), 0);  // +0x194 .. (+0x220)
    ragdolls_ = 0;                                                  // +0x298
    ragdollMax_ = g_physics_Interface->ragdollMaxCountGet();     // +0x29C: physics vt+0x10C
    registrations_ = 0;                                             // +0x278
    trackedState_ = 0;                                              // +0x160
    tracked_ = nullptr;                                             // +0x12C
    trackedRef_ = nullptr;
    sinceThreat_ = 0;                                               // +0x130
    eased_ = 100.0f;                                                // +0x134
    zonesRebuild();                                                 // 0x10292A50
}

bool EnemyManager::trackedLive() const {
    return trackedRef_ && g_AIFunctionTable->SCR_ObjRefResolve(trackedRef_) == tracked_;
}

EnemyManager* EnemyManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->enemies() : nullptr;
}

void EnemyManager::registerEnemy(OBJ* object, i32 type, bool playerZombie) {
    // 0x10291350
    if (!object || type == -1) return;
    alive_.push_back({object, g_AIFunctionTable->OBJ_MDFGet(object, 0x45, 0), object->posGet(), 1,
                      g_AIFunctionTable->OBJ_ObjRefGet(object)});  // 0x10293DE0

    // 0x10292CE0: an enemy that starts after the rain has changed inherits
    // the manager's active channels.
    if (MDF* mdf = alive_.back().modifier)
        if (auto* bunny = dynamic_cast<BunnyActor*>(g_ai_EngineInterface->modelGet(mdf)))
            if (BaseEnemy_Puppet* body = bunny->body())
                for (i32 channel : weatherChannels_) body->effects().rainSet(true, channel);
    if (!playerZombie && type >= 0 && type < 32) typeCounts_[type]++;
    registrations_++;
}

void EnemyManager::weatherChannelSet(i32 channel, bool on) {
    // 0x10292900: update +0x288's unique channel list before visiting +0x168.
    auto it = std::find(weatherChannels_.begin(), weatherChannels_.end(), channel);
    if (on && it == weatherChannels_.end()) weatherChannels_.push_back(channel);
    if (!on && it != weatherChannels_.end()) weatherChannels_.erase(it);
    for (const Enemy& e : alive_) {
        if (!e.modifier) continue;
        auto* bunny = dynamic_cast<BunnyActor*>(g_ai_EngineInterface->modelGet(e.modifier));
        if (!bunny) continue;
        BaseEnemy_Puppet* body = bunny->body();
        if (!body) continue;
        if (channel == 1 || channel == 2)
            body->effects().rainSet(on, channel);  // 0x10269EA0
        else
            body->channelSet(channel, on, 0x7F);  // 0x1027B550
    }
}

std::vector<Actor*> EnemyManager::actorsWithin(Gear::Vec3 position, f32 radius) const {
    // 0x10291D10
#pragma clang fp contract(off)
    std::vector<Actor*> out;
    const f32 r2 = radius * radius;
    for (const Enemy& e : alive_) {
        if (!e.modifier) continue;
        auto* a = dynamic_cast<Actor*>(g_ai_EngineInterface->modelGet(e.modifier));
        if (!a) continue;
        const Gear::Vec3 p = a->object->posGet();
        if ((position.x - p.x) * (position.x - p.x) + (position.y - p.y) * (position.y - p.y) < r2) out.push_back(a);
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
        for (const Enemy& e : *list) {
            if (!e.ref || !g_AIFunctionTable->SCR_ObjRefResolve(e.ref) || !e.modifier) continue;
            auto* bunny = dynamic_cast<BunnyActor*>(g_ai_EngineInterface->modelGet(e.modifier));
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
        const auto* a =
            it->modifier ? dynamic_cast<const Actor*>(g_ai_EngineInterface->modelGet(it->modifier)) : nullptr;
        if (a && a->type() >= 0 && a->type() < 32) typeCounts_[a->type()]--;
        it = alive_.erase(it);
    }

    for (std::vector<Enemy>* list : {&dead_, &cadavers_})
        list->erase(std::remove_if(list->begin(), list->end(), [&](const Enemy& e) { return e.object == object; }),
                    list->end());
}

// rabbids::EnemyManager's script methods (registration 0x10293ED0, right after its class): what
// the level scripts ask of the enemies (docs/gameplay/flow/scripts.md 2). Each thunk (0x102907E0...)
// calls its body on the instance (+0x1C back to the class).
namespace {
i32 enemiesCountGet(ai::Model* instance, const reflx::MethodParams*) {
    // EnemiesCountGet (0x102907E0 -> 0x10291990): the alive list's count (+0x16C, the +0x164 list's
    // +8); no parameters
    auto* m = dynamic_cast<EnemyManager*>(instance);
    return m ? i32(m->alive().size()) : 0;
}

// The music players' tests' parameters {m_Inverse, m_Delai} (class 0x664493D1, 8 bytes), decoded once
// into the trigger (+0x78) by 0x10290750. (The cue-stock path, param[2] 0xA423B612, reads the stock's
// words 0 and 5: not taken, the view is always a trigger's)
struct InverseDelay {
    bool inverse = false;
    f32 delay = 0;
};

const InverseDelay* inverseDelay(const reflx::MethodParams* p) {
    const reflx::View* v = methodParams(p);
    const ai::Trigger* t = ai::Trigger::from(p);
    if (!v || !t) return nullptr;
    return &t->state<InverseDelay>([v] {
        InverseDelay s;
        s.inverse = v->i32Field("m_Inverse").value_or(v->boolField("m_Inverse").value_or(false) ? 1 : 0) != 0;
        s.delay = v->f32Field("m_Delai").value_or(0.0f);
        return s;
    });
}

i32 enemiesZombiSeePlayer(ai::Model* instance, const reflx::MethodParams* p) {
    // EnemiesZombiSeePlayer (0x10290870 -> 0x10291A30): an aware or attacking zombie in the stress
    // range (+0x274 not 0); inverted, none and for m_Delai seconds at least (+0x234)
    auto* m = dynamic_cast<EnemyManager*>(instance);
    const InverseDelay* s = inverseDelay(p);
    if (!m || !s) return 0;
    if (s->inverse) return (m->maxState() == 0 && s->delay <= m->calm()) ? 1 : 0;

    return m->maxState() != 0 ? 1 : 0;
}

i32 enemiesZombiGrabPlayer(ai::Model* instance, const reflx::MethodParams* p) {
    // EnemiesZombiGrabPlayer (0x10290810 -> 0x102919A0): one attacking in the range (+0x274 2);
    // inverted, not and for m_Delai seconds without an aware one (the same +0x234)
    auto* m = dynamic_cast<EnemyManager*>(instance);
    const InverseDelay* s = inverseDelay(p);
    if (!m || !s) return 0;
    if (s->inverse) return (m->maxState() != 2 && s->delay <= m->calm()) ? 1 : 0;

    return m->maxState() == 2 ? 1 : 0;
}

i32 enemiesZombiLastOneIsDead(ai::Model* instance, const reflx::MethodParams*) {
    // EnemiesZombiLastOneIsDead (0x10290840 -> 0x10291A20): the followed threat's state (+0x160) is
    // 3, dead; no parameters read
    auto* m = dynamic_cast<EnemyManager*>(instance);
    return m && m->trackedState() == 3 ? 1 : 0;
}

i32 removeAllPlayerZombies(ai::Model* instance, const reflx::MethodParams*) {
    // Exec_RemoveAllPlayerZombies (0x102908A0 -> 0x10291AB0): no parameters read; 1
    if (auto* m = dynamic_cast<EnemyManager*>(instance)) m->playerZombiesRemove();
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
