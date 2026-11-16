#include "Rabbids/Flow/Loading/dyn_loading.h"

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/Loading/loading_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

namespace {
LoadingManager* loadingManager() {
    Universe* u = Universe::instance();
    return u ? &u->loading() : nullptr;
}

// The universe's +0x74 / +0x81 test the update and Exec_Load share: a whole-session load wanted (the
// loading manager's wanted state to be loaded, with WOR_Reinit after its commit)
bool sessionLoadWanted(const LoadingManager& lm) { return lm.isWantedLoad(lm.wanted()) && lm.reinitAfter(); }

// The tools' log (--flow): asked for (1) or dropped (0)
void loadingLog(const DynLoading& d, i32 what, u32 state) {
    FlowEvent e{FlowEvent::kLoading, what, 0, i32(state)};
    e.object = d.object;
    flowLogAdd(e);
}
}  // namespace

DynLoading::DynLoading(const reflx::View& values)
    : m_TriggerTest(values.structField("m_TriggerTest")),
      m_TargetMapByMission(values.structField("m_TargetMapByMission")) {}

void DynLoading::init() { m_TriggerTest.bind(modifier); }

void DynLoading::update(f32) {
    // 0x101B13F0
    LoadingManager* lm = loadingManager();
    if (!lm || sessionLoadWanted(*lm)) return;
    if (picked_ == 0) {
        if (m_TriggerTest.hasMethod() && m_TriggerTest.run() != 0) load();
        return;
    }

    if (lm->isLoaded(picked_)) {
        if (!lm->isWantedLoad(lm->wanted())) return;
    } else if (lm->isWantedLoad(picked_)) {
        return;
    }

    if (m_TriggerTest.hasMethod()) m_TriggerTest.run();
    loadingLog(*this, 0, picked_);
    picked_ = 0;
}

void DynLoading::load() {
    // 0x101B12B0
    picked_ = m_TargetMapByMission.key();
    LoadingManager* lm = loadingManager();
    if (picked_ != 0) {
        loadingLog(*this, 1, picked_);
        if (lm) lm->request(picked_, 3, true);  // 0x101B2310(state, 3, 1) (0x101B24D0 before it, unread)
        return;
    }

    g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
}

bool DynLoading::loaded() const {
    const LoadingManager* lm = loadingManager();
    return picked_ != 0 && lm && lm->isLoaded(picked_);
}

bool DynLoading::loading() const {
    const LoadingManager* lm = loadingManager();
    return picked_ != 0 && lm && lm->isWantedLoad(picked_);
}

void DynLoading::execLoad() {
    // 0x101B11A0
    LoadingManager* lm = loadingManager();
    if (lm && !sessionLoadWanted(*lm) && picked_ == 0) load();
}

namespace {
i32 isLoaded(ai::Model* instance, const reflx::MethodParams*) {
    const auto* d = dynamic_cast<const DynLoading*>(instance);
    return d && d->loaded() ? 1 : 0;
}

i32 isLoading(ai::Model* instance, const reflx::MethodParams*) {
    const auto* d = dynamic_cast<const DynLoading*>(instance);
    return d && d->loading() ? 1 : 0;
}

i32 execLoadMethod(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* d = dynamic_cast<DynLoading*>(instance)) d->execLoad();
    return 1;
}

reflx::Method g_methods[] = {
    {"Test_IsLoaded", 0, 0, &isLoaded},
    {"Test_IsLoading", 0, 0, &isLoading},
    {"Exec_Load", 0, 0, &execLoadMethod},
};
}  // namespace

void DynLoading::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
