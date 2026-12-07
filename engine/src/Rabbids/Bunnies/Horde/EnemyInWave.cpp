#include "Rabbids/Bunnies/Horde/EnemyInWave.h"

#include <utility>
#include <cmath>
#include <bit>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Abi/Physics.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Library/MsvcRuntime.h"

// EnemyInWave (source): the code of one kind of zombie in a horde's wave (rabbids::EnemyInWave and its
// rabbids::MicroWave). Three parts, in this order:
//   - the wave's reset (filters 0, 1 and 2), its update, prune, standing count and kill;
//   - the scripted spawn search (filter 2, 0x10172780), built with floating point contraction on, as the DLL's;
//   - the spawn point's pick (0x10170E00) and the spawn itself (0x10171C00), contraction off as the rest of the file.
// The file is built with -ffp-contract=off; the two `#pragma clang fp contract` lines below mark the one part
// that is fused and must stay where they are.
// Was: enemy_in_wave.cpp, enemy_in_wave_filter.cpp, enemy_in_wave_spawn.cpp (wave 4.2).
// Specified by docs/gameplay/zombies.md 3.4 (the horde's waves).

namespace Rabbids {

namespace {
// The delay's minimum (0x3DF5C28F) and the timer's start
constexpr f32 kMinDelay = 0.12f;

// A delay at or under this is raised to kMinDelay by every reset
constexpr f32 kDelayRaiseLimit = 0.06f;

// The wave's filter types (m_EnemyInWave_Filter_TypeForRandomSpawnPoint, +0)
constexpr i32 kFilterNone = 0;      // the reset's: every point of the list is a candidate
constexpr i32 kFilterIndices = 1;   // filter 1: the list m_Wave_Filter_ListSpawnPointIndex (filter_)
constexpr i32 kFilterScripted = 2;  // filter 2: the engine's object list 0, searched by distance and view (0x10172780)

// The spawn point types (m_EnemyInWave_Spawn_TypePoint, +0x1C), 0x10170E00
constexpr i32 kPointTypeHorde = 0;  // the horde's own object
constexpr i32 kPointTypeIndexed = 1;  // the list's m_EnemyInWave_Spawn_IndexPoint
constexpr i32 kPointTypeRandom = 2;  // a random one

// A spawn point's custom bit that passes it over (0x10170E00, 0x10172780)
constexpr u32 kPointBusy = 0x20000000;

// [I] What the DLL's pick leaves of a filter index past the point count (it turns it into -1, then reads outside the
// list: known-bugs #111); our point() answers null for it
constexpr u32 kIndexPastTheList = 0xFFFFFFFFu;

// A spawned zombie that still stands: its object there and without an actor, or alive (+0x1B4 > 0),
// or reviving (vt+0x180); null when its object is gone
bool stands(OBJ* object) {
    if (!object) return false;
    const Actor* actor = instanceOf<Actor>(object);  // 0x10090330
    return !actor || 0.0f < actor->health() || actor->reviving();
}
}  // namespace

MicroWave::MicroWave(const reflx::View& values) {
    threshold = values.u32Field("m_MicroWave_Treshold").value_or(0);
    waitTime = values.f32Field("m_MicroWave_WaitTime").value_or(0.0f);
    spawnCount = values.u32Field("m_MicroWave_SpawnCount").value_or(0);
    timer = values.f32Field("m_MicroWave_WaitTime_Timer").value_or(0.0f);
    done = values.boolField("m_MicroWave_Done").value_or(false);
}

EnemyInWave::EnemyInWave(const reflx::View& values) {
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint =
        values.i32Field("m_EnemyInWave_Filter_TypeForRandomSpawnPoint").value_or(0);
    m_EnemyInWave_Spawn_WaitBeforeSpawn = values.f32Field("m_EnemyInWave_Spawn_WaitBeforeSpawn").value_or(0.0f);
    m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer =
        values.f32Field("m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer").value_or(0.0f);
    m_EnemyInWave_Spawn_ObjectToSpawn = values.keyField("m_EnemyInWave_Spawn_ObjectToSpawn").value_or(0);
    m_EnemyInWave_Spawn_CountAtStart = values.u32Field("m_EnemyInWave_Spawn_CountAtStart").value_or(0);
    m_EnemyInWave_Spawn_TypePoint = values.i32Field("m_EnemyInWave_Spawn_TypePoint").value_or(0);
    m_EnemyInWave_Spawn_IndexPoint = values.u32Field("m_EnemyInWave_Spawn_IndexPoint").value_or(0);
    m_EnemyInWave_Spawn_Radius = values.f32Field("m_EnemyInWave_Spawn_Radius").value_or(0.0f);
    m_EnemyInWave_Spawn_DelayBetweenEachSpawn =
        values.f32Field("m_EnemyInWave_Spawn_DelayBetweenEachSpawn").value_or(0.0f);
    m_EnemyInWave_Spawn_IsPersistent = values.boolField("m_EnemyInWave_Spawn_IsPersistent").value_or(false);
    m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer =
        values.f32Field("m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer").value_or(0.0f);
    m_EnemyInWave_Spawn_CurrentCountSpawned = values.u32Field("m_EnemyInWave_Spawn_CurrentCountSpawned").value_or(0);
    m_EnemyInWave_Spawn_RequestCountSpawned = values.u32Field("m_EnemyInWave_Spawn_RequestCountSpawned").value_or(0);

    for (size_t i = 0, count = values.arraySize("m_EnemyInWave_ListMicroWave"); i < count; i++) {
        m_EnemyInWave_ListMicroWave.emplace_back(values.element("m_EnemyInWave_ListMicroWave", i));
    }
}

u32 EnemyInWave::reset(const std::vector<u32>& points, OBJ* hordePoint) {
    // 0x101710C0
    points_ = points;  // (0x101E7DF0)
    m_EnemyInWave_Spawn_HordePoint = hordePoint;  // (0x1000B810)
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint = kFilterNone;
    m_EnemyInWave_Spawn_CountTotalToAll = m_EnemyInWave_Spawn_CountAtStart;
    u32 total = m_EnemyInWave_Spawn_CountAtStart;

    for (MicroWave& microWave : m_EnemyInWave_ListMicroWave) {
        microWave.timer = 0;
        microWave.done = false;
        m_EnemyInWave_Spawn_CountTotalToAll += microWave.spawnCount;
        total += microWave.spawnCount;
    }

    if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn <= kDelayRaiseLimit) {
        m_EnemyInWave_Spawn_DelayBetweenEachSpawn = kMinDelay;
    }

