#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Handles.h"
#include "Rabbids/Bunnies/Horde/EnemyInWave.h"
#include "Rabbids/Triggers/Trigger.h"

// AI_Horde (header): a level's horde of zombies, its waves and the AI director.
//   Wave      one wave of a horde (0x168 bytes, the horde's m_Horde_ListWave): not registered, a struct of the horde
//   AI_Horde  rabbids::AI_Horde (hash 0xE28B93D9, registration 0x10173320, constructor 0x101703D0): the horde itself
//   AIDirector  rabbids::AIDirector (hash 0x2E48852C, registration 0x102A0AA0): the Wii U build's horde director,
//             registered on its own (its two script methods have their own table)
// Specified in docs/gameplay/zombies.md 3.4 (the horde and its waves) and docs/formats/census.md 2.1 (the director).
// Was: ai_horde.h, wave.h, ai_director.h (wave 4.2)

namespace Rabbids {

// rabbids::Wave (0x168 bytes, the horde's m_Horde_ListWave): a horde's wave, its enemies spawned
// while it runs (m_Wave_CanBeRun: the horde's first with m_Horde_AutomaticStartFirstWave, its test
// trigger's, the previous wave's end or a script's Exec_OnOffWave), finished once all it spawned
// are dead; it lets the next run once its count is out and at most m_Wave_ThresholdBeforeNextWave
// still stand. docs/gameplay/zombies.md 3.4.
class Wave {
public:
    explicit Wave(const reflx::View& values);

    // [I] The triggers bound when the horde initialises (ai::Trigger::bind; the original binds
    // them at the load)
    void bind(MDF* owner);

    // 0x10171410 (with the horde's spawn objects, its object, the wave's index and whether it may
    // run): nothing counted (+0x160), not finished, not letting the next run, the spawn objects and
    // the horde's object taken (+0x13C, +0x14C), m_Wave_CanBeRun; each enemy reset by the filter
    // (m_Wave_Filter_ValueEnum: 0 its own reset, 1 with the wave's spawn point indices, 2 with the
    // scripted search: section 3.2) and its count added to the total, its counters cleared
    void reset(const std::vector<u32>& points, OBJ* hordeObject, bool mayRun);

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
    bool startedLogged = false;
    bool finishedLogged = false;

private:
    i32 m_Wave_Filter_ValueEnum = 0;                  // +0x88 m_Wave_Filter_ValueEnum
    std::vector<u32> m_Wave_Filter_ListSpawnPointIndex;        // +0x8C m_Wave_Filter_ListSpawnPointIndex
    u32 m_Wave_ThresholdBeforeNextWave = 0;               // +0x9C m_Wave_ThresholdBeforeNextWave
    // +0xA0 / +0xA4 m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin / Max
    f32 m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin = 0;
    f32 radiusMax_ = 0;
};

// rabbids::AI_Horde (hash 0xE28B93D9, size 0x60, registration 0x10173320, constructor 0x101703D0,
// vtable 0x103330B8; base rabbids::AIBasic): a level's horde of zombies, a list of waves
// (Rabbids/Bunnies/Horde/AI_Horde.h) run in order while its object applies, each spawning its enemies
// through spawners at the horde's spawn points; when the last running wave is over the horde
// switches its object off, or starts again with m_Horde_LoopAtEnd. The scripts start and stop
// waves and test them (its eight methods). 25 in the data, 16 in the opening (the Nightmare's,
// M01a's two, the supermarket's and M03's twelve). docs/gameplay/zombies.md 3.4.
class AI_Horde final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Horde";

    // 0x101703D0 with the reflected fields (0x10173320)
    explicit AI_Horde(const reflx::View& values);

    // 0x10173320's methods (vt+0x28; AI_Horde.cpp): Exec_OnOffWave, Exec_KillWave,
    // Exec_OnOffPersistant, Test_WaveIsInProgress, Test_WaveCountSpawned, Test_WaveIsFinishSpawned,
    // Test_WaveThreshold, Test_HordeAllIsDead
    static void methodsRegister();

    // vt+0x14 (0x101731A0): the waves reset (0x10171690), the save's mask (+0x58) 0; with m_Horde_Save
    // the save's record of the finished waves (0x10171940: SM 0x101BE0D0) restored (the save
    // manager's hordeRead / hordeWrite). [I] The
    // waves' triggers bound here (ai::Trigger::bind; the original binds them at the load)
    void init() override;

    // vt+0x1C (0x10251910): vt+0x48 (0x101709D0) with dt; vt+0x4C and vt+0x50 nothing (0x1019F8A0)
    void update(f32 dt) override;

    std::vector<Wave>& waves() { return waves_; }  // +0x48 m_Horde_ListWave (+0x4C data, +0x50 count)

private:
    // 0x10171690: every wave reset with the horde's spawn objects and its object, the first able to
    // run with m_Horde_AutomaticStartFirstWave
    void wavesReset();

    // (tools) a line of the horde's log
    void log(i32 wave, i32 what, i32 enemy, const char* text) const;

