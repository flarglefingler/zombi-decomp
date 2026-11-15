// sharedLib::TriggerExec's mission methods (docs/gameplay/flow/scripts.md 5.2): their parameters
// ({m_mission, m_objective}, data::EnumRef values) to the mission manager (DAT_1039602C). Each first
// asks the save manager 0x101BB530 (GF+0x84 bit 6, or GF+0x14 clear), whose answer none reads.

#include "rabbids/flow/key_by_mission.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 activateMissionObjective(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001E570: with the manager and the objective found (0x102E6BB0), the activation (0x102E7070)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 mission = zd_EnumValue(*v, "m_mission"), objective = zd_EnumValue(*v, "m_objective");
    MissionManager* mm = MissionManager::instance();
    if (!mm || !mm->objective(mission, objective)) return 0;

    return mm->activate(mission, objective) ? 1 : 0;
}

i32 validateMissionObjective(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10023F50: with the manager, the objective found and the pad's player (MM+0xB4), the
    // validation (0x102E71B0)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 mission = zd_EnumValue(*v, "m_mission"), objective = zd_EnumValue(*v, "m_objective");
    MissionManager* mm = MissionManager::instance();
    if (!mm || !mm->objective(mission, objective) || !mm->hasPlayer()) return 0;

    return mm->validate(mission, objective) ? 1 : 0;
}

i32 validateMissionInSilence(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10023EE0 {m_mission}: 0x102E8650
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    MissionManager* mm = MissionManager::instance();
    if (!mm) return 0;

    return mm->missionSilence(zd_EnumValue(*v, "m_mission")) ? 1 : 0;
}

i32 validateMissionObjectiveInSilence(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10023FF0: 0x102E8740
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    MissionManager* mm = MissionManager::instance();
    if (!mm) return 0;

    return mm->objectiveSilence(zd_EnumValue(*v, "m_mission"), zd_EnumValue(*v, "m_objective")) ? 1 : 0;
}

i32 resetMission(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BB20 -> 0x10021EC0 {m_mission}: 0x102E7560
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    MissionManager* mm = MissionManager::instance();
    if (!mm) return 0;

    return mm->reset(zd_EnumValue(*v, "m_mission")) ? 1 : 0;
}

}  // namespace exec

}  // namespace sharedLib
