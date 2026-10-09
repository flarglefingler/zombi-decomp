#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "rabbids/bunny/horde/wave.h"
#include "reflx/reflection.h"

// rabbids::AI_Horde (hash 0xE28B93D9, size 0x60, registration 0x10173320, constructor 0x101703D0,
// vtable 0x103330B8; base rabbids::AIBasic): a level's horde of zombies, a list of waves
// (rabbids/bunny/horde/wave.h) run in order while its object applies, each spawning its enemies
// through spawners at the horde's spawn points; when the last running wave is over the horde
// switches its object off, or starts again with m_Horde_LoopAtEnd. The scripts start and stop
// waves and test them (its eight methods). 25 in the data, 16 in the opening (the Nightmare's,
// M01a's two, the supermarket's and M03's twelve). docs/gameplay/zombies.md 3.4.
namespace rabbids {

class AI_Horde final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AI_Horde";

    // 0x101703D0 with the reflected fields (0x10173320)
    explicit AI_Horde(const reflx::View& values);
    // 0x10173320's methods (vt+0x28; ai_horde_methods.cpp): Exec_OnOffWave, Exec_KillWave,
    // Exec_OnOffPersistant, Test_WaveIsInProgress, Test_WaveCountSpawned, Test_WaveIsFinishSpawned,
    // Test_WaveThreshold, Test_HordeAllIsDead
    static void methodsRegister();

    // vt+0x14 (0x101731A0): the waves reset (0x10171690), the save's mask (+0x58) 0; with m_Horde_Save
    // the save's record of the finished waves (0x10171940: SM 0x101BE0D0) restored. [I] Not
    // mirrored: the save manager keeps no horde records yet (docs/deviations.md T87). [I] The
    // waves' triggers bound here (ai::Trigger::bind; the original binds them at the load)
    void zd_Init() override;
    // vt+0x1C (0x10251910): vt+0x48 (0x101709D0) with dt; vt+0x4C and vt+0x50 nothing (0x1019F8A0)
    void zd_Update(f32 dt) override;

    std::vector<Wave>& waves() { return waves_; }  // +0x48 m_Horde_ListWave (+0x4C data, +0x50 count)

private:
    // 0x10171690: every wave reset with the horde's spawn objects and its object, the first able to
    // run with m_Horde_AutomaticStartFirstWave
    void wavesReset();
    // (tools) a line of the horde's log
    void zd_Log(i32 wave, i32 what, i32 enemy, const char* text) const;

    bool automaticStartFirstWave_ = false;  // +0x30 m_Horde_AutomaticStartFirstWave
    bool loopAtEnd_ = false;                // +0x31 m_Horde_LoopAtEnd
    bool save_ = false;                     // +0x32 m_Horde_Save
    // (+0x33 m_DEBUG_TraceLog, +0x34 m_DEBUG_DisplaySpawnPoint: the debug output, unread)
    std::vector<u32> objectSpawn_;          // +0x38 m_Horde_ListObjectSpawn (keys)
    std::vector<Wave> waves_;               // +0x48
    u32 saveMask_ = 0;                      // +0x58: the finished waves the save holds
};

}  // namespace rabbids
