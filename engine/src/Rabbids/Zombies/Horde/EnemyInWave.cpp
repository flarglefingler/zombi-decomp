#include "Rabbids/Zombies/Horde/EnemyInWave.h"

#include <utility>
#include <cmath>
#include <bit>

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Abi/Physics.h"
#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Library/Random.h"

// EnemyInWave (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   enemy_in_wave.cpp                  (no class of its own)
//   enemy_in_wave_filter.cpp           (no class of its own)
//   enemy_in_wave_spawn.cpp            (no class of its own)

namespace Rabbids {

namespace {
// The delay's minimum (0x3DF5C28F) and the timer's start
constexpr f32 kMinDelay = 0.12f;

// A spawned zombie that still stands: its object there and without an actor, or alive (+0x1B4 > 0),
// or reviving (vt+0x180); null when its object is gone
bool stands(OBJ* o) {
    if (!o) return false;
    const Actor* a = instanceOf<Actor>(o);  // 0x10090330
    return !a || 0.0f < a->health() || a->reviving();
}
}  // namespace

MicroWave::MicroWave(const reflx::View& v) {
    threshold = v.u32Field("m_MicroWave_Treshold").value_or(0);
    waitTime = v.f32Field("m_MicroWave_WaitTime").value_or(0.0f);
    spawnCount = v.u32Field("m_MicroWave_SpawnCount").value_or(0);
    timer = v.f32Field("m_MicroWave_WaitTime_Timer").value_or(0.0f);
    done = v.boolField("m_MicroWave_Done").value_or(false);
}

EnemyInWave::EnemyInWave(const reflx::View& v) {
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint =
        v.i32Field("m_EnemyInWave_Filter_TypeForRandomSpawnPoint").value_or(0);
    m_EnemyInWave_Spawn_WaitBeforeSpawn = v.f32Field("m_EnemyInWave_Spawn_WaitBeforeSpawn").value_or(0.0f);
    m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer = v.f32Field("m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer").value_or(0.0f);
    m_EnemyInWave_Spawn_ObjectToSpawn = v.keyField("m_EnemyInWave_Spawn_ObjectToSpawn").value_or(0);
    m_EnemyInWave_Spawn_CountAtStart = v.u32Field("m_EnemyInWave_Spawn_CountAtStart").value_or(0);
    m_EnemyInWave_Spawn_TypePoint = v.i32Field("m_EnemyInWave_Spawn_TypePoint").value_or(0);
    m_EnemyInWave_Spawn_IndexPoint = v.u32Field("m_EnemyInWave_Spawn_IndexPoint").value_or(0);
    m_EnemyInWave_Spawn_Radius = v.f32Field("m_EnemyInWave_Spawn_Radius").value_or(0.0f);
    m_EnemyInWave_Spawn_DelayBetweenEachSpawn = v.f32Field("m_EnemyInWave_Spawn_DelayBetweenEachSpawn").value_or(0.0f);
    m_EnemyInWave_Spawn_IsPersistent = v.boolField("m_EnemyInWave_Spawn_IsPersistent").value_or(false);
    m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer =
        v.f32Field("m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer").value_or(0.0f);
    m_EnemyInWave_Spawn_CurrentCountSpawned = v.u32Field("m_EnemyInWave_Spawn_CurrentCountSpawned").value_or(0);
    m_EnemyInWave_Spawn_RequestCountSpawned = v.u32Field("m_EnemyInWave_Spawn_RequestCountSpawned").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_EnemyInWave_ListMicroWave"); i < n; i++)
        m_EnemyInWave_ListMicroWave.emplace_back(v.element("m_EnemyInWave_ListMicroWave", i));
}

u32 EnemyInWave::reset(const std::vector<u32>& points, OBJ* hordePoint) {
    // 0x101710C0
    points_ = points;          // (0x101E7DF0)
    m_EnemyInWave_Spawn_HordePoint = hordePoint;  // (0x1000B810)
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint = 0;
    m_EnemyInWave_Spawn_CountTotalToAll = m_EnemyInWave_Spawn_CountAtStart;
    u32 total = m_EnemyInWave_Spawn_CountAtStart;
    for (MicroWave& m : m_EnemyInWave_ListMicroWave) {
        m.timer = 0;
        m.done = false;
        m_EnemyInWave_Spawn_CountTotalToAll += m.spawnCount;
        total += m.spawnCount;
    }

    if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn <= 0.06f) m_EnemyInWave_Spawn_DelayBetweenEachSpawn = kMinDelay;
    return total;
}

