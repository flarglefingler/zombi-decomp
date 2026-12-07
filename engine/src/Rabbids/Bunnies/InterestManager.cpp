#include "Rabbids/Bunnies/InterestManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Reflection/Reflection.h"

// The interest manager (what the zombies perceive besides seeing a player) and the interest point entity.
// The classes are described in InterestManager.h; the addresses below are the DLL's (Rabbids.win32.f.dll).
// Was: interest_manager.cpp, interest_point.cpp (wave 4.2).
// Specified in docs/gameplay/zombies.md, 5.8 (perception) and 5.11 (the interest points).

namespace Rabbids {

namespace {
// A float that no distance reaches: the start of every "nearest so far" search (0x10295C80, 0x102955A0)
constexpr f32 kFarthestDistance = 3.402822e+38f;

// The AI modifier class of an object's AI instances (OBJ_MDFGet's class argument)
constexpr i64 kAiModifierClass = 0x45;

// The type bits of a stimulus, the same bits as a zombie's capacity (docs/gameplay/zombies.md, the zombi_type's +0x54):
// vision 0x100, torch 0x2, audition 0x10, smell 0x1, last known position 0x2000; 0x1000 marks an interest point
constexpr u32 kStimulusSmell = 0x1;
constexpr u32 kStimulusAudition = 0x10;
constexpr u32 kStimulusInterestPoint = 0x1000;  // the list of interest points (0x102953D0, 0x10295E60)
constexpr u32 kStimulusLastKnownPosition = 0x2000;

// An interest point's Entity type (0x102965E0)
constexpr i32 kInterestPointEntityType = 0x22;

// The ray of the line-of-sight test in select (0x1003C1C0 .. 0x1003CAA0): the collision mask, and how far above the
// stimulus' position it ends
constexpr u32 kStimulusRayMask = 0x801;
constexpr f32 kStimulusRayHeight = 0.1f;

// [I] The link types of the path test: the detector's own plus bit 1 (the same `| 1` as BunnyActor's path request)
constexpr u32 kBasicPathLinkType = 0x1;

// A zombie's cached test result lives (random * kCacheTimeSpread + kCacheTimeBase) * a scale (0x102951D0): a sight test
// keeps it half of that, a path test twice
constexpr f32 kCacheTimeSpread = 0.20000005f;
constexpr f32 kCacheTimeBase = 0.9f;
constexpr f32 kCacheScaleSight = 0.5f;
constexpr f32 kCacheScalePath = 2.0f;

// The player manager's slots (0x102DB610)
constexpr int kPlayerSlotCount = 4;

// 0x10140FB0: the object's first AI instance that is a rabbids::Entity
Entity* entityOf(OBJ* object) {
    for (i64 index = 0;; index++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierClass, index);
        if (!modifier) return nullptr;

        if (auto* entity = dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(modifier))) return entity;
    }
}

// 0x102DB610: valid players (a slot with a state of 0 and an actor)
bool anyPlayer() {
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return false;

    for (int slot = 0; slot < kPlayerSlotCount; slot++) {
        Player* player = playerManager->slot(slot);
        if (player && player->state == 0 && player->actor) return true;
    }

    return false;
}
}  // namespace

InterestManager::InterestManager(const reflx::View& values) {
    // 0x10294EA0 (0x10296F70's field)
    m_DisplayInhibitionZones = values.boolField("m_DisplayInhibitionZones").value_or(false);
}

InterestManager::~InterestManager() {
    AIManager* aiManager = AIManager::instance();
    if (aiManager && aiManager->interest() == this) aiManager->interestSet(nullptr);
}

void InterestManager::init() {
    if (AIManager* aiManager = AIManager::instance()) aiManager->interestSet(this);
}

void InterestManager::reset() {
    // 0x10296EB0
    stimuli_.clear();
    points_.clear();
    zones_.clear();
}

void InterestManager::pointAdd(OBJ* object, Gear::Vec3 position, i32 tickets, f32 radius) {
    // 0x102953D0, with 0x10295B80's test
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!object) return;

    OBJRef* objectRef = ai.OBJ_ObjRefGet(object);
    if (!objectRef) return;

    for (const Stimulus& listed : points_)
        if (listed.emitter == objectRef) return;

    Stimulus point;  // 0x10295060
    point.position = position;
    point.life = -1.0f;
    point.radius = radius;
    point.pathRadius = radius;
    point.priority = 0;
    point.follow = false;
    point.emitter = objectRef;
    point.type = kStimulusInterestPoint;
    point.onlyFor = nullptr;
    point.tickets = tickets;
    points_.push_back(std::move(point));
}

