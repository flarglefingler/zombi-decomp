#include "Rabbids/Gameplay/Scanner/MiniMap_Objective.h"

#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Flow/Missions/Mission.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

MiniMap_Objective::MiniMap_Objective(const reflx::View& values) : ScannerPickable(values) {
    // 0x101F0380 with the reflected fields (0x101F03C0)
    Tuning t(values, kClassName);
    m_mission_enumID = enumValue(values, "m_mission_enumID");
    m_objective_enumID = enumValue(values, "m_objective_enumID");
    m_icon = t.i("m_icon");
    m_CircleRadius = t.f("m_CircleRadius");
    tvDisplayOn_ = t.b("mb_TV_Display_ON");
    m_TV_Display_Z_Offset = t.f("m_TV_Display_Z_Offset");
    m_Use_Specific_MiniMap_Floor = t.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = t.i("m_Specific_MiniMap_Floor_ID");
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

void MiniMap_Objective::start() {
    // 0x101F01E0 (the base's start, 0x101FFEF0, nothing)
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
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

    if (m_Use_Specific_MiniMap_Floor)
        ScannerPickable::floorSet(m_Specific_MiniMap_Floor_ID);  // 0x101E1F90 (+0x110, +0x114 the same)
    if (modifier) g_AIFunctionTable->MDF_ControlApplySet(modifier, apply ? 1 : 0);
}

namespace {

i32 applyOn(ai::Model* m, const reflx::MethodParams*) {
    // 0x101F00E0 -> 0x101F01B0: with the players list (DAT_103952F4), on its minimap objectives
    // (0x101E0630); 1
    callbackApplyOn(m);
    return 1;
}

i32 applyOff(ai::Model* m, const reflx::MethodParams*) {
    // 0x101F00B0 -> 0x101F0180: with the players list, off them (0x101E11E0); 1
    callbackApplyOff(m);
    return 1;
}

reflx::Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &applyOn},    // 0x101F00E0
    {"ApplyOff_CB", 0, 0, &applyOff},  // 0x101F00B0
};

}  // namespace

void MiniMap_Objective::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

bool MiniMap_Objective::hiddenByLostItems() const {
    // 0x101BCE00 (the save manager's +0xBF8 is the count of its lost-items records), 0x102E6C50, 0x102E6B40
    Universe* u = Universe::instance();
    if (!u || !u->saves().hasLostItems()) return false;
    MissionManager* mm = MissionManager::instance();
    if (!mm || !mm->activeWithGenericObjective()) return false;
    const s_mission* m = mm->mission(m_mission_enumID);

    return m && m->hasGenericObjective && m_objective_enumID != 0xB;
}

}  // namespace Rabbids
