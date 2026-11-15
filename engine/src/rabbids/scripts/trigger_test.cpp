#include "rabbids/scripts/trigger_test.h"

#include "rabbids/scripts/methods.h"

namespace sharedLib {

TriggerTest::TriggerTest(const reflx::View&) {}

namespace {
// The methods' records (0x10036F60: {name, hash, 0, the method}; each forwards to its body,
// Test_PivotInBV 0x1002E8E0 -> 0x10033600...), the mirrored ones in the registration's order. [I] The
// others (69 in all) aren't registered yet: docs/gameplay/flow/plan.md 2, packages 6 and 11
reflx::zd_Method g_methods[] = {
    {"Test_AlwaysTrue", 0, 0, &test::alwaysTrue},                        // 0x1002DF20
    {"Test_AlwaysFalse", 0, 0, &test::alwaysFalse},                      // 0x10212D40
    {"Test_MultiGAOApply", 0, 0, &test::multiGaoApply},                  // 0x1002E670
    {"Test_MultiGAORender", 0, 0, &test::multiGaoRender},                // 0x1002E6A0
    {"Test_PivotInBV", 0, 0, &test::pivotInBV},                          // 0x1002E8E0
    {"Test_ActorPivotInBV", 0, 0, &test::actorPivotInBV},                // 0x1002DEC0 -> 0x1002FFC0
    {"Test_OBJ_CustomBits", 0, 0, &test::objCustomBits},                 // 0x1002E6D0
    {"Test_OBJ_MultipleCustomBits", 0, 0, &test::objMultipleCustomBits}, // 0x1002E700
    {"Test_ObjIsOnScreen", 0, 0, &test::objIsOnScreen},                  // 0x1002E730
    {"Test_SNF_ActivatorInArea", 0, 0, &test::snfActivatorInArea},        // 0x1002EA30
    {"Test_IsNearEnough", 0, 0, &test::isNearEnough},                     // 0x1002E460
    {"Test_Timer", 0, 0, &test::timer},                                  // 0x1002EB20
    {"Test_EnemiesNumber", 0, 0, &test::enemiesNumber},                  // 0x1002E190
    {"Test_IsLooting", 0, 0, &test::isLooting},                            // 0x1002E430
    {"Test_AppsState", 0, 0, &test::appsState},                        // 0x1002DF50
    {"Test_EnterInventory", 0, 0, &test::enterInventory},              // 0x1002E1F0
    {"Test_PlayerIsInDeepWater", 0, 0, &test::playerIsInDeepWater},    // 0x1002E970
    {"Test_ExitInventory", 0, 0, &test::exitInventory},                // 0x1002E2B0
    {"Test_EnterDoorPicking", 0, 0, &test::enterDoorPicking},          // 0x1002E1C0 -> 0x10030A00
    {"Test_LockPickUnlockLevel", 0, 0, &test::lockPickUnlockLevel},    // 0x1002E580 -> 0x100315C0
    {"Test_MissionObjectiveIsActive", 0, 0, &test::missionObjectiveIsActive},        // 0x1002E610
    {"Test_MissionObjectiveIsValidated", 0, 0, &test::missionObjectiveIsValidated},  // 0x1002E640
    {"Test_MissionIsValidated", 0, 0, &test::missionIsValidated},                    // 0x1002E5E0
    {"Test_MissionIsActive", 0, 0, &test::missionIsActive},                          // 0x1002E5B0
    {"Test_DRCApplicationActive", 0, 0, &test::drcApplicationActive},                // 0x1002E0D0 -> 0x10030770
    {"Test_DRCIsPressedByPlayer", 0, 0, &test::drcIsPressedByPlayer},                // 0x1002E100 -> 0x100307D0
    {"Test_EnterScanner", 0, 0, &test::enterScanner},                                // 0x1002E220
    {"Test_ExitScanner", 0, 0, &test::exitScanner},                                  // 0x1002E2E0
    {"Test_ScanObject", 0, 0, &test::scanObject},                                    // 0x1002EA60
    {"Test_ObjectIsScannerAnalyzed", 0, 0, &test::objectIsScannerAnalyzed},          // 0x1002E790
    {"Test_BlueLight_MsgLD_IsAnalyzed", 0, 0, &test::blueLightMsgLDIsAnalyzed},     // 0x1002DFE0
    {"Test_ObjectIsScannerMarked", 0, 0, &test::objectIsScannerMarked},              // 0x1002E7F0
    {"Test_IsAutoInjectorIsFull", 0, 0, &test::isAutoInjectorIsFull},                // 0x1002E370
    {"Test_ObjectIsScannerFocused", 0, 0, &test::objectIsScannerFocused},            // 0x1002E7C0 -> 0x10032B30
    {"Test_BlueLightEnter", 0, 0, &test::blueLightEnter},                            // 0x1002DF80 -> 0x100302D0
    {"Test_BlueLightExit", 0, 0, &test::blueLightExit},                              // 0x1002DFB0 -> 0x100302F0
    {"Test_ObjectInBlueLightRange", 0, 0, &test::objectInBlueLightRange},            // 0x1002E760
    {"Test_GameflowOutro", 0, 0, &test::gameflowOutro},                            // 0x1002E340
    {"Test_IsSurvivorMode", 0, 0, &test::isSurvivorMode},                          // 0x1002E550
    {"Test_IsOnePlayerAlive", 0, 0, &test::isOnePlayerAlive},                        // 0x1002E4F0
    {"Test_PlayerHealthRatio", 0, 0, &test::playerHealthRatio},                      // 0x1002E940
    {"Test_IsFlashLightDisplayed", 0, 0, &test::isFlashLightDisplayed},              // 0x1002E3D0
    {"Test_CheckInputs", 0, 0, &test::checkInputs},                                  // 0x1002E040
    {"Test_CheckIsShooting", 0, 0, &test::checkIsShooting},                          // 0x1002E070
    {"Test_IsJapanVersion", 0, 0, &test::isJapanVersion},                            // 0x1002E400
    {"Test_ZombiSpawnedDead", 0, 0, &test::zombiSpawnedDead},                        // 0x1002EB50
    {"Test_PlayerRebirth", 0, 0, &test::playerRebirth},                              // 0x1002E9A0
    {"Test_PlayerResumeSavedGame", 0, 0, &test::playerResumeSavedGame},              // 0x1002E9D0
    {"Test_PlayerComeFromShortcut", 0, 0, &test::playerComeFromShortcut},            // 0x1002E910
    {"Test_SoundSignal", 0, 0, &test::soundSignal},                                  // 0x1002EAC0
    {"Test_IsDialogFinished", 0, 0, &test::isDialogFinished},                        // 0x1002E3A0
};
}  // namespace

void TriggerTest::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace sharedLib