InterestPoint* InterestManager::pointNearest(const Gear::Vec3& at, Gear::Vec3* position, const OBJRef* exclude) const {
    // 0x10295C80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    InterestPoint* nearest = nullptr;
    f32 nearestDistance = kFarthestDistance;

    for (const Stimulus& listed : points_) {
        OBJ* object = ai.SCR_ObjRefResolve(listed.emitter);
        if (!object || listed.emitter == exclude) continue;

        InterestPoint* point = instanceOf<InterestPoint>(object);  // 0x10093290
        if (!point || !(0 < point->tickets())) continue;

        Gear::Vec3 offset{at.x - listed.position.x, at.y - listed.position.y, at.z - listed.position.z};
        const f32 distance = ai.MTH_VecNorm(&offset);
        if (distance <= listed.radius && distance <= nearestDistance) {
            *position = listed.position;
            nearest = point;
            nearestDistance = distance;
        }
    }

    return nearest;
}

InterestManager* InterestManager::instance() {
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->interest() : nullptr;
}

void InterestManager::emit(Gear::Vec3 position, f32 life, f32 radius, f32 pathRadius, i32 priority, bool follow,
                           OBJ* emitter, u32 type, OBJ* onlyFor) {
    // 0x10295490
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (emitter) {
        if (exists(emitter, type)) return;  // 0x10296000
    } else {
        for (const auto& [listedPriority, listed] : stimuli_)  // 0x10295F40
            if (listed.type == type && listed.position.x == position.x && listed.position.y == position.y &&
                listed.position.z == position.z)
                return;
    }

    const bool trace = Gear::traceOn(Gear::Channel::Interest);  // tools: each stimulus added
    if (trace)
        Gear::trace(Gear::Channel::Interest,
                    "interest type 0x%X at %.3f,%.3f,%.3f life %.2f radius %.2f path %.2f priority %d follow %d\n",
                    type, f64(position.x), f64(position.y), f64(position.z), f64(life), f64(radius), f64(pathRadius),
                    priority, follow ? 1 : 0);

    Stimulus stimulus;  // 0x10295060 (tickets −1)
    stimulus.position = position;
    stimulus.life = life;
    stimulus.radius = radius;
    stimulus.pathRadius = pathRadius;
    stimulus.priority = priority;
    stimulus.follow = follow;
    stimulus.emitter = emitter ? ai.OBJ_ObjRefGet(emitter) : nullptr;
    stimulus.type = type;
    stimulus.onlyFor = onlyFor ? ai.OBJ_ObjRefGet(onlyFor) : nullptr;
    stimulus.tickets = -1;
    stimuli_.emplace(priority, std::move(stimulus));  // 0x10294DD0: after the equal keys
}

bool InterestManager::exists(OBJ* emitter, u32 type) const {
    // 0x10296000: some stimulus (the tree is not empty) of that emitter's handle and type
    if (stimuli_.empty() || !emitter) return false;

    const OBJRef* emitterRef = g_AIFunctionTable->OBJ_ObjRefGet(emitter);
    for (const auto& [priority, stimulus] : stimuli_)
        if (stimulus.type == type && stimulus.emitter == emitterRef) return true;

    return false;
}

void InterestManager::remove(OBJ* emitter, u32 type) {
    // 0x10295E80
    if (!emitter || stimuli_.empty()) return;

    const OBJRef* emitterRef = g_AIFunctionTable->OBJ_ObjRefGet(emitter);
    for (auto it = stimuli_.begin(); it != stimuli_.end();) {
        if (it->second.type == type && it->second.emitter == emitterRef)
            it = stimuli_.erase(it);
        else
            ++it;
    }
}

void InterestManager::removeFor(OBJRef* zombie) {
    // 0x102959F0
    for (auto it = stimuli_.begin(); it != stimuli_.end();) {
        if (it->second.onlyFor == zombie)
            it = stimuli_.erase(it);
        else
            ++it;
    }
}

