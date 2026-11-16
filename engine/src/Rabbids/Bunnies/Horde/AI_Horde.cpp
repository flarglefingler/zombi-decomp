#include "Rabbids/Bunnies/Horde/AI_Horde.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Gear/Logging/Trace.h"

// AI_Horde (source): the horde of zombies, its waves and the AI director, in this order:
//   AI_Horde  the horde: its constructor, init, update (the waves run in order), its log lines, its eight script methods
//   Wave      one wave of the horde (reset, spawn update, count)
//   AIDirector  the Wii U build's horde director: only its start (the reseed) and its mission id are live
// The classes and their addresses are described in AI_Horde.h; the docs that specify them are
// docs/gameplay/zombies.md 3.4 (the horde and its waves) and docs/formats/census.md 2.1 (the director's data).
// Was: ai_horde.cpp, ai_horde_methods.cpp, wave.cpp, ai_director.cpp (wave 4.2)

namespace Rabbids {

namespace {

// The horde's log lines (AI_Horde::log's `what`, read by the tools' event printer: FlowEvent::kHorde in Abi/Inspection.h)
constexpr i32 kLogWaveRuns = 1;           // a wave starts to run
constexpr i32 kLogEnemySpawn = 2;         // an enemy of a wave spawned (or the spawner made none)
constexpr i32 kLogWaveFinished = 3;       // a wave is finished
constexpr i32 kLogHordeSwitchedOff = 4;   // the last running wave is over: the object is switched off
constexpr i32 kLogHordeStartedAgain = 5;  // the last running wave is over, m_Horde_LoopAtEnd: the waves start again

// The wave filter's m_Wave_Filter_ValueEnum: how a wave's enemies find their spawn points
constexpr i32 kFilterOwnReset = 0;          // the enemy's own reset
constexpr i32 kFilterSpawnPointIndices = 1;  // with the wave's spawn point indices
constexpr i32 kFilterScriptedSearch = 2;     // with the scripted search (radius min and max)

// The save's record of the finished waves is one bit per wave in a 32-bit mask (+0x58)
constexpr size_t kSavedWaveLimit = 32;

// The size of the "(x, y, z)" text of a spawn line
constexpr size_t kPositionTextSize = 64;

// AIDirector::directorStart: MTH_IntRand(0, 100000) seeds the engine's generator (0x1029F3C0)
constexpr i32 kDirectorSeedRangeEnd = 100000;

}  // namespace

AI_Horde::AI_Horde(const reflx::View& values) {
    // 0x101703D0 and the reflected fields (0x10173320; the wave's struct, the enemy's and the micro
    // wave's registrations)
    m_Horde_AutomaticStartFirstWave = values.boolField("m_Horde_AutomaticStartFirstWave").value_or(false);
    m_Horde_LoopAtEnd = values.boolField("m_Horde_LoopAtEnd").value_or(false);
    m_Horde_Save = values.boolField("m_Horde_Save").value_or(false);

    for (size_t i = 0, spawnCount = values.arraySize("m_Horde_ListObjectSpawn"); i < spawnCount; i++)
        m_Horde_ListObjectSpawn.push_back(values.keyElement("m_Horde_ListObjectSpawn", i).value_or(0));

    for (size_t i = 0, waveCount = values.arraySize("m_Horde_ListWave"); i < waveCount; i++)
        waves_.emplace_back(values.element("m_Horde_ListWave", i));
}

void AI_Horde::init() {
    // 0x101731A0
    for (Wave& wave : waves_) wave.bind(modifier);

    wavesReset();
    saveMask_ = 0;

    // 0x10171940: the reader 0x101BE0D0 returns a boolean, so only bit zero survives in retail.
    if (m_Horde_Save) {
        if (Universe* universe = Universe::instance())
            saveMask_ = universe->saves().hordeRead(object->saveKeyGet()) ? 1 : 0;

        for (size_t i = 0; i < waves_.size() && i < kSavedWaveLimit; ++i) {
            if (!(saveMask_ & (u32(1) << i))) continue;

            Wave& wave = waves_[i];
            wave.canBeRun = true;
            wave.finished = true;
            wave.canActivateNext = true;
            wave.spawnedCount = wave.maxCount;
        }
    }
}

void AI_Horde::wavesReset() {
    // 0x10171690
    for (size_t i = 0; i < waves_.size(); i++)
        waves_[i].reset(m_Horde_ListObjectSpawn, object, i == 0 && m_Horde_AutomaticStartFirstWave);  // 0x10171410
}

void AI_Horde::update(f32 dt) {
    // 0x10251910 -> vt+0x48 (0x101709D0) ("HORDE [%s] Spawn ", the debug output's label: unread)
    if (waves_.empty()) return;

    bool next = false;         // the previous wave lets this one run
    bool lastRunOver = false;  // the last wave able to run is finished
    for (size_t i = 0; i < waves_.size(); i++) {
        Wave& wave = waves_[i];

        if (wave.canBeRun && !wave.finished) {
            if (!wave.startedLogged) {
                wave.startedLogged = true;
                log(i32(i), kLogWaveRuns, 0, "");
            }

            wave.spawnUpdate(dt);  // 0x10171B60
            for (size_t k = 0; k < wave.enemies.size(); k++)
                for (const EnemyInWave::SpawnNote& note : wave.enemies[k].takeNotes()) {
                    char where[kPositionTextSize] = {};
                    if (note.spawned) {
                        std::snprintf(where, sizeof(where), "(%.3f, %.3f, %.3f)", note.position.x, note.position.y,
                                      note.position.z);
                    }

                    log(i32(i), kLogEnemySpawn, i32(k), where);
                }

            wave.count();  // 0x10172660
        }

        if (next) wave.canBeRun = true;
        if (!wave.canBeRun) wave.canBeRun = wave.test.hasMethod() && wave.test.run() != 0;  // +0x30, 0x102FE8D0

        next = wave.canActivateNext || wave.finished;
        if (wave.finished && !wave.finishedLogged) {
            wave.finishedLogged = true;
            log(i32(i), kLogWaveFinished, 0, "");
        }

        if (wave.finished && wave.exec.hasMethod()) wave.exec.run();  // +0xD0: every frame it's finished
        if (wave.canBeRun) lastRunOver = wave.finished;
    }

    if (lastRunOver) {
        if (!m_Horde_LoopAtEnd) {
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
            log(-1, kLogHordeSwitchedOff, 0, "");
        } else {
            wavesReset();
            waves_[0].canBeRun = true;
            log(-1, kLogHordeStartedAgain, 0, "");
        }
    }

    // 0x101719B0: save finished waves or waves which may activate their successor.
    if (m_Horde_Save) {
        u32 mask = 0;
        for (size_t i = 0; i < waves_.size() && i < kSavedWaveLimit; ++i)
            if (waves_[i].finished || waves_[i].canActivateNext) mask |= u32(1) << i;

        if (mask != saveMask_) {
            saveMask_ = mask;
            if (Universe* universe = Universe::instance()) universe->saves().hordeWrite(object->saveKeyGet(), mask);
        }
    }
}

void AI_Horde::log(i32 wave, i32 what, i32 enemy, const char* text) const {
    FlowEvent event{FlowEvent::kHorde, wave, enemy, what};
    event.object = object;
    std::snprintf(event.text, sizeof(event.text), "%s", text);
    flowLogAdd(event);
}

// rabbids::AI_Horde's script methods (registration 0x10173320; each a thunk to the instance,
// 0x101702B0... -> the body). Their parameters: {m_WaveIndex} (0x101701D0), {m_WaveIndex,
// m_CountTest} (0x101700B0), {m_On, m_WaveIndex} (0x10170140). [I] A wave index past the list
// (or −1 where only one wave is read): the DLL reads outside it; here the method does nothing and
// returns 0. docs/gameplay/zombies.md 3.4.
namespace {

// The horde a method was called on and its parameters (both null when the instance is not a horde)
struct MethodContext {
    AI_Horde* horde = nullptr;
    const reflx::View* values = nullptr;
};

MethodContext contextOf(ai::Model* instance, const reflx::MethodParams* params) {
    MethodContext context;
    context.horde = dynamic_cast<AI_Horde*>(instance);
    context.values = context.horde ? methodParams(params) : nullptr;
    return context;
}

// The wave of the parameters' m_WaveIndex; null past the list
Wave* waveOf(AI_Horde& horde, const reflx::View& values) {
    const i32 index = values.i32Field("m_WaveIndex").value_or(0);

    return index >= 0 && size_t(index) < horde.waves().size() ? &horde.waves()[size_t(index)] : nullptr;
}

// What a wave's enemies spawned that still stand (0x101720A0's and 0x101724C0's loop)
u32 standing(const Wave& wave) {
    u32 count = 0;
    for (const EnemyInWave& enemy : wave.enemies) count += enemy.standing();

    return count;
}

i32 onOffWave(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_OnOffWave (0x101702B0 -> 0x10170DA0) {m_On, m_WaveIndex}: the wave may run or not; 0
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    if (Wave* wave = waveOf(*context.horde, *context.values))
        wave->canBeRun = context.values->boolField("m_On").value_or(false);

    return 0;
}

i32 killWave(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_KillWave (0x10170250 -> 0x10170B40) {m_WaveIndex}: what each enemy spawned destroyed
    // (EnemyInWave::kill), the wave finished; 0
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    if (Wave* wave = waveOf(*context.horde, *context.values)) {
        for (EnemyInWave& enemy : wave->enemies) enemy.kill();

        wave->finished = true;
    }

    return 0;
}

i32 onOffPersistant(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_OnOffPersistant (0x10170280 -> 0x10170D00) {m_On, m_WaveIndex}: each enemy of the wave
    // persistent (+0x30) or not; 0
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    if (Wave* wave = waveOf(*context.horde, *context.values))
        for (EnemyInWave& enemy : wave->enemies) enemy.persistentSet(context.values->boolField("m_On").value_or(false));

    return 0;
}

i32 waveIsInProgress(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_WaveIsInProgress (0x10170370 -> 0x10172460) {m_WaveIndex}: it may run and isn't finished
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    const Wave* wave = waveOf(*context.horde, *context.values);

    return wave && wave->canBeRun && !wave->finished ? 1 : 0;
}

i32 waveCountSpawned(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_WaveCountSpawned (0x10170310 -> 0x10172360) {m_WaveIndex, m_CountTest}: the wave's count
    // (every wave's for an index below 0) at least m_CountTest
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    const u32 countTest = context.values->u32Field("m_CountTest").value_or(0);
    if (context.values->i32Field("m_WaveIndex").value_or(0) < 0) {
        u32 total = 0;
        for (const Wave& wave : context.horde->waves()) total += wave.spawnedCount;

        return countTest <= total ? 1 : 0;
    }

    const Wave* wave = waveOf(*context.horde, *context.values);

    return wave && countTest <= wave->spawnedCount ? 1 : 0;
}

i32 waveIsFinishSpawned(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_WaveIsFinishSpawned (0x10170340 -> 0x10172400) {m_WaveIndex}: the wave's count at most its
    // total (CMP total, count; SBB; INC): true from the start, the comparison the wrong way round
    // (known-bugs #110)
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    const Wave* wave = waveOf(*context.horde, *context.values);

    return wave && wave->spawnedCount <= wave->maxCount ? 1 : 0;
}

i32 waveThreshold(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_WaveThreshold (0x101703A0 -> 0x101724C0) {m_WaveIndex, m_CountTest}: what's left to spawn
    // (the total less the count) and what stands together at most m_CountTest (the standing counted
    // only when what's left is)
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    const Wave* wave = waveOf(*context.horde, *context.values);
    if (!wave) return 0;

    const u32 countTest = context.values->u32Field("m_CountTest").value_or(0);
    const u32 left = wave->maxCount - wave->spawnedCount;
    if (countTest < left) return 0;

    return left + standing(*wave) <= countTest ? 1 : 0;
}

i32 hordeAllIsDead(ai::Model* instance, const reflx::MethodParams* params) {
    // Test_HordeAllIsDead (0x101702E0 -> 0x101720A0) {m_WaveIndex}: nothing left to spawn and
    // nothing standing, in the wave (every wave for an index below 0)
    const MethodContext context = contextOf(instance, params);
    if (!context.values) return 0;
    if (context.values->i32Field("m_WaveIndex").value_or(0) < 0) {
        // (no waves: nothing counted, true)
        u32 remaining = 0;
        for (const Wave& wave : context.horde->waves())
            remaining += (wave.maxCount - wave.spawnedCount) + standing(wave);

        return remaining == 0 ? 1 : 0;
    }

    const Wave* wave = waveOf(*context.horde, *context.values);
    if (!wave) return 0;

    return (wave->maxCount - wave->spawnedCount) + standing(*wave) == 0 ? 1 : 0;
}

// {name, hash, unused, function}
reflx::Method g_methods[] = {
    {"Exec_OnOffWave", 0, 0, &onOffWave},
    {"Exec_KillWave", 0, 0, &killWave},
    {"Exec_OnOffPersistant", 0, 0, &onOffPersistant},
    {"Test_WaveIsInProgress", 0, 0, &waveIsInProgress},
    {"Test_WaveCountSpawned", 0, 0, &waveCountSpawned},
    {"Test_WaveIsFinishSpawned", 0, 0, &waveIsFinishSpawned},
    {"Test_WaveThreshold", 0, 0, &waveThreshold},
    {"Test_HordeAllIsDead", 0, 0, &hordeAllIsDead},
};

}  // namespace

void AI_Horde::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

Wave::Wave(const reflx::View& values)
    : test(values.structField("m_Wave_TrigTest")), exec(values.structField("m_Wave_TrigExec")) {
    canBeRun = values.boolField("m_Wave_CanBeRun").value_or(false);
    finished = values.boolField("m_Wave_IsFinished").value_or(false);
    spawnedCount = values.u32Field("m_Wave_Spawn_CurrentCountSpawned").value_or(0);
    canActivateNext = values.boolField("m_Wave_CanActivateNextWave").value_or(false);
    maxCount = values.u32Field("m_Wave_Spawn_MaxCountAtInit").value_or(0);
    m_Wave_Filter_ValueEnum = values.i32Field("m_Wave_Filter_ValueEnum").value_or(0);

    for (size_t i = 0, indexCount = values.arraySize("m_Wave_Filter_ListSpawnPointIndex"); i < indexCount; i++) {
        m_Wave_Filter_ListSpawnPointIndex.push_back(
            values.keyElement("m_Wave_Filter_ListSpawnPointIndex", i).value_or(0));
    }

    m_Wave_ThresholdBeforeNextWave = values.u32Field("m_Wave_ThresholdBeforeNextWave").value_or(0);
    m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin =
        values.f32Field("m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin").value_or(0.0f);
    radiusMax_ = values.f32Field("m_Wave_Filter_SearchSpawnerInListScripted_RadiusMax").value_or(0.0f);

    for (size_t i = 0, enemyCount = values.arraySize("m_Wave_ListEnemyInWave"); i < enemyCount; i++)
        enemies.emplace_back(values.element("m_Wave_ListEnemyInWave", i));
}

void Wave::bind(MDF* owner) {
    test.bind(owner);
    exec.bind(owner);
}

void Wave::reset(const std::vector<u32>& points, OBJ* hordeObject, bool mayRun) {
    // 0x10171410 (m_Name, when empty, "Wave Index %i"; the debug flag +0x138: unread)
    maxCount = 0;
    finished = false;
    canActivateNext = false;
    canBeRun = mayRun;
    startedLogged = false;
    finishedLogged = false;

    for (EnemyInWave& enemy : enemies) {
        switch (m_Wave_Filter_ValueEnum) {
            case kFilterOwnReset:
                // 0x101710C0
                maxCount += enemy.reset(points, hordeObject);
                break;

            case kFilterSpawnPointIndices:
                maxCount += enemy.resetFiltered(points, hordeObject, m_Wave_Filter_ListSpawnPointIndex);
                break;

            case kFilterScriptedSearch:
                // 0x10171280
                maxCount += enemy.resetScripted(points, hordeObject,
                                                m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin, radiusMax_);
                break;

            default:
                break;
        }

        enemy.counters();
    }
}

void Wave::spawnUpdate(f32 dt) {
    // 0x10171B60
    if (!canBeRun) return;

    for (EnemyInWave& enemy : enemies) enemy.update(dt);  // 0x10171A10
}

void Wave::count() {
    // 0x10172660 (the debug flag handed to the enemies and their micro waves: unread)
    finished = true;
    spawnedCount = 0;

    u32 listed = 0;
    for (EnemyInWave& enemy : enemies) {
        spawnedCount += enemy.spawned();
        enemy.prune();  // 0x10172F40
        if (finished) finished = enemy.spawned() == enemy.total() && enemy.standingListed() == 0;

        listed += u32(enemy.standingListed());
    }

    if (!canActivateNext && maxCount <= spawnedCount) canActivateNext = listed <= m_Wave_ThresholdBeforeNextWave;
}

AIDirector::AIDirector(const reflx::View&) {
    // 0x102A0A20 (its reflected fields aren't read: nothing here uses them)
}

AIDirector::~AIDirector() {
    if (AIManager* manager = AIManager::instance(); manager && manager->director() == this)
        manager->directorSet(nullptr);
}

void AIDirector::init() {
    // vt+0x0C (0x102A05D0): the AI manager's +0x60 (then the engine's settings block registered, the
    // 0xEB4ABFA0 type: nothing here reads it)
    if (AIManager* manager = AIManager::instance()) manager->directorSet(this);
}

void AIDirector::directorStart() {
    // 0x1029F3C0: first the settings' copy (+0x314 to +0x394: not mirrored) and the mission a script set (+0x41C)
    // over the dataset id unless it is -1, then MTH_RandSeedSet(MTH_IntRand(0, 100000)), the low word's sign
    // carried into the high
    if (missionForced_ != -1) dataset_ = missionForced_;

    const i64 seed = i64(i32(g_AIFunctionTable->MTH_IntRand(0, kDirectorSeedRangeEnd)));
    g_AIFunctionTable->MTH_RandSeedSet(seed);

    // (ours) ZD_DIRECTOR_TRACE=1: the seed, to stdout (tools/check_ai_director.py, docs/engine.md)
    Gear::trace(Gear::Channel::Director, "ai-director start: reseed %d\n", int(seed));
}

void AIDirector::missionSet(i32 mission) {
    // 0x1029F360 (Exec_AIDirector_MissionSet's body)
    missionSet_ = true;
    missionForced_ = mission;
    g_AIFunctionTable->WOR_Reinit();
}

namespace {

// The SCR stock's words of the director's methods: Param_Mission at +0, Param_Inverse at +4
constexpr size_t kStockInverseOffset = 4;

// A parameter's Param_Mission: [I] the registration's field type (0x1029A710) isn't traced to a plain int or a
// data::EnumRef struct, so either is read (no trigger of the data calls the methods)
i32 missionOf(const reflx::View& values) {
    if (const std::optional<i32> plain = values.i32Field("Param_Mission")) return *plain;

    return enumValue(values, "Param_Mission");
}

// Exec_AIDirector_MissionSet (0x1029ABF0 -> 0x1029F360): the parameters are rabbids::AIDirector::OneParam (hash
// 0xCD98175D, registration 0x102A1B10): Param_Mission at +0, an enumeration's value; the SCR stock's first word in
// its place (the method's second path, which reads the stock's first word)
i32 execMissionSet(ai::Model* instance, const reflx::MethodParams* params) {
    auto* director = dynamic_cast<AIDirector*>(instance);
    if (!director) return 0;

    i32 mission = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        mission = i32(stockWord(stock, 0));
    } else if (const reflx::View* values = methodParams(params)) {
        mission = missionOf(*values);
    } else {
        return 0;  // (the original returns 0 when the parameters hold nothing)
    }

