// rabbids::AI_Horde's script methods (registration 0x10173320; each a thunk to the instance,
// 0x101702B0... -> the body). Their parameters: {m_WaveIndex} (0x101701D0), {m_WaveIndex,
// m_CountTest} (0x101700B0), {m_On, m_WaveIndex} (0x10170140). [I] A wave index past the list
// (or −1 where only one wave is read): the DLL reads outside it; here the method does nothing and
// returns 0. docs/gameplay/zombies.md 3.4.
#include "rabbids/bunny/horde/ai_horde.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {
struct Args {
    AI_Horde* horde = nullptr;
    const reflx::View* v = nullptr;
};

Args args(ai::Model* instance, const reflx::zd_MethodParams* p) {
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

i32 onOffWave(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_OnOffWave (0x101702B0 -> 0x10170DA0) {m_On, m_WaveIndex}: the wave may run or not; 0
    const Args a = args(instance, p);
    if (!a.v) return 0;
    if (Wave* w = waveOf(*a.horde, *a.v)) w->canBeRun = a.v->boolField("m_On").value_or(false);

    return 0;
}

i32 killWave(ai::Model* instance, const reflx::zd_MethodParams* p) {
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

i32 onOffPersistant(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_OnOffPersistant (0x10170280 -> 0x10170D00) {m_On, m_WaveIndex}: each enemy of the wave
    // persistent (+0x30) or not; 0
    const Args a = args(instance, p);
    if (!a.v) return 0;
    if (Wave* w = waveOf(*a.horde, *a.v))
        for (EnemyInWave& e : w->enemies) e.persistentSet(a.v->boolField("m_On").value_or(false));

    return 0;
}

i32 waveIsInProgress(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Test_WaveIsInProgress (0x10170370 -> 0x10172460) {m_WaveIndex}: it may run and isn't finished
    const Args a = args(instance, p);
    if (!a.v) return 0;
    const Wave* w = waveOf(*a.horde, *a.v);

    return w && w->canBeRun && !w->finished ? 1 : 0;
}

i32 waveCountSpawned(ai::Model* instance, const reflx::zd_MethodParams* p) {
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

i32 waveIsFinishSpawned(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Test_WaveIsFinishSpawned (0x10170340 -> 0x10172400) {m_WaveIndex}: the wave's count at most its
    // total (CMP total, count; SBB; INC): true from the start, the comparison the wrong way round
    // (known-bugs #110)
    const Args a = args(instance, p);
    if (!a.v) return 0;
    const Wave* w = waveOf(*a.horde, *a.v);

    return w && w->spawnedCount <= w->maxCount ? 1 : 0;
}

i32 waveThreshold(ai::Model* instance, const reflx::zd_MethodParams* p) {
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

i32 hordeAllIsDead(ai::Model* instance, const reflx::zd_MethodParams* p) {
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

reflx::zd_Method g_methods[] = {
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

void AI_Horde::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
