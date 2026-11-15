#include "rabbids/gpe/scanner/minimap_objective.h"

#include "rabbids/flow/key_by_mission.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/missions/mission.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/player/player_manager.h"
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

namespace {

// The hooks' (0x101F00E0, 0x101F00B0: the instance from the AI modifier)
void callbackApplyOn(ai::Model* m) {
    if (auto* o = dynamic_cast<MiniMap_Objective*>(m)) o->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* o = dynamic_cast<MiniMap_Objective*>(m)) o->applyOff();
}

}  // namespace

void MiniMap_Objective::applyOn() {
    // 0x101F01B0
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapObjectiveAdd(object, this);
}

void MiniMap_Objective::applyOff() {
    // 0x101F0180
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapObjectiveRemove(object);
}

void MiniMap_Objective::zd_Start() {
    // 0x101F01E0 (the base's start, 0x101FFEF0, nothing)
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    applyOn();  // (with the players list: 0x101E0630)
    bool apply = true;
    if (MissionManager* mm = MissionManager::instance()) {
        if (s_objective* o = mm->objective(missionEnumId(), objectiveEnumId())) {
            o->marker = g_AIFunctionTable->OBJ_ObjRefGet(object);  // +0x3C (+0x40 DAT_1038245C)
            apply = o->active;                                      // +0x38
        } else {
            // Without that objective, applied when the manager's generic objectives (+0x58,
            // 0x102E6B00) have m_objective_enumID
            apply = mm->genericObjective(objectiveEnumId()) != nullptr;
        }
    }

    if (useObjectiveFloor_) ScannerPickable::floorSet(objectiveFloor_);  // 0x101E1F90 (+0x110, +0x114 the same)
    if (modifier) g_AIFunctionTable->MDF_ControlApplySet(modifier, apply ? 1 : 0);
}

namespace {

i32 applyOn(ai::Model* m, const reflx::zd_MethodParams*) {
    // 0x101F00E0 -> 0x101F01B0: with the players list (DAT_103952F4), on its minimap objectives
    // (0x101E0630); 1
    callbackApplyOn(m);
    return 1;
}

i32 applyOff(ai::Model* m, const reflx::zd_MethodParams*) {
    // 0x101F00B0 -> 0x101F0180: with the players list, off them (0x101E11E0); 1
    callbackApplyOff(m);
    return 1;
}

reflx::zd_Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &applyOn},    // 0x101F00E0
    {"ApplyOff_CB", 0, 0, &applyOff},  // 0x101F00B0
};

}  // namespace

void MiniMap_Objective::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

bool MiniMap_Objective::hiddenByLostItems() const {
    // 0x101BCE00 (the save manager's +0xBF8 is the count of its lost-items records), 0x102E6C50, 0x102E6B40
    Universe* u = Universe::instance();
    if (!u || !u->saves().hasLostItems()) return false;
    MissionManager* mm = MissionManager::instance();
    if (!mm || !mm->activeWithGenericObjective()) return false;
    const s_mission* m = mm->mission(missionEnumId_);

    return m && m->hasGenericObjective && objectiveEnumId_ != 0xB;
}

}  // namespace rabbids