    return total;
}

u32 EnemyInWave::resetFiltered(const std::vector<u32>& points, OBJ* hordePoint, const std::vector<u32>& indices) {
    // 0x10171410's filter 1
    filter_ = indices;  // (0x10093360)
    const u32 total = reset(points, hordePoint);
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint = kFilterIndices;

    if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn <= kDelayRaiseLimit) {
        m_EnemyInWave_Spawn_DelayBetweenEachSpawn = kMinDelay;
    }

    return total;
}

u32 EnemyInWave::resetScripted(const std::vector<u32>& points, OBJ* hordePoint, f32 radiusMin, f32 radiusMax) {
    // 0x10171280
    const u32 total = reset(points, hordePoint);
    searchMax_ = radiusMax;
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint = kFilterScripted;
    searchMin_ = radiusMin;

    // The points the engine's object list 0 (LST_ObjectNbGet(0, 0), LST_ObjectGet(0, 0, i, 0)), each
    // as a reference
    points_.clear();
    scriptedPoints_.clear();
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;

    for (i64 i = 0, count = aiTable.LST_ObjectNbGet(0, 0); i < count; i++) {
        if (OBJ* listed = aiTable.LST_ObjectGet(0, 0, i, 0)) {
            scriptedPoints_.push_back(aiTable.OBJ_ObjRefGet(listed));
        }
    }

    if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn <= kDelayRaiseLimit) {
        m_EnemyInWave_Spawn_DelayBetweenEachSpawn = kMinDelay;
    }

    return total;
}

