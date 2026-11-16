#include "Rabbids/Zombies/Horde/enemy_in_wave.h"

#include <utility>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/entity_manager.h"

namespace rabbids {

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

}  // namespace rabbids
