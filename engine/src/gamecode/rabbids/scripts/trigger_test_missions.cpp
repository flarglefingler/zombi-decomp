// sharedLib::TriggerTest's mission tests (docs/gameplay/flow/scripts.md 5.2): the mission manager's
// flags of the mission or objective their parameters name ({m_mission, m_objective}, data::EnumRef
// values); false without them. No inversion.

#include "rabbids/flow/key_by_mission.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

i32 missionIsActive(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10031690: 0x102E6E90 (m_active)
    const reflx::View* v = methodParams(p);
    MissionManager* mm = MissionManager::instance();
    if (!v || !mm) return 0;
    return mm->missionActive(zd_EnumValue(*v, "m_mission")) ? 1 : 0;
}

i32 missionIsValidated(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x100316F0: 0x102E6FB0 (m_validated)
    const reflx::View* v = methodParams(p);
    MissionManager* mm = MissionManager::instance();
    if (!v || !mm) return 0;
    return mm->missionValidated(zd_EnumValue(*v, "m_mission")) ? 1 : 0;
}

i32 missionObjectiveIsActive(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10031750: 0x102E6ED0. The SCR stock holds the mission at +0 and the objective at +4
    // (0x10031772..0x1003177C)
    MissionManager* mm = MissionManager::instance();
    if (const auto stock = methodStock(p); !stock.empty())
        return mm && mm->objectiveActive(i32(stockWord(stock, 0)), i32(stockWord(stock, 4))) ? 1 : 0;
    const reflx::View* v = methodParams(p);
    if (!v || !mm) return 0;
    return mm->objectiveActive(zd_EnumValue(*v, "m_mission"), zd_EnumValue(*v, "m_objective")) ? 1 : 0;
}

i32 missionObjectiveIsValidated(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x100317C0: 0x102E6F40
    const reflx::View* v = methodParams(p);
    MissionManager* mm = MissionManager::instance();
    if (!v || !mm) return 0;
    return mm->objectiveValidated(zd_EnumValue(*v, "m_mission"), zd_EnumValue(*v, "m_objective")) ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