void EnemyInWave::counters() {
    m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer = kMinDelay;
    m_EnemyInWave_Spawn_CurrentCountSpawned = 0;
    m_EnemyInWave_Spawn_RequestCountSpawned = 0;
}

void EnemyInWave::update(f32 dt) {
    // 0x10171A10
    if (m_EnemyInWave_Spawn_WaitBeforeSpawn <= m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer) {
        // The delay is out and fewer were asked for than the count at start: one spawn
        if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer <= 0.0f &&
            m_EnemyInWave_Spawn_RequestCountSpawned < m_EnemyInWave_Spawn_CountAtStart) {
            OBJ* model = m_EnemyInWave_Spawn_ObjectToSpawn
                             ? g_AIFunctionTable->OBJ_IsLoaded(m_EnemyInWave_Spawn_ObjectToSpawn)
                             : nullptr;
            OBJ* spawnPoint = pick();

            if (spawn(model, spawnPoint, m_EnemyInWave_Spawn_Radius, 1)) {
                m_EnemyInWave_Spawn_RequestCountSpawned++;
                m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer = m_EnemyInWave_Spawn_DelayBetweenEachSpawn;
            }
        }

        m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer = m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer - dt;
    }

    m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer = dt + m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer;
    if (m_EnemyInWave_Spawn_CurrentCountSpawned == 0 ||
        m_EnemyInWave_Spawn_CurrentCountSpawned < m_EnemyInWave_Spawn_CountAtStart)
        return;

    // The first micro wave not done ((0x101EE850, 0x101EDAF0: a copy of the spawned list, unused)
    MicroWave* microWave = nullptr;
    for (MicroWave& candidate : m_EnemyInWave_ListMicroWave) {
        if (!candidate.done) {
            microWave = &candidate;
            break;
        }
    }

    if (!microWave) return;

    if (m_EnemyInWave_ListSpawned.size() <= microWave->threshold && !microWave->done) {
        if (microWave->waitTime < microWave->timer) {
            microWave->done = true;
            m_EnemyInWave_Spawn_CountAtStart += microWave->spawnCount;
        }

        microWave->timer = microWave->timer + dt;
    }
}

void EnemyInWave::prune() {
    // 0x10172F40
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;

    for (size_t i = 0; i < m_EnemyInWave_ListSpawned.size();) {
        OBJ* spawned = aiTable.SCR_ObjRefResolve(m_EnemyInWave_ListSpawned[i]);
        if (spawned && stands(spawned)) {
            i++;
            continue;
        }

        m_EnemyInWave_ListSpawned.erase(m_EnemyInWave_ListSpawned.begin() + i);  // (0x100930D0 / 0x1009B6D0)

        // A persistent wave spawns another for each one gone
        if (m_EnemyInWave_Spawn_IsPersistent) {
            OBJ* model =
                m_EnemyInWave_Spawn_ObjectToSpawn ? aiTable.OBJ_IsLoaded(m_EnemyInWave_Spawn_ObjectToSpawn) : nullptr;
            OBJ* spawnPoint = pick();

            if (spawn(model, spawnPoint, m_EnemyInWave_Spawn_Radius, 1)) {
                m_EnemyInWave_Spawn_RequestCountSpawned++;
                m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer = m_EnemyInWave_Spawn_DelayBetweenEachSpawn;
            }
        }
    }
}

u32 EnemyInWave::standing() const {
    u32 count = 0;

    for (OBJRef* reference : m_EnemyInWave_ListSpawned) {
        if (stands(g_AIFunctionTable->SCR_ObjRefResolve(reference))) count++;
    }

    return count;
}

