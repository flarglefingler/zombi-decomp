#include "rabbids/gpe/scanner/minimap_objective.h"

#include "rabbids/flow/key_by_mission.h"
#include "rabbids/interfaces.h"
#include "rabbids/missions/mission.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {

MiniMap_Objective::MiniMap_Objective(const reflx::View& values) : ScannerPickable(values) {
    // 0x101F0380 with the reflected fields (0x101F03C0)
    Tuning t(values, kClassName);
    missionEnumId_ = zd_EnumValue(values, "m_mission_enumID");
    objectiveEnumId_ = zd_EnumValue(values, "m_objective_enumID");
    icon_ = t.i("m_icon");
    circleRadius_ = t.f("m_CircleRadius");
    tvDisplayOn_ = t.b("mb_TV_Display_ON");
    tvDisplayZOffset_ = t.f("m_TV_Display_Z_Offset");
    useObjectiveFloor_ = t.b("m_Use_Specific_MiniMap_Floor");
    objectiveFloor_ = t.i("m_Specific_MiniMap_Floor_ID");
}

void MiniMap_Objective::zd_Start() {
    // 0x101F01E0 (the base's start, 0x101FFEF0, nothing)
    bool apply = true;
    if (MissionManager* mm = MissionManager::instance()) {
        if (s_objective* o = mm->objective(missionEnumId(), objectiveEnumId())) {
            o->marker = g_AIFunctionTable->OBJ_ObjRefGet(object);  // +0x3C (+0x40 DAT_1038245C)
            apply = o->active;                                      // +0x38
        } else {
            apply = false;  // (0x102E6B00 on the manager's +0x58: [I] not mirrored)
        }
    }
    if (useObjectiveFloor_) ScannerPickable::floorSet(objectiveFloor_);  // 0x101E1F90 (+0x110, +0x114 the same)
    if (modifier) g_AIFunctionTable->MDF_ControlApplySet(modifier, apply ? 1 : 0);
}

namespace {

i32 applyOn(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x101F00E0 -> 0x101F01B0: with the minimap (DAT_103952F4, rabbids::MiniMap), the objective added
    // to it (0x101E0630); 1. [I] The minimap isn't mirrored: 1 alone (docs/deviations.md T90)
    return 1;
}

i32 applyOff(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x101F00B0 -> 0x101F0180: with the minimap, the objective taken off it (0x101E11E0); 1. [I] As
    // ApplyOn_CB
    return 1;
}

reflx::zd_Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &applyOn},    // 0x101F00E0
    {"ApplyOff_CB", 0, 0, &applyOff},  // 0x101F00B0
};

}  // namespace

void MiniMap_Objective::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
