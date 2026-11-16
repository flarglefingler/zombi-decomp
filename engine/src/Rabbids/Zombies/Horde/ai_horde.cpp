#include "Rabbids/Zombies/Horde/ai_horde.h"

#include <cstdio>

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Library/Interfaces.h"

namespace rabbids {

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

}  // namespace rabbids
