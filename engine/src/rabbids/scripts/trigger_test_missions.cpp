// sharedLib::TriggerTest's mission tests (docs/gameplay/flow/scripts.md 5.2): the mission manager's
// flags of the mission or objective their parameters name ({m_mission, m_objective}, data::EnumRef
// values); false without them. No inversion.

#include "rabbids/flow/key_by_mission.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/flow/save_manager/save_manager.h"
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

i32 gameflowOutro(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10030C20: only GameFlow +0x84 bit 3; the trigger's m_Invert is not read.
    const zd_GameFlow* flow = zd_GameFlow::instance();
    return flow && (flow->flags() & 8u) ? 1 : 0;
}

i32 isSurvivorMode(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10031200 -> 0x101BD280: missing parameters give true; m_invertTest negates the mode.
    const reflx::View* v = methodParams(p);
    if (!v) return 1;
    const Universe* universe = Universe::instance();
    const bool survival = universe && universe->saves().survivorMode();

    return survival != v->boolField("m_invertTest").value_or(false);
}

i32 isJapanVersion(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1002E400 -> 0x10030DA0 (no parameters read): the game object's Japan flag (+0x1139), false on PC
    // (docs/gameplay/gore.md 10). Without the object the DLL reads a null pointer: [I] false.
    const Universe* universe = Universe::instance();
    return universe && universe->japanVersion() ? 1 : 0;
}

i32 playerRebirth(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002E9A0 -> 0x10033A30: flow +0xDC is 2. EmptyParam's
    // m_Invert (0x01E8F312) reverses the result. The shipped
    // CineEvt_RebirthVIDEO trigger has m_Invert = 0.
    bool invert = false;
    if (const auto stock = methodStock(p); !stock.empty())
        invert = stockWord(stock, 0) != 0;
    else if (const reflx::View* v = methodParams(p))
        invert = v->boolField("m_Invert").value_or(false);
    else
        return 0;
    const zd_GameFlow* flow = zd_GameFlow::instance();

    return ((flow && flow->mode() == 2) != invert) ? 1 : 0;
}

i32 playerComeFromShortcut(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002E910 -> 0x10033880: flow +0xDC is 3 (the macro map's travel, 0x10217C30); EmptyParam's
    // m_Invert reverses the result
    bool invert = false;
    if (const auto stock = methodStock(p); !stock.empty())
        invert = stockWord(stock, 0) != 0;
    else if (const reflx::View* v = methodParams(p))
        invert = v->boolField("m_Invert").value_or(false);
    else
        return 0;
    const zd_GameFlow* flow = zd_GameFlow::instance();

    return ((flow && flow->mode() == 3) != invert) ? 1 : 0;
}

i32 playerResumeSavedGame(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1002E9D0 -> 0x10033AA0 reads only flow +0xDC.
    const zd_GameFlow* flow = zd_GameFlow::instance();
    return flow && flow->mode() == 1 ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
