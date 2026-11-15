#include "rabbids/bunny/horde/enemy_in_wave.h"

#include <utility>

#include "rabbids/class_registration.h"
#include "rabbids/entity/actor.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/entity_manager.h"

namespace rabbids {

namespace {
// The delay's minimum (0x3DF5C28F) and the timer's start
constexpr f32 kMinDelay = 0.12f;

// A spawned zombie that still stands: its object there and without an actor, or alive (+0x1B4 > 0),
// or reviving (vt+0x180); null when its object is gone
bool stands(zd_OBJ* o) {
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
    filterType_ = v.i32Field("m_EnemyInWave_Filter_TypeForRandomSpawnPoint").value_or(0);
    wait_ = v.f32Field("m_EnemyInWave_Spawn_WaitBeforeSpawn").value_or(0.0f);
    waitTimer_ = v.f32Field("m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer").value_or(0.0f);
    model_ = v.keyField("m_EnemyInWave_Spawn_ObjectToSpawn").value_or(0);
    countAtStart_ = v.u32Field("m_EnemyInWave_Spawn_CountAtStart").value_or(0);
    typePoint_ = v.i32Field("m_EnemyInWave_Spawn_TypePoint").value_or(0);
    indexPoint_ = v.u32Field("m_EnemyInWave_Spawn_IndexPoint").value_or(0);
    radius_ = v.f32Field("m_EnemyInWave_Spawn_Radius").value_or(0.0f);
    delay_ = v.f32Field("m_EnemyInWave_Spawn_DelayBetweenEachSpawn").value_or(0.0f);
    persistent_ = v.boolField("m_EnemyInWave_Spawn_IsPersistent").value_or(false);
    delayTimer_ = v.f32Field("m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer").value_or(0.0f);
    spawned_ = v.u32Field("m_EnemyInWave_Spawn_CurrentCountSpawned").value_or(0);
    requested_ = v.u32Field("m_EnemyInWave_Spawn_RequestCountSpawned").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_EnemyInWave_ListMicroWave"); i < n; i++)
        micro_.emplace_back(v.element("m_EnemyInWave_ListMicroWave", i));
}

u32 EnemyInWave::reset(const std::vector<u32>& points, zd_OBJ* hordePoint) {
    // 0x101710C0
    points_ = points;          // (0x101E7DF0)
    hordePoint_ = hordePoint;  // (0x1000B810)
    filterType_ = 0;
    totalToAll_ = countAtStart_;
    u32 total = countAtStart_;
    for (MicroWave& m : micro_) {
        m.timer = 0;
        m.done = false;
        totalToAll_ += m.spawnCount;
        total += m.spawnCount;
    }
    if (delay_ <= 0.06f) delay_ = kMinDelay;
    return total;
}

u32 EnemyInWave::resetFiltered(const std::vector<u32>& points, zd_OBJ* hordePoint, const std::vector<u32>& indices) {
    // 0x10171410's filter 1
    filter_ = indices;  // (0x10093360)
    const u32 total = reset(points, hordePoint);
    filterType_ = 1;
    if (delay_ <= 0.06f) delay_ = kMinDelay;
    return total;
}

u32 EnemyInWave::resetScripted(const std::vector<u32>& points, zd_OBJ* hordePoint, f32 radiusMin, f32 radiusMax) {
    // 0x10171280
    const u32 total = reset(points, hordePoint);
    searchMax_ = radiusMax;
    filterType_ = 2;
    searchMin_ = radiusMin;
    // The points the engine's object list 0 (LST_ObjectNbGet(0, 0), LST_ObjectGet(0, 0, i, 0)), each
    // as a reference
    points_.clear();
    scriptedPoints_.clear();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (i64 i = 0, n = ai.LST_ObjectNbGet(0, 0); i < n; i++)
        if (zd_OBJ* o = ai.LST_ObjectGet(0, 0, i, 0)) scriptedPoints_.push_back(ai.OBJ_ObjRefGet(o));
    if (delay_ <= 0.06f) delay_ = kMinDelay;
    return total;
}

void EnemyInWave::counters() {
    delayTimer_ = kMinDelay;
    spawned_ = 0;
    requested_ = 0;
}

void EnemyInWave::update(f32 dt) {
    // 0x10171A10
    if (wait_ <= waitTimer_) {
        if (delayTimer_ <= 0.0f && requested_ < countAtStart_) {
            zd_OBJ* model = model_ ? g_AIFunctionTable->OBJ_IsLoaded(model_) : nullptr;
            zd_OBJ* p = pick();
            if (spawn(model, p, radius_, 1)) {
                requested_++;
                delayTimer_ = delay_;
            }
        }
        delayTimer_ = delayTimer_ - dt;
    }
    waitTimer_ = dt + waitTimer_;
    if (spawned_ == 0 || spawned_ < countAtStart_) return;
    // The first micro wave not done ((0x101EE850, 0x101EDAF0: a copy of the spawned list, unused)
    MicroWave* m = nullptr;
    for (MicroWave& c : micro_)
        if (!c.done) {
            m = &c;
            break;
        }
    if (!m) return;
    if (list_.size() <= m->threshold && !m->done) {
        if (m->waitTime < m->timer) {
            m->done = true;
            countAtStart_ += m->spawnCount;
        }
        m->timer = m->timer + dt;
    }
}

void EnemyInWave::prune() {
    // 0x10172F40
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (size_t i = 0; i < list_.size();) {
        zd_OBJ* o = ai.SCR_ObjRefResolve(list_[i]);
        if (o && stands(o)) {
            i++;
            continue;
        }
        list_.erase(list_.begin() + i);  // (0x100930D0 / 0x1009B6D0)
        if (persistent_) {
            zd_OBJ* model = model_ ? ai.OBJ_IsLoaded(model_) : nullptr;
            zd_OBJ* p = pick();
            if (spawn(model, p, radius_, 1)) {
                requested_++;
                delayTimer_ = delay_;
            }
        }
    }
}

u32 EnemyInWave::standing() const {
    u32 n = 0;
    for (zd_OBJRef* r : list_)
        if (stands(g_AIFunctionTable->SCR_ObjRefResolve(r))) n++;
    return n;
}

void EnemyInWave::kill() {
    // 0x10170B40's loop
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (zd_OBJRef* r : list_) {
        zd_OBJ* o = ai.SCR_ObjRefResolve(r);
        if (!o) continue;
        if (Actor* a = instanceOf<Actor>(o)) {
            if (EntityManager* m = EntityManager::instance()) m->destroyAdd(a);  // 0x1006D3D0, 0x102A7010
        } else {
            ai.OBJ_DestroyRequest(o);
        }
    }
    list_.clear();
}

std::vector<EnemyInWave::zd_SpawnNote> EnemyInWave::zd_TakeNotes() { return std::exchange(zd_notes_, {}); }

size_t EnemyInWave::pointCount() const { return filterType_ == 2 ? scriptedPoints_.size() : points_.size(); }

zd_OBJ* EnemyInWave::point(size_t i) const {
    if (filterType_ == 2)
        return i < scriptedPoints_.size() && scriptedPoints_[i] ? g_AIFunctionTable->SCR_ObjRefResolve(scriptedPoints_[i])
                                                               : nullptr;
    return i < points_.size() && points_[i] ? g_AIFunctionTable->OBJ_IsLoaded(points_[i]) : nullptr;
}

}  // namespace rabbids