u32 EnemyInWave::resetFiltered(const std::vector<u32>& points, OBJ* hordePoint, const std::vector<u32>& indices) {
    // 0x10171410's filter 1
    filter_ = indices;  // (0x10093360)
    const u32 total = reset(points, hordePoint);
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint = 1;
    if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn <= 0.06f) m_EnemyInWave_Spawn_DelayBetweenEachSpawn = kMinDelay;

    return total;
}

u32 EnemyInWave::resetScripted(const std::vector<u32>& points, OBJ* hordePoint, f32 radiusMin, f32 radiusMax) {
    // 0x10171280
    const u32 total = reset(points, hordePoint);
    searchMax_ = radiusMax;
    m_EnemyInWave_Filter_TypeForRandomSpawnPoint = 2;
    searchMin_ = radiusMin;

    // The points the engine's object list 0 (LST_ObjectNbGet(0, 0), LST_ObjectGet(0, 0, i, 0)), each
    // as a reference
    points_.clear();
    scriptedPoints_.clear();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (i64 i = 0, n = ai.LST_ObjectNbGet(0, 0); i < n; i++)
        if (OBJ* o = ai.LST_ObjectGet(0, 0, i, 0)) scriptedPoints_.push_back(ai.OBJ_ObjRefGet(o));
    if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn <= 0.06f) m_EnemyInWave_Spawn_DelayBetweenEachSpawn = kMinDelay;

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
        if (m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer <= 0.0f &&
            m_EnemyInWave_Spawn_RequestCountSpawned < m_EnemyInWave_Spawn_CountAtStart) {
            OBJ* model = m_EnemyInWave_Spawn_ObjectToSpawn
                             ? g_AIFunctionTable->OBJ_IsLoaded(m_EnemyInWave_Spawn_ObjectToSpawn)
                             : nullptr;
            OBJ* p = pick();
            if (spawn(model, p, m_EnemyInWave_Spawn_Radius, 1)) {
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
    MicroWave* m = nullptr;
    for (MicroWave& c : m_EnemyInWave_ListMicroWave)
        if (!c.done) {
            m = &c;
            break;
        }
    if (!m) return;
    if (m_EnemyInWave_ListSpawned.size() <= m->threshold && !m->done) {
        if (m->waitTime < m->timer) {
            m->done = true;
            m_EnemyInWave_Spawn_CountAtStart += m->spawnCount;
        }

        m->timer = m->timer + dt;
    }
}

void EnemyInWave::prune() {
    // 0x10172F40
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (size_t i = 0; i < m_EnemyInWave_ListSpawned.size();) {
        OBJ* o = ai.SCR_ObjRefResolve(m_EnemyInWave_ListSpawned[i]);
        if (o && stands(o)) {
            i++;
            continue;
        }

        m_EnemyInWave_ListSpawned.erase(m_EnemyInWave_ListSpawned.begin() + i);  // (0x100930D0 / 0x1009B6D0)
        if (m_EnemyInWave_Spawn_IsPersistent) {
            OBJ* model =
                m_EnemyInWave_Spawn_ObjectToSpawn ? ai.OBJ_IsLoaded(m_EnemyInWave_Spawn_ObjectToSpawn) : nullptr;
            OBJ* p = pick();
            if (spawn(model, p, m_EnemyInWave_Spawn_Radius, 1)) {
                m_EnemyInWave_Spawn_RequestCountSpawned++;
                m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer = m_EnemyInWave_Spawn_DelayBetweenEachSpawn;
            }
        }
    }
}

u32 EnemyInWave::standing() const {
    u32 n = 0;
    for (OBJRef* r : m_EnemyInWave_ListSpawned)
        if (stands(g_AIFunctionTable->SCR_ObjRefResolve(r))) n++;
    return n;
}

void EnemyInWave::kill() {
    // 0x10170B40's loop
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (OBJRef* r : m_EnemyInWave_ListSpawned) {
        OBJ* o = ai.SCR_ObjRefResolve(r);
        if (!o) continue;
        if (Actor* a = instanceOf<Actor>(o)) {
            if (EntityManager* m = EntityManager::instance()) m->destroyAdd(a);  // 0x1006D3D0, 0x102A7010
        } else {
            ai.OBJ_DestroyRequest(o);
        }
    }

    m_EnemyInWave_ListSpawned.clear();
}

std::vector<EnemyInWave::SpawnNote> EnemyInWave::takeNotes() { return std::exchange(notes_, {}); }

size_t EnemyInWave::pointCount() const {
    return m_EnemyInWave_Filter_TypeForRandomSpawnPoint == 2 ? scriptedPoints_.size() : points_.size();
}

OBJ* EnemyInWave::point(size_t i) const {
    if (m_EnemyInWave_Filter_TypeForRandomSpawnPoint == 2)
        return i < scriptedPoints_.size() && scriptedPoints_[i]
                   ? g_AIFunctionTable->SCR_ObjRefResolve(scriptedPoints_[i])
                   : nullptr;

    return i < points_.size() && points_[i] ? g_AIFunctionTable->OBJ_IsLoaded(points_[i]) : nullptr;
}

// The old enemy_in_wave_filter.cpp was not on the -ffp-contract=off list: its arithmetic is fused, as the DLL's.
#pragma clang fp contract(on)
// rabbids::EnemyInWave's scripted spawn search (0x10172780): the wave filter 2 rebuilds its list of
// spawn point indices each time it picks a point. docs/gameplay/zombies.md 3.4.
namespace {
constexpr u32 kPointBusy = 0x20000000;       // a spawn point's custom bit that passes it over
constexpr f32 kDegreesToRadians = 0.017453292f;  // 0x1031EE38
constexpr f32 kRayShortfall = 0.1f;          // the first ray stops this far from the point (0x1031DC50)
constexpr i32 kQueryContext = 2;             // the casts' query context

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
    const Gear::Vec3 cameraSight = viewObject->sightGet();   // vt+0x2C

    // The opening of the view: the playable actor's m_ViewDetection_OpeningAngleDegree_Max
    const f32 opening = player->actor->viewDetectionAngleMax() * kDegreesToRadians;

    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* firstParams = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* firstRay = phys.rayNew();                     // vt+0xBC
    physics::QueryParams* secondParams = phys.queryParamsNew();
    physics::Ray* secondRay = phys.rayNew();
    physics::Result* firstResult = nullptr;
    physics::Result* secondResult = nullptr;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (size_t i = 0, n = scriptedPoints_.size(); i < n; i++) {
        OBJ* point = scriptedPoints_[i] ? ai.SCR_ObjRefResolve(scriptedPoints_[i]) : nullptr;
        if (!point) continue;
        if (ai.OBJ_CustomBitsGet(point) & kPointBusy) continue;
        const Gear::Vec3 position = point->posGet();  // vt+0x18

        // Its squared distance from the player's actor, between the radii squared
        const f32 px = position.x - playerPosition.x;
        const f32 py = position.y - playerPosition.y;
        const f32 pz = position.z - playerPosition.z;
        const f32 distanceSquared = py * py + px * px + pz * pz;

        if (searchMax_ * searchMax_ < distanceSquared) continue;
        if (distanceSquared < searchMin_ * searchMin_) continue;

        // The way from the camera to the point, normalised
        const f32 wx = position.x - cameraPosition.x;
        const f32 wy = position.y - cameraPosition.y;
        const f32 wz = position.z - cameraPosition.z;
        const f32 inverseLength = 1.0f / std::sqrt(wy * wy + wx * wx + wz * wz);
        const f32 nx = wx * inverseLength;
        const f32 ny = wy * inverseLength;
        const f32 nz = wz * inverseLength;
        const f32 cosine = ny * cameraSight.y + nx * cameraSight.x + nz * cameraSight.z;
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
        const Gear::Vec3 toPoint{wx - nx * kRayShortfall, wy - ny * kRayShortfall, wz - nz * kRayShortfall};
        firstRay->set(&cameraPosition, &toPoint);  // ray vt+8
        const f32 distance = std::sqrt(distanceSquared);
        const Gear::Vec3 along{cameraSight.x * distance, cameraSight.y * distance, cameraSight.z * distance};
        physics::World* world = phys.worldGet(0);

        firstRay->commit();       // ray vt+0x10
        firstParams->commit();    // params vt+8
        if (firstResult) phys.resultRelease(firstResult);
        firstResult = phys.castRayWorld(kQueryContext, world, firstRay, 1, firstParams);
        secondRay->set(&cameraPosition, &along);
        secondRay->commit();
        secondParams->commit();
        if (secondResult) phys.resultRelease(secondResult);
        secondResult = phys.castRayWorld(kQueryContext, world, secondRay, 1, secondParams);
        phys.queriesRun(kQueryContext);  // vt+0xFC
        if (firstHitStatic(firstResult) && firstHitStatic(secondResult)) filter_.push_back(u32(i));
    }

    if (secondResult) phys.resultRelease(secondResult);
    phys.queryParamsRelease(secondParams);
    phys.rayRelease(secondRay);
    if (firstResult) phys.resultRelease(firstResult);
    phys.queryParamsRelease(firstParams);
    phys.rayRelease(firstRay);
}

#pragma clang fp contract(off)
// rabbids::EnemyInWave's spawn point and spawn (0x10170E00, 0x10171C00). docs/gameplay/zombies.md 3.4.
OBJ* EnemyInWave::pick() {
    // 0x10170E00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 n = u32(pointCount());
    switch (m_EnemyInWave_Spawn_TypePoint) {
        case 0:
            return m_EnemyInWave_Spawn_HordePoint;
        case 1:
            return m_EnemyInWave_Spawn_IndexPoint < n ? point(m_EnemyInWave_Spawn_IndexPoint)
                                                      : m_EnemyInWave_Spawn_HordePoint;
        case 2:
            break;
        default:
            return nullptr;
    }

    if (n == 0) return m_EnemyInWave_Spawn_HordePoint;

    // (with m_EnemyInWave_Spawn_DEBUG_DisplayPoint each point's custom bits read and its position
    // asked, for the debug display: none here)
    auto busy = [&](OBJ* o) { return (ai.OBJ_CustomBitsGet(o) & kPointBusy) != 0; };

    // The first point without the bit; none: null
    auto firstFree = [&]() -> OBJ* {
        for (u32 i = 0; i < n; i++)
            if (!busy(point(i))) return point(i);
        return nullptr;
    };

    // A filter's index drawn by the seeded generator; [I] the DLL turns an index past the count
    // into −1 but keeps one equal to it, and reads either outside the list (known-bugs #111): null
    auto filtered = [&]() -> u32 {
        const u32 r = u32(ai.MTH_IntRandSeed(0, i64(filter_.size())));
        u32 index = filter_[r];
        if (n < index) index = 0xFFFFFFFFu;
        return index;
    };

    switch (m_EnemyInWave_Filter_TypeForRandomSpawnPoint) {
        case 0: {
            const u32 index = u32(ai.MTH_IntRandSeed(0, i64(n)));
            OBJ* o = point(index);
            return busy(o) ? firstFree() : o;
        }
        case 1: {
            const u32 index = filter_.empty() ? u32(randomRange(0, i32(n))) : filtered();
            OBJ* o = point(index);
            return busy(o) ? firstFree() : o;
        }
        case 2:
            // The filter rebuilt first (0x10172780), then one of its indices drawn: none when it is empty
            filterRebuild();
            if (filter_.empty()) return nullptr;
            return point(filtered());
        default:
            return nullptr;
    }
}

bool EnemyInWave::spawn(OBJ* model, OBJ* point, f32 radius, i32 count) {
    // 0x10171C00
    if (!point || !model) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    const Gear::Vec3 up{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
    Gear::Vec3 pos = point->posGet();    // vt+0x18

    for (; count != 0; count--) {
        if (0.0f < radius) {
            // Up to the radius along the point's sight (vt+0x2C), turned about its banking
            // (vt+0x34) by up to a full turn: two steps of the generator (DAT_1035C010), scaled by
            // 1 / 131071 (0x37000040) and 2π / 131071 (0x38491040)
            const f32 scale = radius * std::bit_cast<f32>(0x37000040u);
            const f32 dist = f32(i32(g_zd_Random.step())) * scale;
            const Gear::Vec3 sight = point->sightGet();
            Gear::Vec3 off{dist * sight.x, sight.y * dist, sight.z * dist};
            const u32 turn = g_zd_Random.step();
            const Gear::Vec3 banking = point->bankingGet();

            off = turnAbout(off, f32(i32(turn)) * std::bit_cast<f32>(0x38491040u), banking);  // 0x10301500
            pos = {off.x + pos.x, off.y + pos.y, off.z + pos.z};
        }

        // The ground under it: a ray from half a metre above to half a metre below, the hit 5 cm up
        physics::QueryParams* params = phys.queryParamsNew();  // vt+0xF4
        physics::Ray* ray = phys.rayNew();                     // vt+0xBC
        const Gear::Vec3 down{-up.x, -up.y, -up.z};
        const Gear::Vec3 from{up.x * 0.5f + pos.x, up.y * 0.5f + pos.y, up.z * 0.5f + pos.z};

        ray->set(&from, &down);                                   // ray vt+8
        physics::World* world = phys.worldGet(0);              // vt+0x1C
        ray->commit();                                            // ray vt+0x10
        params->commit();                                         // params vt+8
        physics::Result* result = phys.castRayWorld(0, world, ray, 1, params);  // vt+0x84
        phys.queriesRun(0);                                       // vt+0xFC
        if (result && result->countGet() != 0) {
            const Gear::Vec3 h = result->hitGet(0)->position;    // +0x1C
            pos = {up.x * 0.05f + h.x, up.y * 0.05f + h.y, up.z * 0.05f + h.z};
        }

        if (instanceOf<Entity>(model)) {
            // An entity to spawn: a copy of it asked of the entity manager (0x102A70A0), its ready
            // callback 0x10171710 (the copy listed and counted, placed there, applied): [I] not
            // mirrored, every spawn of the data is a spawner's (docs/deviations.md T87)
        } else if (AI_Spawner_Template* t = instanceOf<AI_Spawner_Template>(model)) {  // 0x100931F0
            OBJ* made = t->spawn();  // 0x1023CF20
            t->hordeSpawnSet();         // +0x154 1, +0x140 0
            Entity* e = made ? instanceOf<Entity>(made) : nullptr;  // 0x1001AF10
            if (e) {
                made->posSet(&pos);       // vt+0x1C
                e->object->posSet(&pos);  // its entity's object's, the same
                m_EnemyInWave_ListSpawned.push_back(ai.OBJ_ObjRefGet(e->object));  // (0x10006150, 0x10024890)
                m_EnemyInWave_Spawn_CurrentCountSpawned++;
            }

            notes_.push_back({e != nullptr, pos});
        } else {
            OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);
        }

        if (result) phys.resultRelease(result);  // vt+0xB8
        phys.queryParamsRelease(params);         // vt+0xF8
        phys.rayRelease(ray);                    // vt+0xC0
    }

    return true;
}

}  // namespace Rabbids
