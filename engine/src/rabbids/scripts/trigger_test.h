#pragma once

#include "abi/ai_model.h"
#include "abi/reflx.h"
#include "rabbids/reflx/reflection.h"

// sharedLib::TriggerTest (hash 0x71DDC7CA; registration 0x10036F60, 69 methods): the generic script
// tests, an AI model on the kit objects the triggers name (Triggers.obj, Dominapse_TrigTest) and on the
// loading objects (a rabbids::DynLoading's own zone test), whose methods test the objects their
// parameters name (docs/gameplay/flow/scripts.md 2). A test is true when its method's result isn't 0.
// The families: rabbids/scripts/trigger_test_objects.cpp (always, timers, objects, zones) and
// rabbids/scripts/trigger_test_missions.cpp (the missions').
namespace sharedLib {

class TriggerTest final : public ai::Model {
public:
    static constexpr const char* kClassName = "sharedLib::TriggerTest";

    explicit TriggerTest(const reflx::View& values);

    // 0x10036F60: the class's methods registered (vt+0x28), those mirrored ([I] docs/deviations.md)
    static void methodsRegister();
};

namespace test {
i32 alwaysTrue(ai::Model*, const reflx::zd_MethodParams*);          // 0x101CB1F0
i32 alwaysFalse(ai::Model*, const reflx::zd_MethodParams*);         // 0x1005D250
i32 snfActivatorInArea(ai::Model*, const reflx::zd_MethodParams*);   // 0x10033C10
i32 timer(ai::Model*, const reflx::zd_MethodParams*);               // 0x10034540
i32 objCustomBits(ai::Model*, const reflx::zd_MethodParams*);       // 0x10032030
i32 objMultipleCustomBits(ai::Model*, const reflx::zd_MethodParams*);  // 0x100320F0
i32 multiGaoApply(ai::Model*, const reflx::zd_MethodParams*);       // 0x10031830
i32 multiGaoRender(ai::Model*, const reflx::zd_MethodParams*);      // 0x10031C30
i32 pivotInBV(ai::Model*, const reflx::zd_MethodParams*);           // 0x10033600
i32 actorPivotInBV(ai::Model*, const reflx::zd_MethodParams*);      // 0x1002FFC0

// (rabbids/scripts/trigger_test_missions.cpp)
i32 missionObjectiveIsActive(ai::Model*, const reflx::zd_MethodParams*);     // 0x10031750
i32 missionObjectiveIsValidated(ai::Model*, const reflx::zd_MethodParams*);  // 0x100317C0
i32 missionIsValidated(ai::Model*, const reflx::zd_MethodParams*);           // 0x100316F0
i32 missionIsActive(ai::Model*, const reflx::zd_MethodParams*);              // 0x10031690
i32 gameflowOutro(ai::Model*, const reflx::zd_MethodParams*);                // 0x10030C20
i32 isSurvivorMode(ai::Model*, const reflx::zd_MethodParams*);               // 0x10031200
i32 isJapanVersion(ai::Model*, const reflx::zd_MethodParams*);               // 0x10030DA0
i32 playerRebirth(ai::Model*, const reflx::zd_MethodParams*);                // 0x10033A30
i32 playerResumeSavedGame(ai::Model*, const reflx::zd_MethodParams*);        // 0x10033AA0
i32 playerComeFromShortcut(ai::Model*, const reflx::zd_MethodParams*);       // 0x10033880

// (rabbids/scripts/trigger_test_inventory.cpp)
i32 isLooting(ai::Model*, const reflx::zd_MethodParams*);       // 0x10030DB0
i32 enterInventory(ai::Model*, const reflx::zd_MethodParams*);  // 0x10030AB0
i32 playerIsInDeepWater(ai::Model*, const reflx::zd_MethodParams*);  // 0x100339A0
i32 appsState(ai::Model*, const reflx::zd_MethodParams*);        // 0x10030220
i32 exitInventory(ai::Model*, const reflx::zd_MethodParams*);   // 0x10030BC0

// (rabbids/scripts/trigger_test_sound.cpp)
i32 soundSignal(ai::Model*, const reflx::zd_MethodParams*);  // 0x1002EAC0

// (rabbids/scripts/trigger_test_door_picking.cpp)
i32 enterDoorPicking(ai::Model*, const reflx::zd_MethodParams*);    // 0x10030A00
i32 lockPickUnlockLevel(ai::Model*, const reflx::zd_MethodParams*);  // 0x100315C0

// (rabbids/scripts/trigger_test_dialog.cpp)
i32 isDialogFinished(ai::Model*, const reflx::zd_MethodParams*);  // 0x10030CC0

// (rabbids/scripts/trigger_test_actors.cpp)
i32 isNearEnough(ai::Model*, const reflx::zd_MethodParams*);       // 0x10030E50
i32 enemiesNumber(ai::Model*, const reflx::zd_MethodParams*);     // 0x100308F0
i32 isOnePlayerAlive(ai::Model*, const reflx::zd_MethodParams*);  // 0x10031080
i32 playerHealthRatio(ai::Model*, const reflx::zd_MethodParams*);  // 0x100338F0
i32 isFlashLightDisplayed(ai::Model*, const reflx::zd_MethodParams*);  // 0x10030D40
i32 checkIsShooting(ai::Model*, const reflx::zd_MethodParams*);        // 0x10030610
i32 checkInputs(ai::Model*, const reflx::zd_MethodParams*);            // 0x10030400
i32 objIsOnScreen(ai::Model*, const reflx::zd_MethodParams*);     // 0x100324B0
i32 objectInBlueLightRange(ai::Model*, const reflx::zd_MethodParams*);  // 0x100328E0

// (rabbids/scripts/trigger_test_spawners.cpp)
i32 zombiSpawnedDead(ai::Model*, const reflx::zd_MethodParams*);  // 0x10034880

// (rabbids/scripts/trigger_test_scanner.cpp)
i32 enterScanner(ai::Model*, const reflx::zd_MethodParams*);             // 0x10030AD0
i32 exitScanner(ai::Model*, const reflx::zd_MethodParams*);              // 0x10030BE0
i32 scanObject(ai::Model*, const reflx::zd_MethodParams*);               // 0x10034140
i32 objectIsScannerAnalyzed(ai::Model*, const reflx::zd_MethodParams*);  // 0x10032A90
i32 blueLightMsgLDIsAnalyzed(ai::Model*, const reflx::zd_MethodParams*);  // 0x10030310
i32 objectIsScannerMarked(ai::Model*, const reflx::zd_MethodParams*);    // 0x10032BD0
i32 isAutoInjectorIsFull(ai::Model*, const reflx::zd_MethodParams*);     // 0x10030C50
i32 objectIsScannerFocused(ai::Model*, const reflx::zd_MethodParams*);   // 0x10032B30
i32 blueLightEnter(ai::Model*, const reflx::zd_MethodParams*);           // 0x100302D0
i32 blueLightExit(ai::Model*, const reflx::zd_MethodParams*);            // 0x100302F0

// (rabbids/scripts/trigger_test_drc.cpp)
i32 drcApplicationActive(ai::Model*, const reflx::zd_MethodParams*);     // 0x10030770
i32 drcIsPressedByPlayer(ai::Model*, const reflx::zd_MethodParams*);     // 0x100307D0
}  // namespace test

}  // namespace sharedLib