void InterestManager::managerUpdate(f32 dt) {
    // 0x10296070
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (auto it = stimuli_.begin(); it != stimuli_.end();) {
        Stimulus& stimulus = it->second;
        bool keep = true;

        if (stimulus.emitter) {
            OBJ* emitterObject = ai.SCR_ObjRefResolve(stimulus.emitter);
            keep = emitterObject != nullptr;
            if (emitterObject) {
                // An entity's while alive (its +0x1B4; [I] an actor's health here)
                if (const Entity* entity = entityOf(emitterObject)) {
                    if (const auto* actor = dynamic_cast<const Actor*>(entity)) keep = keep && actor->alive();
                }

                if (stimulus.follow) ai.OBJ_PosGet(emitterObject, &stimulus.position);
            }
        }

        if (-1.0f < stimulus.life) {
            f32 lifeLeft = stimulus.life - dt;
            if (0.0f <= -lifeLeft) lifeLeft = 0.0f;

            stimulus.life = lifeLeft;
            keep = keep && 0.0f < lifeLeft;
        }

        if (!keep) {
            it = stimuli_.erase(it);
            continue;
        }

        for (auto cached = stimulus.cache.begin(); cached != stimulus.cache.end();) {
            const bool zombieGone = ai.SCR_ObjRefResolve(cached->zombie) == nullptr;
            const f32 timerBefore = cached->timer;
            cached->timer = timerBefore - dt;
            if (zombieGone || timerBefore - dt <= 0.0f)
                cached = stimulus.cache.erase(cached);
            else
                ++cached;
        }

        ++it;
    }

    // The inhibition zones: followed, aged (none here)
    for (auto zone = zones_.begin(); zone != zones_.end();) {
        if (zone->follow) {
            if (OBJ* emitterObject = ai.SCR_ObjRefResolve(zone->emitter)) ai.OBJ_PosGet(emitterObject, &zone->position);
        }

        if (-1.0f < zone->life) {
            zone->life = zone->life - dt;
            if (zone->life < 0.0f) {
                zone = zones_.erase(zone);
                continue;
            }
        }

        ++zone;
    }
}

u32 InterestManager::inhibitionMask(u32 capacity, Gear::Vec3 position) const {
    // 0x10295AD0
#pragma clang fp contract(off)
    for (const Zone& zone : zones_) {
        const f32 dx = zone.position.x - position.x;
        const f32 dy = zone.position.y - position.y;
        const f32 dz = zone.position.z - position.z;

        if (dy * dy + dx * dx + dz * dz <= zone.radius * zone.radius) capacity &= ~zone.mask;
    }

    return capacity;
}

void InterestManager::select(u32 capacity, OBJRef* zombie, ActorDetector& detector, Gear::Vec3 zombiePosition,
                             f32 smell, f32 audition) {
    // 0x102955A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (capacity == 0 || stimuli_.empty() || !anyPlayer()) return;

    navigation::Path* path = nullptr;  // made once, on the first path test
    Stimulus* best = nullptr;
    f32 bestDistance = kFarthestDistance;
    i32 priority = 0;

    for (auto& [key, stimulus] : stimuli_) {
        if (!(capacity & stimulus.type) || stimulus.priority < priority) continue;
        if (!((!stimulus.onlyFor && stimulus.emitter != zombie) || stimulus.onlyFor == zombie)) continue;
        if (stimulus.tickets != -1 && stimulus.tickets <= 0) continue;
        if (stimulus.emitter && detector.ignored(stimulus.emitter, stimulus.type)) continue;  // 0x10295BF0

        Gear::Vec3 fromStimulus{zombiePosition.x - stimulus.position.x, zombiePosition.y - stimulus.position.y,
                                zombiePosition.z - stimulus.position.z};
        const f32 distance = ai.MTH_VecNorm(&fromStimulus);

        // The distance is divided by the smell's or the audition's factor (1 for the other types)
        f32 distanceDivisor = smell;
        if (!(stimulus.type & kStimulusSmell)) distanceDivisor = (stimulus.type & kStimulusAudition) ? audition : 1.0f;

        const bool inSight = distance <= stimulus.radius;
        const bool inPath = distance <= stimulus.pathRadius;
        const bool always = (stimulus.type & kStimulusLastKnownPosition) != 0;

        if (!(inSight || inPath || always) || !(distance / distanceDivisor <= bestDistance)) continue;

        bool reachable = false;
        auto cached = std::find_if(stimulus.cache.begin(), stimulus.cache.end(),
                                   [&](const Stimulus::Cache& entry) { return entry.zombie == zombie; });

        if (cached == stimulus.cache.end()) {
            f32 cacheScale = kCacheScaleSight;
            if (always) {
                reachable = true;
            } else {
                if (inSight) {
                    // A ray from the zombie's feet to 0.1 m above the stimulus, mask 0x801, the
                    // emitter's bodies left out (0x1003C1C0 .. 0x1003CAA0(0 hits, world 0))
                    physics::Interface& physics = *g_physics_Interface;
                    physics::QueryParams* query = physics.queryParamsNew();
                    physics::Ray* ray = physics.rayNew();
                    const Gear::Vec3 toStimulus{stimulus.position.x - zombiePosition.x,
                                                stimulus.position.y - zombiePosition.y,
                                                (stimulus.position.z - zombiePosition.z) + kStimulusRayHeight};

                    ray->set(&zombiePosition, &toStimulus);
                    query->queryMaskSet(kStimulusRayMask, 0);
                    if (OBJ* emitterObject = ai.SCR_ObjRefResolve(stimulus.emitter)) query->ignoreObject(emitterObject);
                    ray->commit();
                    query->commit();

                    physics::Result* result = physics.castRayWorld(0, physics.worldGet(0), ray, 0, query);
                    physics.queriesRun(0);
                    reachable = !(result && result->hasHit());  // vt+0x10
                    if (result) physics.resultRelease(result);

                    physics.rayRelease(ray);
                    physics.queryParamsRelease(query);
                }

                if (!reachable && inPath) {
                    cacheScale = kCacheScalePath;
                    navigation::PathRequest request;  // 0x10093AF0
                    request.start = zombiePosition;
                    request.dest = stimulus.position;
                    request.layer = detector.pathFindLayer();
                    request.areaMask = detector.pathAreaMask();
                    request.linkTypeLow = detector.pathLinkTypes() | kBasicPathLinkType;
                    if (!path && g_navigation_Interface) path = g_navigation_Interface->pathNew();
                    if (path && path->compute(&request) == 0) reachable = path->lengthGet() < stimulus.pathRadius;
                }
            }

            // 0x102951D0: the result kept for a while: {zombie, time left, result}. The time is not a named local: it
            // changes the order of the stores the compiler makes for the entry.
            stimulus.cache.push_back(
                {zombie, (g_zd_RandomTable.next() * kCacheTimeSpread + kCacheTimeBase) * cacheScale, reachable});
        } else {
            reachable = cached->ok;
        }

        if (reachable) {
            priority = stimulus.priority;
            bestDistance = distance;
            best = &stimulus;
        }
    }

    if (best) {
        // The emitter's entity (0x1001AF10) and the type (0x10258A50); the position, heard, the
        // type and the priority
        if (OBJ* emitterObject = ai.SCR_ObjRefResolve(best->emitter)) {
            if (Entity* emitterEntity = entityOf(emitterObject)) detector.stimulusEntitySet(emitterEntity, best->type);
        }

        detector.stimulusSet(best->position, best->type, best->priority);
    }

    if (path) path->release();
}

