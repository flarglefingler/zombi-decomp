#include "Rabbids/Zombies/Horde/AI_Horde.h"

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

// AI_Horde (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ai_horde.cpp                       (no class of its own)
//   ai_horde_methods.cpp               (no class of its own)
//   wave.cpp                           (no class of its own)
//   ai_director.cpp                    (no class of its own)

namespace Rabbids {

AI_Horde::AI_Horde(const reflx::View& values) {
    // 0x101703D0 and the reflected fields (0x10173320; the wave's struct, the enemy's and the micro
    // wave's registrations)
    m_Horde_AutomaticStartFirstWave = values.boolField("m_Horde_AutomaticStartFirstWave").value_or(false);
    m_Horde_LoopAtEnd = values.boolField("m_Horde_LoopAtEnd").value_or(false);
    m_Horde_Save = values.boolField("m_Horde_Save").value_or(false);
    for (size_t i = 0, n = values.arraySize("m_Horde_ListObjectSpawn"); i < n; i++)
        m_Horde_ListObjectSpawn.push_back(values.keyElement("m_Horde_ListObjectSpawn", i).value_or(0));
    for (size_t i = 0, n = values.arraySize("m_Horde_ListWave"); i < n; i++)
        waves_.emplace_back(values.element("m_Horde_ListWave", i));
}

void AI_Horde::init() {
    // 0x101731A0
    for (Wave& w : waves_) w.bind(modifier);
    wavesReset();
    saveMask_ = 0;

    // 0x10171940: the reader 0x101BE0D0 returns a boolean, so only bit zero survives in retail.
    if (m_Horde_Save) {
        if (Universe* universe = Universe::instance())
            saveMask_ = universe->saves().hordeRead(object->saveKeyGet()) ? 1 : 0;
        for (size_t i = 0; i < waves_.size() && i < 32; ++i) {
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
    bool next = false;          // the previous wave lets this one run
    bool lastRunOver = false;   // the last wave able to run is finished
    for (size_t i = 0; i < waves_.size(); i++) {
        Wave& w = waves_[i];
        if (w.canBeRun && !w.finished) {
            if (!w.startedLogged) {
                w.startedLogged = true;
                log(i32(i), 1, 0, "");
            }

            w.spawnUpdate(dt);  // 0x10171B60
            for (size_t k = 0; k < w.enemies.size(); k++)
                for (const EnemyInWave::SpawnNote& n : w.enemies[k].takeNotes()) {
                    char at[64] = {};
                    if (n.spawned)
                        std::snprintf(at, sizeof(at), "(%.3f, %.3f, %.3f)", n.position.x, n.position.y, n.position.z);
                    log(i32(i), 2, i32(k), at);
                }
            w.count();  // 0x10172660
        }

        if (next) w.canBeRun = true;
        if (!w.canBeRun) w.canBeRun = w.test.hasMethod() && w.test.run() != 0;  // +0x30, 0x102FE8D0
        next = w.canActivateNext || w.finished;
        if (w.finished && !w.finishedLogged) {
            w.finishedLogged = true;
            log(i32(i), 3, 0, "");
        }

        if (w.finished && w.exec.hasMethod()) w.exec.run();  // +0xD0: every frame it's finished
        if (w.canBeRun) lastRunOver = w.finished;
    }

    if (lastRunOver) {
        if (!m_Horde_LoopAtEnd) {
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
            log(-1, 4, 0, "");
        } else {
            wavesReset();
            waves_[0].canBeRun = true;
            log(-1, 5, 0, "");
        }
    }

    // 0x101719B0: save finished waves or waves which may activate their successor.
    if (m_Horde_Save) {
        u32 mask = 0;
        for (size_t i = 0; i < waves_.size() && i < 32; ++i)
            if (waves_[i].finished || waves_[i].canActivateNext) mask |= u32(1) << i;
        if (mask != saveMask_) {
            saveMask_ = mask;
            if (Universe* universe = Universe::instance()) universe->saves().hordeWrite(object->saveKeyGet(), mask);
        }
    }
}

void AI_Horde::log(i32 wave, i32 what, i32 enemy, const char* text) const {
    FlowEvent e{FlowEvent::kHorde, wave, enemy, what};
    e.object = object;
    std::snprintf(e.text, sizeof(e.text), "%s", text);
    flowLogAdd(e);
}

// rabbids::AI_Horde's script methods (registration 0x10173320; each a thunk to the instance,
// 0x101702B0... -> the body). Their parameters: {m_WaveIndex} (0x101701D0), {m_WaveIndex,
// m_CountTest} (0x101700B0), {m_On, m_WaveIndex} (0x10170140). [I] A wave index past the list
// (or −1 where only one wave is read): the DLL reads outside it; here the method does nothing and
// returns 0. docs/gameplay/zombies.md 3.4.
namespace {
struct Args {
    AI_Horde* horde = nullptr;
    const reflx::View* v = nullptr;
};

Args args(ai::Model* instance, const reflx::MethodParams* p) {
    Args a;
    a.horde = dynamic_cast<AI_Horde*>(instance);
    a.v = a.horde ? methodParams(p) : nullptr;
    return a;
}

// The wave of the parameters' m_WaveIndex; null past the list
Wave* waveOf(AI_Horde& h, const reflx::View& v) {
    const i32 i = v.i32Field("m_WaveIndex").value_or(0);
    return i >= 0 && size_t(i) < h.waves().size() ? &h.waves()[size_t(i)] : nullptr;
}

// What a wave's enemies spawned that still stand (0x101720A0's and 0x101724C0's loop)
u32 standing(const Wave& w) {
    u32 n = 0;
    for (const EnemyInWave& e : w.enemies) n += e.standing();
    return n;
}

i32 onOffWave(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_OnOffWave (0x101702B0 -> 0x10170DA0) {m_On, m_WaveIndex}: the wave may run or not; 0
    const Args a = args(instance, p);
    if (!a.v) return 0;
    if (Wave* w = waveOf(*a.horde, *a.v)) w->canBeRun = a.v->boolField("m_On").value_or(false);

    return 0;
}

i32 killWave(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_KillWave (0x10170250 -> 0x10170B40) {m_WaveIndex}: what each enemy spawned destroyed
    // (EnemyInWave::kill), the wave finished; 0
    const Args a = args(instance, p);
    if (!a.v) return 0;
    if (Wave* w = waveOf(*a.horde, *a.v)) {
        for (EnemyInWave& e : w->enemies) e.kill();
        w->finished = true;
    }

    return 0;
}

i32 onOffPersistant(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_OnOffPersistant (0x10170280 -> 0x10170D00) {m_On, m_WaveIndex}: each enemy of the wave
    // persistent (+0x30) or not; 0
    const Args a = args(instance, p);
    if (!a.v) return 0;
    if (Wave* w = waveOf(*a.horde, *a.v))
        for (EnemyInWave& e : w->enemies) e.persistentSet(a.v->boolField("m_On").value_or(false));

    return 0;
}

i32 waveIsInProgress(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_WaveIsInProgress (0x10170370 -> 0x10172460) {m_WaveIndex}: it may run and isn't finished
    const Args a = args(instance, p);
    if (!a.v) return 0;
    const Wave* w = waveOf(*a.horde, *a.v);

    return w && w->canBeRun && !w->finished ? 1 : 0;
}

i32 waveCountSpawned(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_WaveCountSpawned (0x10170310 -> 0x10172360) {m_WaveIndex, m_CountTest}: the wave's count
    // (every wave's for an index below 0) at least m_CountTest
    const Args a = args(instance, p);
    if (!a.v) return 0;
    const u32 test = a.v->u32Field("m_CountTest").value_or(0);
    if (a.v->i32Field("m_WaveIndex").value_or(0) < 0) {
        u32 n = 0;
        for (const Wave& w : a.horde->waves()) n += w.spawnedCount;
        return test <= n ? 1 : 0;
    }

    const Wave* w = waveOf(*a.horde, *a.v);
    return w && test <= w->spawnedCount ? 1 : 0;
}

i32 waveIsFinishSpawned(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_WaveIsFinishSpawned (0x10170340 -> 0x10172400) {m_WaveIndex}: the wave's count at most its
    // total (CMP total, count; SBB; INC): true from the start, the comparison the wrong way round
    // (known-bugs #110)
    const Args a = args(instance, p);
    if (!a.v) return 0;
    const Wave* w = waveOf(*a.horde, *a.v);

    return w && w->spawnedCount <= w->maxCount ? 1 : 0;
}

i32 waveThreshold(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_WaveThreshold (0x101703A0 -> 0x101724C0) {m_WaveIndex, m_CountTest}: what's left to spawn
    // (the total less the count) and what stands together at most m_CountTest (the standing counted
    // only when what's left is)
    const Args a = args(instance, p);
    if (!a.v) return 0;
    const Wave* w = waveOf(*a.horde, *a.v);
    if (!w) return 0;
    const u32 test = a.v->u32Field("m_CountTest").value_or(0);
    const u32 left = w->maxCount - w->spawnedCount;
    if (test < left) return 0;

    return left + standing(*w) <= test ? 1 : 0;
}

i32 hordeAllIsDead(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_HordeAllIsDead (0x101702E0 -> 0x101720A0) {m_WaveIndex}: nothing left to spawn and
    // nothing standing, in the wave (every wave for an index below 0)
    const Args a = args(instance, p);
    if (!a.v) return 0;
    if (a.v->i32Field("m_WaveIndex").value_or(0) < 0) {
        // (no waves: nothing counted, true)
        u32 n = 0;
        for (const Wave& w : a.horde->waves()) n += (w.maxCount - w.spawnedCount) + standing(w);
        return n == 0 ? 1 : 0;
    }

    const Wave* w = waveOf(*a.horde, *a.v);
    if (!w) return 0;
    return (w->maxCount - w->spawnedCount) + standing(*w) == 0 ? 1 : 0;
}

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

AIDirector::AIDirector(const reflx::View&) {
    // 0x102A0A20 (its reflected fields aren't read: nothing here uses them)
}

AIDirector::~AIDirector() {
    if (AIManager* m = AIManager::instance(); m && m->director() == this) m->directorSet(nullptr);
}

void AIDirector::init() {
    // vt+0x0C (0x102A05D0): the AI manager's +0x60 (then the engine's settings block registered, the
    // 0xEB4ABFA0 type: nothing here reads it)
    if (AIManager* m = AIManager::instance()) m->directorSet(this);
}

void AIDirector::directorStart() {
    // 0x1029F3C0: first the settings' copy (+0x314 to +0x394: not mirrored) and the mission a script set (+0x41C)
    // over the dataset id unless it is -1, then MTH_RandSeedSet(MTH_IntRand(0, 100000)), the low word's sign
    // carried into the high
    if (missionForced_ != -1) dataset_ = missionForced_;
    const i64 seed = i64(i32(g_AIFunctionTable->MTH_IntRand(0, 100000)));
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

// A parameter's Param_Mission: [I] the registration's field type (0x1029A710) isn't traced to a plain int or a
// data::EnumRef struct, so either is read (no trigger of the data calls the methods)
i32 missionOf(const reflx::View& v) {
    if (const std::optional<i32> plain = v.i32Field("Param_Mission")) return *plain;
    return enumValue(v, "Param_Mission");
}

// Exec_AIDirector_MissionSet (0x1029ABF0 -> 0x1029F360): the parameters are rabbids::AIDirector::OneParam (hash
// 0xCD98175D, registration 0x102A1B10): Param_Mission at +0, an enumeration's value; the SCR stock's first word in
// its place (the method's second path, which reads the stock's first word)
i32 execMissionSet(ai::Model* m, const reflx::MethodParams* p) {
    auto* director = dynamic_cast<AIDirector*>(m);
    if (!director) return 0;
    i32 mission = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        mission = i32(stockWord(stock, 0));
    } else if (const reflx::View* v = methodParams(p)) {
        mission = missionOf(*v);
    } else {
        return 0;  // (the original returns 0 when the parameters hold nothing)
    }

    director->missionSet(mission);
    return 1;
}

// Test_AIDirector_MissionGet (0x1029AC20 -> 0x1029FDB0): rabbids::AIDirector::TwoParam (hash 0xF9A86FFF, registration
// 0x102A1B90): Param_Mission at +0 and Param_Inverse at +4 (the SCR stock's words 0 and 1)
i32 testMissionGet(ai::Model* m, const reflx::MethodParams* p) {
    const auto* director = dynamic_cast<const AIDirector*>(m);
    if (!director) return 0;
    i32 mission = 0;
    bool inverse = false;
    if (const auto stock = methodStock(p); !stock.empty()) {
        mission = i32(stockWord(stock, 0));
        inverse = stockWord(stock, 4) != 0;
    } else if (const reflx::View* v = methodParams(p)) {
        mission = missionOf(*v);
        inverse = v->boolField("Param_Inverse").value_or(false);
    } else {
        return 0;
    }

    return director->missionIs(mission, inverse) ? 1 : 0;
}

reflx::Method g_directorMethods[] = {
    {"Test_AIDirector_MissionGet", 0, 0, &testMissionGet},
    {"Exec_AIDirector_MissionSet", 0, 0, &execMissionSet},
};

}  // namespace

void AIDirector::methodsRegister() { Rabbids::methodsRegister(kClassName, g_directorMethods); }

}  // namespace Rabbids