    bool m_Horde_AutomaticStartFirstWave = false;  // +0x30 m_Horde_AutomaticStartFirstWave
    bool m_Horde_LoopAtEnd = false;                // +0x31 m_Horde_LoopAtEnd
    bool m_Horde_Save = false;                     // +0x32 m_Horde_Save

    // (+0x33 m_DEBUG_TraceLog, +0x34 m_DEBUG_DisplaySpawnPoint: the debug output, unread)
    std::vector<u32> m_Horde_ListObjectSpawn;          // +0x38 m_Horde_ListObjectSpawn (keys)
    std::vector<Wave> waves_;               // +0x48
    u32 saveMask_ = 0;                      // +0x58: the finished waves the save holds
};

// rabbids::AIDirector (AIDirector.obj's AI in the kit world _kit_interne; hash 0x2E48852C, size 0x430,
// registration 0x102A0AA0, vtable 0x10349728): the horde director of the Wii U build. Its data
// (m_isActive 0, no pattern, docs/formats/census.md 2.1) leaves it dormant, but it is one of the AI
// manager's managers (the slot +0x60), and its start is the one thing of it that shows: it reseeds the
// engine's seeded generator, which the hordes' spawn points draw from.
//
// What is mirrored: the attach (vt+0x0C, 0x102A05D0: the AI manager's +0x60) and the start (vt+0x48,
// 0x1029F3C0): the reseed. Not mirrored, as nothing reads them: the start's other writes (the settings
// copy +0x314 to +0x394, the timers and counters it resets, the TIME_Get stamp), and its branch for
// objects in the engine's list 2 (it registers them and calls 0x1029C800 / 0x1029C4B0 / 0x1029C3A0): no
// object of the data has list 2's bit (m_ListFlagInit bit 2: a census of the 41,326 objects finds bits
// 0, 5, 6, 7 and 15 only), the DLL never calls OBJ_ListSet (no call site in abi_map.csv), so the branch
// and the update (0x1029FF80, which the AI manager calls every frame and which returns unless list 2
// holds an object) never run. The notices the game sends it (0x1029F730 and 0x1029F290 from the
// MapOverwriter, OT-0736) act on state those two don't read: only the dataset id below is read. [I] Whether
// a data script puts an object in list 2 (OBJ_ListSet from an SCR stream) is not scanned for.
//
// The dataset id (+0x418, +0x41C, +0x420, +0x424, +0x428): the one part of its state the campaign reads, by
// rabbids::Section_LD's start (Bunnies/Spawning/Section_LD.h), which picks its paths by it. The MapOverwriter's init
// sets +0x418 (its m_Mission_Forced2: -1 unless a world says otherwise) and +0x420 (its m_priority) with 0x1029F730
// and, when its m_AIDirector_IsUsed is off, +0x428's flags with 0x1029F290; the director's own start copies +0x41C
// (the mission a script set, Exec_AIDirector_MissionSet) over +0x418 unless it is -1. Nothing in the data calls the
// two methods that write +0x41C and +0x424 (tools/level_scripts.py --methods), so the id is the MapOverwriter's.
class AIDirector final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AIDirector";

    explicit AIDirector(const reflx::View& values);
    ~AIDirector() override;

    // vt+0x0C (0x102A05D0): the AI manager's +0x60
    void init() override;

    // vt+0x48 (0x1029F3C0), the AI manager's init runs it between the interest manager's and the
    // sound manager's: MTH_RandSeedSet(MTH_IntRand(0, 100000))
    void directorStart();

    // 0x10246DE0's id: +0x418, or +0x41C when the byte +0x424 is set (by Exec_AIDirector_MissionSet)
    i32 datasetId() const { return missionSet_ ? missionForced_ : dataset_; }

    // 0x1029F730 (the MapOverwriter's init): +0x418 the dataset id, +0x420 the priority
    void datasetSet(i32 dataset, i32 priority) {
        dataset_ = dataset;
        priority_ = priority;
    }

    // 0x1029F290 (the MapOverwriter's init without m_AIDirector_IsUsed): +0x428's bit 0 from the argument, bit 1 set
    void usedSet(bool used) { flags_ = (flags_ & ~1u) | (used ? 1u : 0u) | 2u; }

    // Exec_AIDirector_MissionSet (0x1029F360): +0x424 set, +0x41C the mission, the world reinitialised
    void missionSet(i32 mission);

    // Test_AIDirector_MissionGet (0x1029FDB0): the dataset id is the mission (or, with the inverse, isn't)
    bool missionIs(i32 mission, bool inverse) const { return dataset_ == mission ? !inverse : inverse; }

    // The two script methods' registration (after the class's, 0x102A0AA0)
    static void methodsRegister();

private:
    i32 dataset_ = -1;         // +0x418 (the constructor's -1)
    i32 missionForced_ = -1;   // +0x41C
    i32 priority_ = 0;         // +0x420
    bool missionSet_ = false;  // +0x424
    u32 flags_ = 0;            // +0x428
};

}  // namespace Rabbids
