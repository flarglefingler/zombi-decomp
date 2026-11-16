#pragma once

#include <vector>

#include "Abi/handles.h"
#include "Rabbids/Zombies/Horde/enemy_in_wave.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::Wave (0x168 bytes, the horde's m_Horde_ListWave): a horde's wave, its enemies spawned
// while it runs (m_Wave_CanBeRun: the horde's first with m_Horde_AutomaticStartFirstWave, its test
// trigger's, the previous wave's end or a script's Exec_OnOffWave), finished once all it spawned
// are dead; it lets the next run once its count is out and at most m_Wave_ThresholdBeforeNextWave
// still stand. docs/gameplay/zombies.md 3.4.
namespace rabbids {

class Wave {
public:
    explicit Wave(const reflx::View& v);

    // [I] The triggers bound when the horde initialises (ai::Trigger::bind; the original binds
    // them at the load)
    void bind(MDF* owner);

    // 0x10171410 (with the horde's spawn objects, its object, the wave's index and whether it may
    // run): nothing counted (+0x160), not finished, not letting the next run, the spawn objects and
    // the horde's object taken (+0x13C, +0x14C), m_Wave_CanBeRun; each enemy reset by the filter
    // (m_Wave_Filter_ValueEnum: 0 its own reset, 1 with the wave's spawn point indices, 2 with the
    // scripted search: section 3.2) and its count added to the total, its counters cleared
    void reset(const std::vector<u32>& points, OBJ* hordeObject, bool canBeRun);

    // 0x10171B60: while it may run, each enemy's update (0x10171A10)
    void spawnUpdate(f32 dt);

    // 0x10172660: the count (+0x158) the sum of what the enemies spawned, each enemy's dead dropped
    // (0x10172F40), finished while every enemy spawned its total and none is listed; once the count
    // reaches the total, the next may run when at most the threshold are listed
    void count();

    bool canBeRun = false;            // +0x154 m_Wave_CanBeRun
    bool finished = false;            // +0x155 m_Wave_IsFinished
    u32 spawnedCount = 0;             // +0x158 m_Wave_Spawn_CurrentCountSpawned
    bool canActivateNext = false;     // +0x15C m_Wave_CanActivateNextWave
    u32 maxCount = 0;                 // +0x160 m_Wave_Spawn_MaxCountAtInit
    ai::Trigger test;                 // +0x08 m_Wave_TrigTest
    ai::Trigger exec;                 // +0xA8 m_Wave_TrigExec
    std::vector<EnemyInWave> enemies; // +0x128 m_Wave_ListEnemyInWave

    // Tools: the horde's log
    bool startedLogged = false, finishedLogged = false;

private:
    i32 m_Wave_Filter_ValueEnum = 0;                  // +0x88 m_Wave_Filter_ValueEnum
    std::vector<u32> m_Wave_Filter_ListSpawnPointIndex;        // +0x8C m_Wave_Filter_ListSpawnPointIndex
    u32 m_Wave_ThresholdBeforeNextWave = 0;               // +0x9C m_Wave_ThresholdBeforeNextWave
    f32 m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin = 0,
        radiusMax_ = 0;  // +0xA0 / +0xA4 m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin / Max
};

}  // namespace rabbids