void EnemyInWave::kill() {
    // 0x10170B40's loop
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;

    for (OBJRef* reference : m_EnemyInWave_ListSpawned) {
        OBJ* spawned = aiTable.SCR_ObjRefResolve(reference);
        if (!spawned) continue;

        if (Actor* actor = instanceOf<Actor>(spawned)) {
            if (EntityManager* entities = EntityManager::instance()) {
                entities->destroyAdd(actor);  // 0x1006D3D0, 0x102A7010
            }
        } else {
            aiTable.OBJ_DestroyRequest(spawned);
        }
    }

    m_EnemyInWave_ListSpawned.clear();
}

std::vector<EnemyInWave::SpawnNote> EnemyInWave::takeNotes() { return std::exchange(notes_, {}); }

size_t EnemyInWave::pointCount() const {
    return m_EnemyInWave_Filter_TypeForRandomSpawnPoint == kFilterScripted ? scriptedPoints_.size() : points_.size();
}

OBJ* EnemyInWave::point(size_t index) const {
    if (m_EnemyInWave_Filter_TypeForRandomSpawnPoint == kFilterScripted) {
        return index < scriptedPoints_.size() && scriptedPoints_[index]
                   ? g_AIFunctionTable->SCR_ObjRefResolve(scriptedPoints_[index])
                   : nullptr;
    }

    return index < points_.size() && points_[index] ? g_AIFunctionTable->OBJ_IsLoaded(points_[index]) : nullptr;
}

// The old enemy_in_wave_filter.cpp was not on the -ffp-contract=off list: its arithmetic is fused, as the DLL's.
#pragma clang fp contract(on)
// rabbids::EnemyInWave's scripted spawn search (0x10172780): the wave filter 2 rebuilds its list of
// spawn point indices each time it picks a point. docs/gameplay/zombies.md 3.4.
namespace {
constexpr f32 kDegreesToRadians = 0.017453292f;  // 0x1031EE38
constexpr f32 kRayShortfall = 0.1f;  // the first ray stops this far from the point (0x1031DC50)
constexpr i32 kQueryContext = 2;  // the casts' query context

// Whether a ray's first hit (if any) is a static body
bool firstHitStatic(const physics::Result* result) {
    if (!result || result->countGet() == 0) return false;
    return result->hitGet(0)->bodyStaticGet();
}
}  // namespace

