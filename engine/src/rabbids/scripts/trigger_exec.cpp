#include "rabbids/scripts/trigger_exec.h"

#include "rabbids/scripts/methods.h"

namespace sharedLib {

TriggerExec::TriggerExec(const reflx::View&) {}

namespace {
// The methods' records (0x10027890: {name, hash, 0, the method}; each method forwards to its body,
// Exec_GaoControlFlagSet 0x1001B760 -> 0x100201C0...), the mirrored ones in the registration's order.
// [I] The others (Exec_ReInitObject 0x1001BA90, Exec_DestroyObject 0x1001B520, ... 76 in all) aren't
// registered yet: docs/gameplay/flow/plan.md 2, packages 6 and 11
reflx::zd_Method g_methods[] = {
    {"Exec_LaunchCredits", 0, 0, &exec::launchCredits},                        // 0x1001B8E0
    {"Exec_SaveAndGoToMainMenu", 0, 0, &exec::saveAndGoToMainMenu},            // 0x1001BBB0
    {"Exec_MdfActive", 0, 0, &exec::mdfActive},                                // 0x1001B910
    {"Exec_MdfVisible", 0, 0, &exec::mdfVisible},                              // 0x1001B940
    {"Exec_GaoControlFlagSet", 0, 0, &exec::gaoControlFlagSet},                // 0x1001B760
    {"Exec_Teleporter", 0, 0, &exec::teleporter},                              // 0x1001BEE0
    {"Exec_Teleport", 0, 0, &exec::teleport},                                  // 0x1001BE20
    {"Exec_TeleportSight", 0, 0, &exec::teleportSight},                        // 0x1001BEB0
    {"Exec_OBJ_MultipleCustomBitsSet", 0, 0, &exec::objMultipleCustomBitsSet}, // 0x1001BA30
    {"Exec_SendPaf", 0, 0, &exec::sendPaf},                                    // 0x1001BBE0 -> 0x10022130
    {"Exec_DuplicateObj", 0, 0, &exec::duplicateObj},                          // 0x1001B670
    {"Exec_PlaySnd", 0, 0, &exec::playSnd},                                    // 0x1001BA60
    {"Exec_StartFade", 0, 0, &exec::startFade},                                // 0x1001BD00
    {"Exec_InventoryRemoveItem", 0, 0, &exec::inventoryRemoveItem},            // 0x1001B8B0
    {"Exec_InventoryAddItem", 0, 0, &exec::inventoryAddItem},                  // 0x1001B850
    {"Exec_SwitchPlayerFlashLightMode", 0, 0, &exec::switchPlayerFlashLightMode},  // 0x1001BDF0
    {"Exec_StartPlayerAction", 0, 0, &exec::startPlayerAction},                // 0x1001BD30
    {"Exec_StartPlayersound", 0, 0, &exec::startPlayersound},                  // 0x1001BD60
    {"Exec_ForceItemHasBeenSeen", 0, 0, &exec::forceItemHasBeenSeen},          // 0x1001B6A0
    {"Exec_ActivateMissionObjective", 0, 0, &exec::activateMissionObjective},  // 0x1001B1F0
    {"Exec_ValidateMissionObjective", 0, 0, &exec::validateMissionObjective},  // 0x1001BF40
    {"Exec_ResetMission", 0, 0, &exec::resetMission},                          // 0x1001BB20
    {"Exec_ValidateMissionInSilence", 0, 0, &exec::validateMissionInSilence},  // 0x1001BF10
    {"Exec_ValidateMissionObjectiveInSilence", 0, 0, &exec::validateMissionObjectiveInSilence},  // 0x1001BF70
    {"Exec_MiniMap_NavGeoGhost_VisibleSet", 0, 0, &exec::miniMapNavGeoGhostVisibleSet},  // 0x1001B970
    {"Exec_MiniMap_Objective_Set_Floor_ID", 0, 0, &exec::miniMapObjectiveSetFloorId},  // 0x1001B9A0
    {"Exec_MiniMap_VisibilitySet", 0, 0, &exec::miniMapVisibilitySet},                  // 0x1001B9D0
    {"ExecDRCUpgrade", 0, 0, &exec::drcUpgrade},                               // 0x1001B190
    {"Exec_ShortcutLoadingLocking", 0, 0, &exec::shortcutLoadingLocking},     // 0x1001BCA0 -> 0x10022AF0
    {"Exec_AddSurvivorScorePoints", 0, 0, &exec::addSurvivorScorePoints},      // 0x1001B460 -> 0x1001F420
    {"Exec_ResetScanState", 0, 0, &exec::resetScanState},                      // 0x1001BB80
    {"Exec_ForcePlayerMoves_Set", 0, 0, &exec::forcePlayerMovesSet},           // 0x1001B700
    {"Exec_ForcePlayerDyn", 0, 0, &exec::forcePlayerDyn},                      // 0x1001B6D0
    {"Exec_ActivatorEventLockInputs", 0, 0, &exec::activatorEventLockInputs}, // 0x1001B3A0 -> 0x1001ED60
    {"Exec_ActivatorEventLockPlayer", 0, 0, &exec::activatorEventLockPlayer}, // 0x1001B3D0 -> 0x1001EE00
    {"Exec_ActivatorEventHidePlayer", 0, 0, &exec::activatorEventHidePlayer}, // 0x1001B370 -> 0x1001ECB0
    {"Exec_ActivatorEventDRCUnlockDoorPlaceholder", 0, 0, &exec::activatorEventDrcUnlockDoorPlaceholder},  // 0x1001B2B0 -> 0x1001EA30
    {"Exec_ActivatorEventHideHUD", 0, 0, &exec::activatorEventHideHUD},       // 0x1001B310 -> 0x1001EB60
    {"Exec_ActivatorEventHideCrosshair", 0, 0, &exec::activatorEventHideCrosshair}, // 0x1001B2E0 -> 0x1001EAC0
    {"Exec_DisplayIntroCinematicText", 0, 0, &exec::displayIntroCinematicText}, // 0x1001B580 -> 0x1001F700
    {"Exec_DisplayRebirthMessage", 0, 0, &exec::displayRebirthMessage},       // 0x1001B5E0 -> 0x1001F7A0
    {"Exec_DisplayText", 0, 0, &exec::displayText},                            // 0x1001B610 -> 0x1001F880
    {"Exec_SetGameInPause", 0, 0, &exec::setGameInPause},               // 0x1001BC10 -> 0x10022880
    {"Exec_SetSpecificRebirthRule", 0, 0, &exec::setSpecificRebirthRule},
    {"Exec_CancelSpecificRebirthRule", 0, 0, &exec::cancelSpecificRebirthRule},
    {"Exec_StartRebirthLoading", 0, 0, &exec::startRebirthLoading},  // 0x1001BD90 -> 0x10022E70
    {"Exec_RenderParamActivate", 0, 0, &exec::renderParamActivate},  // 0x1001BAF0 -> 0x10021E40
    {"Exec_StartCinematicCamera", 0, 0, &exec::startCinematicCamera},  // 0x1001BCD0 -> 0x10022B80
    {"Exec_StopCinematicCamera", 0, 0, &exec::stopCinematicCamera},    // 0x1001BDC0 -> 0x10022E90
    {"Exec_DialDirectPlay", 0, 0, &exec::dialDirectPlay},              // 0x1001B550 -> 0x1001F5D0
    {"Exec_ShakeCamOfPlayer", 0, 0, &exec::shakeCamOfPlayer},          // 0x1001BC70 -> 0x10022A00
    {"Exec_TeleportObjectToPlayerBone", 0, 0, &exec::teleportObjectToPlayerBone},  // 0x1001BE80 -> 0x10023600
    {"Exec_AddLinearImpulse", 0, 0, &exec::addLinearImpulse},                  // 0x1001B400 -> 0x1001EEA0
    {"Exec_ActivatorAddInterestingPointForZombie", 0, 0, &exec::activatorAddInterestingPointForZombie},  // 0x1001B250
    {"Exec_AllowFriendZombies", 0, 0, &exec::allowFriendZombies},              // 0x1001B490 -> 0x1001F490
    {"Exec_ResetPlayerHealthAndFlashLight", 0, 0, &exec::resetPlayerHealthAndFlashLight},  // 0x1001BB50
};
}  // namespace

void TriggerExec::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace sharedLib
