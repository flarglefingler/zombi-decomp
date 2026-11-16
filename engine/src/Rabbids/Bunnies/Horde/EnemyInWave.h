#pragma once

#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::EnemyInWave (0x98 bytes, the wave's m_Wave_ListEnemyInWave): one kind of zombie a horde's
// wave spawns: m_EnemyInWave_Spawn_CountAtStart of the spawner m_EnemyInWave_Spawn_ObjectToSpawn,
// one every m_EnemyInWave_Spawn_DelayBetweenEachSpawn after m_EnemyInWave_Spawn_WaitBeforeSpawn,
// each at a spawn point (the horde's own object or one of its m_Horde_ListObjectSpawn), and more by
// its micro waves once few are left. It keeps what it spawned while they live. Two classes: MicroWave
// (0x2C bytes) and EnemyInWave (0x98 bytes), both plain reflected structs without a registered class of
// their own. The .cpp holds the wave's reset, update and prune, the scripted spawn search (filter 2) and
// the spawn itself.
// Was: enemy_in_wave.cpp, enemy_in_wave_filter.cpp, enemy_in_wave_spawn.cpp (wave 4.2); the header keeps its name.
// docs/gameplay/zombies.md 3.4.
namespace Rabbids {

// rabbids::MicroWave (0x2C bytes, m_EnemyInWave_ListMicroWave): once the enemy has spawned its
// count and at most m_MicroWave_Treshold of them live, after m_MicroWave_WaitTime,
// m_MicroWave_SpawnCount more. (No horde of the data has one.) [I] The fields' widths: no data
// to read them from (u32, f32, u32, f32, bool, as the code uses them)
struct MicroWave {
    explicit MicroWave(const reflx::View& values);
    u32 threshold = 0;   // +0x04 m_MicroWave_Treshold
    f32 waitTime = 0;    // +0x08 m_MicroWave_WaitTime
    u32 spawnCount = 0;  // +0x0C m_MicroWave_SpawnCount
    f32 timer = 0;       // +0x24 m_MicroWave_WaitTime_Timer
    bool done = false;   // +0x28 m_MicroWave_Done
    // (+0x10 the debug flag and +0x14 the wave's spawn objects, copied in by the reset: unread)
};

class EnemyInWave {
public:
    explicit EnemyInWave(const reflx::View& values);

    // 0x101710C0 (thiscall, with the wave's spawn objects, its horde point and the debug flag):
    // the filter type (+0) 0, the objects and the horde point taken, the total (+0x6C) the count
    // at start; each micro wave's timer and done cleared and its count added; the delay at least
    // 0.12 (when it's 0.06 or less). The count at start plus the micro waves' counts.
    u32 reset(const std::vector<u32>& points, OBJ* hordePoint);

    // The wave's reset's end (0x10171410): the delay's timer 0.12, nothing spawned or asked for
    void counters();

    // The wave's filter 1 (0x10171410): its spawn point indices (m_Wave_Filter_ListSpawnPointIndex,
    // into +0x80, 0x10093360), then the reset, the filter type 1 and the delay's minimum again
    u32 resetFiltered(const std::vector<u32>& points, OBJ* hordePoint, const std::vector<u32>& indices);

    // The wave's filter 2 (0x10171280): the reset, the filter type 2, the search's radii (+0x90 the
    // maximum, +0x94 the minimum), the points the engine's object list 0 (LST_ObjectNbGet /
    // LST_ObjectGet; scriptedPoints_). docs/gameplay/zombies.md 3.4
    u32 resetScripted(const std::vector<u32>& points, OBJ* hordePoint, f32 radiusMin, f32 radiusMax);

    // 0x10171A10: after the wait, a spawn each time the delay's timer is out while fewer were asked
    // for than the count; then the micro waves
    void update(f32 dt);

    // 0x10172F40: the spawned that are gone or dead (their actor's health at 0 and not reviving,
    // vt+0x180) dropped; with m_EnemyInWave_Spawn_IsPersistent, another spawned for each
    void prune();

    // How many it spawned still stand: their objects there and without an actor, or alive, or
    // reviving (the tests' loop: 0x101720A0, 0x101724C0)
    u32 standing() const;

    // Exec_KillWave's (0x10170B40): each spawned object there destroyed (an actor's through the
    // entity manager's destroy list, 0x102A7010; another's OBJ_DestroyRequest), the list emptied
    void kill();

    u32 spawned() const { return m_EnemyInWave_Spawn_CurrentCountSpawned; }                  // +0x38
    u32 total() const { return m_EnemyInWave_Spawn_CountTotalToAll; }                  // +0x6C
    size_t standingListed() const { return m_EnemyInWave_ListSpawned.size(); }     // +0x78
    void persistentSet(bool on) { m_EnemyInWave_Spawn_IsPersistent = on; }          // +0x30