void EnemyInWave::filterRebuild() {
    // 0x10172780
    filter_.clear();
    PlayerManager* players = PlayerManager::instance();
    Player* player = players ? players->slot(0) : nullptr;  // (FUN_102DBCF0(0): its slot active)
    if (!player || !player->actor || !player->actor->object) return;  // (player 1's: the host has one player)

    // Player 0's actor's position, the distance's origin
    const Gear::Vec3 playerPosition = player->actor->object->posGet();
    if (playerPosition.x == 0.0f && playerPosition.y == 0.0f && playerPosition.z == 0.0f) return;

    // The camera's object (the view's, vt+0x54): the rays' origin and the cone's axis
    CAM_BaseCamera* camera = player->cameras[0];
    OBJ* viewObject = camera ? camera->viewObject() : nullptr;
    if (!viewObject) return;
    const Gear::Vec3 cameraPosition = viewObject->posGet();  // vt+0x18
    const Gear::Vec3 cameraSight = viewObject->sightGet();  // vt+0x2C

    // The opening of the view: the playable actor's m_ViewDetection_OpeningAngleDegree_Max
    const f32 opening = player->actor->viewDetectionAngleMax() * kDegreesToRadians;

    // The two rays' queries and results, released at the end
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* firstParams = physicsInterface.queryParamsNew();  // vt+0xF4
    physics::Ray* firstRay = physicsInterface.rayNew();  // vt+0xBC
    physics::QueryParams* secondParams = physicsInterface.queryParamsNew();
    physics::Ray* secondRay = physicsInterface.rayNew();
    physics::Result* firstResult = nullptr;
    physics::Result* secondResult = nullptr;

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    for (size_t i = 0, scriptedCount = scriptedPoints_.size(); i < scriptedCount; i++) {
        OBJ* scriptedPoint = scriptedPoints_[i] ? aiTable.SCR_ObjRefResolve(scriptedPoints_[i]) : nullptr;
        if (!scriptedPoint) continue;
        if (aiTable.OBJ_CustomBitsGet(scriptedPoint) & kPointBusy) continue;
        const Gear::Vec3 position = scriptedPoint->posGet();  // vt+0x18

        // Its squared distance from the player's actor, between the radii squared
        const f32 fromPlayerX = position.x - playerPosition.x;
        const f32 fromPlayerY = position.y - playerPosition.y;
        const f32 fromPlayerZ = position.z - playerPosition.z;
        const f32 distanceSquared = fromPlayerY * fromPlayerY + fromPlayerX * fromPlayerX + fromPlayerZ * fromPlayerZ;

        if (searchMax_ * searchMax_ < distanceSquared) continue;
        if (distanceSquared < searchMin_ * searchMin_) continue;

        // The way from the camera to the point, normalised
        const f32 fromCameraX = position.x - cameraPosition.x;
        const f32 fromCameraY = position.y - cameraPosition.y;
        const f32 fromCameraZ = position.z - cameraPosition.z;
        const f32 inverseLength =
            1.0f / std::sqrt(fromCameraY * fromCameraY + fromCameraX * fromCameraX + fromCameraZ * fromCameraZ);
        const f32 directionX = fromCameraX * inverseLength;
        const f32 directionY = fromCameraY * inverseLength;
        const f32 directionZ = fromCameraZ * inverseLength;
        const f32 cosine = directionY * cameraSight.y + directionX * cameraSight.x + directionZ * cameraSight.z;
        const f32 angle = std::acos(cosine);
        const bool outside = cosine <= 0.0f || opening < angle;

        if (outside) {
            // Past the opening: listed (a point at 90 degrees or more inside it isn't)
            if (opening < angle) filter_.push_back(u32(i));
            continue;
        }

        // Inside the view: listed when static geometry stops the ray from the camera to the point (short
        // of it by a tenth of a metre) and the ray of the same length as the player's distance to the
        // point along the camera's sight
        const Gear::Vec3 toPoint{fromCameraX - directionX * kRayShortfall, fromCameraY - directionY * kRayShortfall,
                                 fromCameraZ - directionZ * kRayShortfall};
        firstRay->set(&cameraPosition, &toPoint);  // ray vt+8
        const f32 distance = std::sqrt(distanceSquared);
        const Gear::Vec3 along{cameraSight.x * distance, cameraSight.y * distance, cameraSight.z * distance};
        physics::World* world = physicsInterface.worldGet(0);

        // The first ray: camera to the point
        firstRay->commit();  // ray vt+0x10
        firstParams->commit();  // params vt+8
        if (firstResult) physicsInterface.resultRelease(firstResult);
        firstResult = physicsInterface.castRayWorld(kQueryContext, world, firstRay, 1, firstParams);

        // The second ray: along the sight
        secondRay->set(&cameraPosition, &along);
        secondRay->commit();
        secondParams->commit();
        if (secondResult) physicsInterface.resultRelease(secondResult);
        secondResult = physicsInterface.castRayWorld(kQueryContext, world, secondRay, 1, secondParams);

        physicsInterface.queriesRun(kQueryContext);  // vt+0xFC
        if (firstHitStatic(firstResult) && firstHitStatic(secondResult)) filter_.push_back(u32(i));
    }

    if (secondResult) physicsInterface.resultRelease(secondResult);
    physicsInterface.queryParamsRelease(secondParams);
    physicsInterface.rayRelease(secondRay);
    if (firstResult) physicsInterface.resultRelease(firstResult);
    physicsInterface.queryParamsRelease(firstParams);
    physicsInterface.rayRelease(firstRay);
}