    director->missionSet(mission);

    return 1;
}

// Test_AIDirector_MissionGet (0x1029AC20 -> 0x1029FDB0): rabbids::AIDirector::TwoParam (hash 0xF9A86FFF, registration
// 0x102A1B90): Param_Mission at +0 and Param_Inverse at +4 (the SCR stock's words 0 and 1)
i32 testMissionGet(ai::Model* instance, const reflx::MethodParams* params) {
    const auto* director = dynamic_cast<const AIDirector*>(instance);
    if (!director) return 0;

    i32 mission = 0;
    bool inverse = false;
    if (const auto stock = methodStock(params); !stock.empty()) {
        mission = i32(stockWord(stock, 0));
        inverse = stockWord(stock, kStockInverseOffset) != 0;
    } else if (const reflx::View* values = methodParams(params)) {
        mission = missionOf(*values);
        inverse = values->boolField("Param_Inverse").value_or(false);
    } else {
        return 0;
    }

    return director->missionIs(mission, inverse) ? 1 : 0;
}

// {name, hash, unused, function}
reflx::Method g_directorMethods[] = {
    {"Test_AIDirector_MissionGet", 0, 0, &testMissionGet},
    {"Exec_AIDirector_MissionSet", 0, 0, &execMissionSet},
};

}  // namespace

void AIDirector::methodsRegister() { Rabbids::methodsRegister(kClassName, g_directorMethods); }

}  // namespace Rabbids