    // Tools: the horde's log names its spawns (rabbids::AI_Horde)
    struct SpawnNote {
        bool spawned = false;
        Gear::Vec3 position;
    };

    std::vector<SpawnNote> takeNotes();

private:
    // 0x10170E00: the spawn point: by m_EnemyInWave_Spawn_TypePoint, 0 the horde's own object, 1
    // the list's m_EnemyInWave_Spawn_IndexPoint (the horde's object past the end), 2 a random one:
    // the filter's (by the seeded generator, MTH_IntRandSeed) or the list's (0x10046D90), a point
    // with custom bit 0x20000000 passed over for the first without it
    OBJ* pick();

    // 0x10171C00: `count` spawns of `model` at `spawnPoint` (moved by up to `radius` on a random
    // bearing, then down to the ground under it); false without a model or a point
    bool spawn(OBJ* model, OBJ* spawnPoint, f32 radius, i32 count);

    // The point list's element (its object loaded), null past the end; with filter 2 the engine's
    // object list 0's (scriptedPoints_)
    OBJ* point(size_t index) const;
    size_t pointCount() const;

    // 0x10172780 (EnemyInWave.cpp): filter 2's indices rebuilt from the list-0 points that lie
    // between the search radii (squared distances from player 0's actor, else player 1's) and are
    // out of the player's view (past m_ViewDetection_OpeningAngleDegree_Max of the camera's sight) or
    // inside it with both rays from the camera (to the point, and along the sight for the distance
    // to the point) stopped by static geometry
    void filterRebuild();

    i32 m_EnemyInWave_Filter_TypeForRandomSpawnPoint = 0;  // +0x00 m_EnemyInWave_Filter_TypeForRandomSpawnPoint
    f32 m_EnemyInWave_Spawn_WaitBeforeSpawn = 0;  // +0x08 m_EnemyInWave_Spawn_WaitBeforeSpawn
    f32 m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer = 0;  // +0x0C m_EnemyInWave_Spawn_WaitBeforeSpawn_Timer (never reset)
    u32 m_EnemyInWave_Spawn_ObjectToSpawn = 0;  // +0x10 m_EnemyInWave_Spawn_ObjectToSpawn (a key)
    u32 m_EnemyInWave_Spawn_CountAtStart = 0;  // +0x18 m_EnemyInWave_Spawn_CountAtStart
    i32 m_EnemyInWave_Spawn_TypePoint = 0;  // +0x1C m_EnemyInWave_Spawn_TypePoint
    u32 m_EnemyInWave_Spawn_IndexPoint = 0;  // +0x20 m_EnemyInWave_Spawn_IndexPoint
    f32 m_EnemyInWave_Spawn_Radius = 0;  // +0x28 m_EnemyInWave_Spawn_Radius
    f32 m_EnemyInWave_Spawn_DelayBetweenEachSpawn = 0;  // +0x2C m_EnemyInWave_Spawn_DelayBetweenEachSpawn
    bool m_EnemyInWave_Spawn_IsPersistent = false;  // +0x30 m_EnemyInWave_Spawn_IsPersistent
    f32 m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer = 0;  // +0x34 m_EnemyInWave_Spawn_DelayBetweenEachSpawn_Timer
    u32 m_EnemyInWave_Spawn_CurrentCountSpawned = 0;  // +0x38 m_EnemyInWave_Spawn_CurrentCountSpawned
    u32 m_EnemyInWave_Spawn_RequestCountSpawned = 0;  // +0x3C m_EnemyInWave_Spawn_RequestCountSpawned
    std::vector<MicroWave> m_EnemyInWave_ListMicroWave;  // +0x40 m_EnemyInWave_ListMicroWave
    std::vector<u32> points_;  // +0x54: the wave's spawn objects (keys)
    OBJ* m_EnemyInWave_Spawn_HordePoint = nullptr;  // +0x64 m_EnemyInWave_Spawn_HordePoint: the horde's object
    u32 m_EnemyInWave_Spawn_CountTotalToAll = 0;  // +0x6C m_EnemyInWave_Spawn_CountTotalToAll
    std::vector<OBJRef*> m_EnemyInWave_ListSpawned;  // +0x70 m_EnemyInWave_ListSpawned
    std::vector<u32> filter_;  // +0x80: the wave's spawn point indices (filter 1)
    f32 searchMax_ = 0, searchMin_ = 0;  // +0x90 / +0x94: filter 2's radii
    std::vector<OBJRef*> scriptedPoints_;  // +0x58 with filter 2: LST_ObjectGet(0, 0, i, 0)
    std::vector<SpawnNote> notes_;  // (tools)
};

}  // namespace Rabbids