#pragma clang fp contract(off)

namespace {
// The spawn's random placement: two steps of the gamecode's generator (DAT_1035C010), each scaled by one of these
constexpr f32 kInverseRandomRange = std::bit_cast<f32>(0x37000040u);  // 1 / 131071 (0x37000040)
constexpr f32 kTurnPerRandomStep = std::bit_cast<f32>(0x38491040u);  // 2 pi / 131071 (0x38491040)

// The ground under a spawn: the ray starts this far above the point and ends as far below, the hit lifted by the other
constexpr f32 kGroundRayRise = 0.5f;
constexpr f32 kGroundHitLift = 0.05f;  // 5 cm
constexpr i32 kGroundQueryContext = 0;
}  // namespace

// rabbids::EnemyInWave's spawn point and spawn (0x10170E00, 0x10171C00). docs/gameplay/zombies.md 3.4.
OBJ* EnemyInWave::pick() {
    // 0x10170E00
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const u32 count = u32(pointCount());

    switch (m_EnemyInWave_Spawn_TypePoint) {
        case kPointTypeHorde:
            return m_EnemyInWave_Spawn_HordePoint;
        case kPointTypeIndexed:
            return m_EnemyInWave_Spawn_IndexPoint < count ? point(m_EnemyInWave_Spawn_IndexPoint)
                                                          : m_EnemyInWave_Spawn_HordePoint;
        case kPointTypeRandom:
            break;
        default:
            return nullptr;
    }

    if (count == 0) return m_EnemyInWave_Spawn_HordePoint;

    // (with m_EnemyInWave_Spawn_DEBUG_DisplayPoint each point's custom bits read and its position
    // asked, for the debug display: none here)
    auto busy = [&](OBJ* candidate) { return (aiTable.OBJ_CustomBitsGet(candidate) & kPointBusy) != 0; };

    // The first point without the bit; none: null
    auto firstFree = [&]() -> OBJ* {
        for (u32 i = 0; i < count; i++) {
            if (!busy(point(i))) return point(i);
        }

        return nullptr;
    };

    // A filter's index drawn by the seeded generator; [I] the DLL turns an index past the count
    // into −1 but keeps one equal to it, and reads either outside the list (known-bugs #111): null
    auto filtered = [&]() -> u32 {
        const u32 drawn = u32(aiTable.MTH_IntRandSeed(0, i64(filter_.size())));
        u32 index = filter_[drawn];
        if (count < index) index = kIndexPastTheList;
        return index;
    };

    switch (m_EnemyInWave_Filter_TypeForRandomSpawnPoint) {
        case kFilterNone: {
            const u32 index = u32(aiTable.MTH_IntRandSeed(0, i64(count)));
            OBJ* candidate = point(index);
            return busy(candidate) ? firstFree() : candidate;
        }
        case kFilterIndices: {
            const u32 index = filter_.empty() ? u32(randomRange(0, i32(count))) : filtered();
            OBJ* candidate = point(index);
            return busy(candidate) ? firstFree() : candidate;
        }
        case kFilterScripted:
            // The filter rebuilt first (0x10172780), then one of its indices drawn: none when it is empty
            filterRebuild();
            if (filter_.empty()) return nullptr;
            return point(filtered());
        default:
            return nullptr;
    }
}

