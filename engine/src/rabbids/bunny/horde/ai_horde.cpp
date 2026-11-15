#include "rabbids/bunny/horde/ai_horde.h"

#include <cstdio>

#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/universe.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/interfaces.h"

namespace rabbids {

AI_Horde::AI_Horde(const reflx::View& values) {
    // 0x101703D0 and the reflected fields (0x10173320; the wave's struct, the enemy's and the micro
    // wave's registrations)
    automaticStartFirstWave_ = values.boolField("m_Horde_AutomaticStartFirstWave").value_or(false);
    loopAtEnd_ = values.boolField("m_Horde_LoopAtEnd").value_or(false);
    save_ = values.boolField("m_Horde_Save").value_or(false);
    for (size_t i = 0, n = values.arraySize("m_Horde_ListObjectSpawn"); i < n; i++)
        objectSpawn_.push_back(values.keyElement("m_Horde_ListObjectSpawn", i).value_or(0));
    for (size_t i = 0, n = values.arraySize("m_Horde_ListWave"); i < n; i++)
        waves_.emplace_back(values.element("m_Horde_ListWave", i));
}

void AI_Horde::zd_Init() {
    // 0x101731A0
    for (Wave& w : waves_) w.bind(modifier);
    wavesReset();
    saveMask_ = 0;

    // 0x10171940: the reader 0x101BE0D0 returns a boolean, so only bit zero survives in retail.
    if (save_) {
        if (Universe* universe = Universe::instance())
            saveMask_ = universe->saves().hordeRead(object->zd_SaveKeyGet()) ? 1 : 0;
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
        waves_[i].reset(objectSpawn_, object, i == 0 && automaticStartFirstWave_);  // 0x10171410
}

void AI_Horde::zd_Update(f32 dt) {
    // 0x10251910 -> vt+0x48 (0x101709D0) ("HORDE [%s] Spawn ", the debug output's label: unread)
    if (waves_.empty()) return;
    bool next = false;          // the previous wave lets this one run
    bool lastRunOver = false;   // the last wave able to run is finished
    for (size_t i = 0; i < waves_.size(); i++) {
        Wave& w = waves_[i];
        if (w.canBeRun && !w.finished) {
            if (!w.zd_started) {
                w.zd_started = true;
                zd_Log(i32(i), 1, 0, "");
            }

            w.spawnUpdate(dt);  // 0x10171B60
            for (size_t k = 0; k < w.enemies.size(); k++)
                for (const EnemyInWave::zd_SpawnNote& n : w.enemies[k].zd_TakeNotes()) {
                    char at[64] = {};
                    if (n.spawned)
                        std::snprintf(at, sizeof(at), "(%.3f, %.3f, %.3f)", n.position.x, n.position.y, n.position.z);
                    zd_Log(i32(i), 2, i32(k), at);
                }
            w.count();  // 0x10172660
        }

        if (next) w.canBeRun = true;
        if (!w.canBeRun) w.canBeRun = w.test.hasMethod() && w.test.run() != 0;  // +0x30, 0x102FE8D0
        next = w.canActivateNext || w.finished;
        if (w.finished && !w.zd_finished) {
            w.zd_finished = true;
            zd_Log(i32(i), 3, 0, "");
        }

        if (w.finished && w.exec.hasMethod()) w.exec.run();  // +0xD0: every frame it's finished
        if (w.canBeRun) lastRunOver = w.finished;
    }

    if (lastRunOver) {
        if (!loopAtEnd_) {
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
            zd_Log(-1, 4, 0, "");
        } else {
            wavesReset();
            waves_[0].canBeRun = true;
            zd_Log(-1, 5, 0, "");
        }
    }

    // 0x101719B0: save finished waves or waves which may activate their successor.
    if (save_) {
        u32 mask = 0;
        for (size_t i = 0; i < waves_.size() && i < 32; ++i)
            if (waves_[i].finished || waves_[i].canActivateNext) mask |= u32(1) << i;
        if (mask != saveMask_) {
            saveMask_ = mask;
            if (Universe* universe = Universe::instance()) universe->saves().hordeWrite(object->zd_SaveKeyGet(), mask);
        }
    }
}

void AI_Horde::zd_Log(i32 wave, i32 what, i32 enemy, const char* text) const {
    zd_FlowEvent e{zd_FlowEvent::kHorde, wave, enemy, what};
    e.object = object;
    std::snprintf(e.text, sizeof(e.text), "%s", text);
    zd_FlowLogAdd(e);
}

}  // namespace rabbids