void InterestManager::radiiDrive(OBJ* emitter, u32 type, f32 radius, f32 pathRadius, f32 divisor) {
    // 0x10296360
#pragma clang fp contract(off)
    if (stimuli_.empty() || !emitter) return;

    const OBJRef* emitterRef = g_AIFunctionTable->OBJ_ObjRefGet(emitter);
    for (auto& [priority, stimulus] : stimuli_) {
        if (stimulus.type != type || stimulus.emitter != emitterRef) continue;

        f32 newRadius = stimulus.radius - (stimulus.radius - radius) * (1.0f / divisor);
        if (0.0f <= -newRadius) newRadius = 0.0f;
        stimulus.radius = newRadius;

        f32 newPathRadius = stimulus.pathRadius - (stimulus.pathRadius - pathRadius) * (1.0f / divisor);
        if (0.0f <= -newPathRadius) newPathRadius = 0.0f;
        stimulus.pathRadius = newPathRadius;

        return;
    }
}

InterestPoint::InterestPoint(const reflx::View& values) : Entity(values.base("rabbids::Entity"), kClassName) {
    // 0x10297050's fields
    const Tuning tuning(values, kClassName);
    m_Type = tuning.readInt("m_Type");
    attractiveRadius_ = tuning.readFloat("m_AttractiveRadius");
    nbTickets_ = tuning.readInt("m_NbTickets");
    waitingTime_ = tuning.readFloat("m_WaitingTime");
    stance_ = tuning.readInt("Stance");
    animation_ = tuning.readInt("Animation");
}

void InterestPoint::init() {
    // 0x102965E0
    typeSet(kInterestPointEntityType);
    tickets_ = nbTickets_;
    if (InterestManager* manager = InterestManager::instance())
        manager->pointAdd(object, object->posGet(), nbTickets_, attractiveRadius_);
}

void InterestPoint::teardown() {
    // 0x10295E60: InterestManager 0x10295E80(its object, 0x1000)
    if (InterestManager* manager = InterestManager::instance()) manager->remove(object, kStimulusInterestPoint);
}

}  // namespace Rabbids