bool EnemyInWave::spawn(OBJ* model, OBJ* spawnPoint, f32 radius, i32 count) {
    // 0x10171C00
    if (!spawnPoint || !model) return false;
    // Ours (co-op, coop.md 12.66): a guest's horde makes none of its own; the host's horde's zombies are copied there (CoopLink), so
    // its wave asks as the host's does and stays waiting
    if (CoopLink::guest()) return true;
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    physics::Interface& physicsInterface = *g_physics_Interface;
    const Gear::Vec3 up{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
    Gear::Vec3 position = spawnPoint->posGet();  // vt+0x18

    for (; count != 0; count--) {
        if (0.0f < radius) {
            // Up to the radius along the point's sight (vt+0x2C), turned about its banking
            // (vt+0x34) by up to a full turn: two steps of the generator (DAT_1035C010), scaled by
            // 1 / 131071 (0x37000040) and 2π / 131071 (0x38491040)
            const f32 scale = radius * kInverseRandomRange;
            const f32 distance = f32(i32(g_zd_Random.step())) * scale;
            const Gear::Vec3 sight = spawnPoint->sightGet();
            Gear::Vec3 offset{distance * sight.x, sight.y * distance, sight.z * distance};
            const u32 turn = g_zd_Random.step();
            const Gear::Vec3 banking = spawnPoint->bankingGet();

            offset = turnAbout(offset, f32(i32(turn)) * kTurnPerRandomStep, banking);  // 0x10301500
            position = {offset.x + position.x, offset.y + position.y, offset.z + position.z};
        }

        // The ground under it: a ray from half a metre above to half a metre below, the hit 5 cm up
        physics::QueryParams* params = physicsInterface.queryParamsNew();  // vt+0xF4
        physics::Ray* ray = physicsInterface.rayNew();  // vt+0xBC
        const Gear::Vec3 down{-up.x, -up.y, -up.z};
        const Gear::Vec3 from{up.x * kGroundRayRise + position.x, up.y * kGroundRayRise + position.y,
                              up.z * kGroundRayRise + position.z};

        ray->set(&from, &down);  // ray vt+8
        physics::World* world = physicsInterface.worldGet(0);  // vt+0x1C
        ray->commit();  // ray vt+0x10
        params->commit();  // params vt+8
        physics::Result* result = physicsInterface.castRayWorld(kGroundQueryContext, world, ray, 1, params);  // vt+0x84
        physicsInterface.queriesRun(kGroundQueryContext);  // vt+0xFC

        if (result && result->countGet() != 0) {
            const Gear::Vec3 groundHit = result->hitGet(0)->position;  // +0x1C
            position = {up.x * kGroundHitLift + groundHit.x, up.y * kGroundHitLift + groundHit.y,
                        up.z * kGroundHitLift + groundHit.z};
        }

        if (instanceOf<Entity>(model)) {
            // An entity to spawn: a copy of it asked of the entity manager (0x102A70A0), its ready
            // callback 0x10171710 (the copy listed and counted, placed there, applied): [I] not
            // mirrored, every spawn of the data is a spawner's (docs/deviations.md T87)
        } else if (AI_Spawner_Template* spawner = instanceOf<AI_Spawner_Template>(model)) {  // 0x100931F0
            OBJ* made = spawner->spawn();  // 0x1023CF20
            spawner->hordeSpawnSet();  // +0x154 1, +0x140 0
            if (made) CoopLink::hordeSpawned(*spawner, made, 0);  // ours: the host names each of its horde's zombies
            Entity* entity = made ? instanceOf<Entity>(made) : nullptr;  // 0x1001AF10

            if (entity) {
                made->posSet(&position);  // vt+0x1C
                entity->object->posSet(&position);  // its entity's object's, the same
                m_EnemyInWave_ListSpawned.push_back(aiTable.OBJ_ObjRefGet(entity->object));  // (0x10006150, 0x10024890)
                m_EnemyInWave_Spawn_CurrentCountSpawned++;
            }

            notes_.push_back({entity != nullptr, position});
        } else {
            OBJ* copy = aiTable.OBJ_DuplicatePosSet(model, &position);
            aiTable.OBJ_ControlRenderSet(copy, 1);
            aiTable.OBJ_ControlApplySet(copy, 1);
        }

        if (result) physicsInterface.resultRelease(result);  // vt+0xB8
        physicsInterface.queryParamsRelease(params);  // vt+0xF8
        physicsInterface.rayRelease(ray);  // vt+0xC0
    }

    return true;
}

}  // namespace Rabbids
