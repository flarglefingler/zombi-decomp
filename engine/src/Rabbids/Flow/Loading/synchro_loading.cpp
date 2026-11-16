#include "Rabbids/Flow/Loading/synchro_loading.h"

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Flow/Loading/loading_manager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

SynchroLoading::SynchroLoading(const reflx::View& values)
    : m_TriggerTest(values.structField("m_TriggerTest")), m_TargetMapId(enumValue(values, "m_TargetMapId")),
      m_TargetMapByMission(values.structField("m_TargetMapByMission")),
      m_NoEllipseCine(values.boolField("m_NoEllipseCine").value_or(false)) {}

void SynchroLoading::reset() {
    // 0x101B48D0
    picked_ = 0;
    timer_ = -1.0f;
}

void SynchroLoading::init() {
    // 0x101B4780 (0x1019F8A0: nothing). [I] The trigger bound now (the original binds it as the
    // values load: ai::Trigger::bind)
    m_TriggerTest.bind(modifier);
}

void SynchroLoading::update(f32 dt) {
    // 0x101B47A0
    if (-1.0f < timer_) {
        if (timer_ <= 1.0f) {
            timer_ = timer_ + dt;
            return;
        }

        if (picked_ == 0) {
            load();
            return;
        }

        Universe* u = Universe::instance();
        const LoadingManager* lm = u ? &u->loading() : nullptr;
        if (lm && !lm->isWantedLoad(picked_) && !lm->isLoaded(picked_)) {  // 0x101B2500, 0x101B24D0
            picked_ = 0;
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
        }

        return;
    }

    if (picked_ == 0 && m_TriggerTest.hasMethod() && m_TriggerTest.run() != 0) {
        timer_ = 0.0f;
        if (MissionManager* mm = MissionManager::instance()) mm->recapReset(0);  // 0x102E8FC0(0)
    }
}

void SynchroLoading::load() {
    // 0x101B46E0
    if (picked_ != 0) return;
    picked_ = m_TargetMapByMission.key();  // 0x101B1F40 (with the object's name, vt+0xC: the log's)
    if (picked_ == 0) {
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
        return;
    }

    Universe* u = Universe::instance();
    if (!u) return;
    if (!u->gameFlow().lifeEnded()) u->saves().snapshot();  // GF+0x14, 0x101C0020
    u->gameFlow().levelChange(picked_, m_TargetMapId, m_NoEllipseCine ? 6 : 5, true);
}

namespace {
// Exec_Load (0x101B4500 -> 0x101B46D0): the load (0x101B46E0); 1
i32 execLoad(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* s = dynamic_cast<SynchroLoading*>(instance)) s->load();
    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_Load", 0, 0, &execLoad},
};
}  // namespace

void SynchroLoading::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
