#include "Rabbids/Zombies/Horde/wave.h"

namespace rabbids {

Wave::Wave(const reflx::View& v) : test(v.structField("m_Wave_TrigTest")), exec(v.structField("m_Wave_TrigExec")) {
    canBeRun = v.boolField("m_Wave_CanBeRun").value_or(false);
    finished = v.boolField("m_Wave_IsFinished").value_or(false);
    spawnedCount = v.u32Field("m_Wave_Spawn_CurrentCountSpawned").value_or(0);
    canActivateNext = v.boolField("m_Wave_CanActivateNextWave").value_or(false);
    maxCount = v.u32Field("m_Wave_Spawn_MaxCountAtInit").value_or(0);
    m_Wave_Filter_ValueEnum = v.i32Field("m_Wave_Filter_ValueEnum").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_Wave_Filter_ListSpawnPointIndex"); i < n; i++)
        m_Wave_Filter_ListSpawnPointIndex.push_back(v.keyElement("m_Wave_Filter_ListSpawnPointIndex", i).value_or(0));
    m_Wave_ThresholdBeforeNextWave = v.u32Field("m_Wave_ThresholdBeforeNextWave").value_or(0);
    m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin =
        v.f32Field("m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin").value_or(0.0f);
    radiusMax_ = v.f32Field("m_Wave_Filter_SearchSpawnerInListScripted_RadiusMax").value_or(0.0f);
    for (size_t i = 0, n = v.arraySize("m_Wave_ListEnemyInWave"); i < n; i++)
        enemies.emplace_back(v.element("m_Wave_ListEnemyInWave", i));
}

void Wave::bind(MDF* owner) {
    test.bind(owner);
    exec.bind(owner);
}

void Wave::reset(const std::vector<u32>& points, OBJ* hordeObject, bool run) {
    // 0x10171410 (m_Name, when empty, "Wave Index %i"; the debug flag +0x138: unread)
    maxCount = 0;
    finished = false;
    canActivateNext = false;
    canBeRun = run;
    startedLogged = finishedLogged = false;
    for (EnemyInWave& e : enemies) {
        switch (m_Wave_Filter_ValueEnum) {
            case 0:
                maxCount += e.reset(points, hordeObject);
                break;                     // 0x101710C0
            case 1:
                maxCount += e.resetFiltered(points, hordeObject, m_Wave_Filter_ListSpawnPointIndex);
                break;
            case 2:
                maxCount += e.resetScripted(points, hordeObject, m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin,
                                            radiusMax_);
                break;  // 0x10171280
            default:
                break;
        }

        e.counters();
    }
}

void Wave::spawnUpdate(f32 dt) {
    // 0x10171B60
    if (!canBeRun) return;
    for (EnemyInWave& e : enemies) e.update(dt);  // 0x10171A10
}

void Wave::count() {
    // 0x10172660 (the debug flag handed to the enemies and their micro waves: unread)
    finished = true;
    spawnedCount = 0;
    u32 listed = 0;
    for (EnemyInWave& e : enemies) {
        spawnedCount += e.spawned();
        e.prune();  // 0x10172F40
        if (finished) finished = e.spawned() == e.total() && e.standingListed() == 0;
        listed += u32(e.standingListed());
    }

    if (!canActivateNext && maxCount <= spawnedCount) canActivateNext = listed <= m_Wave_ThresholdBeforeNextWave;
}

}  // namespace rabbids
