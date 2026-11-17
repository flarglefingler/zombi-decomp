#include "Rabbids/Triggers/TriggerExec.h"

#include <utility>

#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/score_manager.h"

// sharedLib::TriggerExec (class hash 0x719E1ED3, registration 0x10027890): the class itself, its table of
// registered script methods, and the execs of its inventory (docs/gameplay/inventory.md 13), mission
// (docs/gameplay/flow/scripts.md 5.2), rebirth-rule and survivor-score (docs/gameplay/score.md 4) families; the
// other families are in TriggerExecDisplay.cpp, TriggerExecObjects.cpp and TriggerExecPlayer.cpp.
// Was: trigger_exec.cpp (the class and the method table), trigger_exec_inventory.cpp (the inventory and Prepper
// pad execs), trigger_exec_missions.cpp (the mission execs), trigger_exec_rebirth.cpp (the rebirth-rule execs),
// trigger_exec_score.cpp (the survivor score exec).

namespace {

// The game players' slots (PlayerManager::slot's index range: the players list of 0x102DB320)
constexpr i32 kPlayerSlotCount = 4;

// The SCR stock's fields (0xA423B612, docs/gameplay/flow/scripts.md 2) an exec reads in place of its parameters
constexpr size_t kStockPlayerId = 0;  // Exec_InventoryRemoveItem (0x10020DD0): the player
constexpr size_t kStockItemType = 4;  // Exec_InventoryRemoveItem (0x10020DD0): the item type
constexpr size_t kStockPoints = 0;    // Exec_AddSurvivorScorePoints (0x1001F420): the points

}  // namespace

namespace sharedLib {

TriggerExec::TriggerExec(const reflx::View&) {}

namespace {
// The methods' records (0x10027890: {name, hash, 0, the method}; each method forwards to its body,
// Exec_GaoControlFlagSet 0x1001B760 -> 0x100201C0...), the mirrored ones in the registration's order.
// [I] The others (Exec_ReInitObject 0x1001BA90, Exec_DestroyObject 0x1001B520, ... 76 in all) aren't
// registered yet: docs/gameplay/flow/plan.md 2, packages 6 and 11
reflx::Method g_methods[] = {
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
    {"Exec_ActivatorEventDRCUnlockDoorPlaceholder", 0, 0,
     &exec::activatorEventDrcUnlockDoorPlaceholder},  // 0x1001B2B0 -> 0x1001EA30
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
    {"Exec_AllowFriendZombies", 0, 0, &exec::allowFriendZombies},  // 0x1001B490 -> 0x1001F490
    {"Exec_ResetPlayerHealthAndFlashLight", 0, 0, &exec::resetPlayerHealthAndFlashLight},  // 0x1001BB50
};
}  // namespace

void TriggerExec::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace sharedLib

// sharedLib::TriggerExec's inventory and Prepper pad methods (docs/gameplay/inventory.md 13): an
// item given to a player's inventory, the Prepper pad's level set. Each first asks the save manager
// (0x101BB530, [I] not mirrored), whose answer none reads.
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 inventoryAddItem(ai::Model*, const reflx::MethodParams* params) {
    // 0x10020C60 {m_PlayerId +0, m_ItemType +4, m_Count +8} (0x88F6759F): the player's actor
    // (0x102DB320: an active slot's +0x44) with an inventory (+0xDB0), when the count fits
    // (0x1024A290), the item added (0x1024A1C0 with the template's count and the stack's maximum);
    // 1 whatever
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const i32 player = values->i32Field("m_PlayerId").value_or(0);
    const i32 itemType = values->i32Field("m_ItemType").value_or(0);
    const i32 count = values->i32Field("m_Count").value_or(0);
    PlayerManager* playerManager = PlayerManager::instance();
    Player* gamePlayer =
        playerManager && 0 <= player && player < kPlayerSlotCount ? playerManager->slot(player) : nullptr;
    Inventory* inventory = gamePlayer && gamePlayer->actor ? gamePlayer->actor->inventory() : nullptr;

    if (inventory && inventory->fits(itemType, count)) inventory->add(itemType, count, -1, true);
    return 1;
}

i32 inventoryRemoveItem(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001B8B0 -> 0x10020DD0. Same parameter struct as add; m_Count
    // is read into the block but never consumed. The two itemRemove calls
    // are intentional: the second is inside Inventory::remove (0x1024A710).
    const auto stock = methodStock(params);
    const reflx::View* values = methodParams(params);
    if (stock.empty() && !values) return 0;
    const i32 player =
        !stock.empty() ? i32(stockWord(stock, kStockPlayerId)) : values->i32Field("m_PlayerId").value_or(0);
    const i32 itemType =
        !stock.empty() ? i32(stockWord(stock, kStockItemType)) : values->i32Field("m_ItemType").value_or(0);
    PlayerManager* players = PlayerManager::instance();
    Player* gamePlayer = players && player >= 0 && player < kPlayerSlotCount ? players->slot(player) : nullptr;

    if (!gamePlayer || !gamePlayer->actor) return 1;

    DRCManager* drcManager = DRCManager::instance();
    if (AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr) inventory->itemRemove(itemType);
    if (Inventory* inventory = gamePlayer->actor->inventory()) {
        inventory->remove(itemType, inventory->indexOf(itemType));
    }

    return 1;
}

i32 drcUpgrade(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001E300 {m_level}: game player 0's Prepper pad level (0x1019A820); 1
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const i32 level = values->i32Field("m_level").value_or(0);
    PlayerManager* playerManager = PlayerManager::instance();
    if (Player* gamePlayer = playerManager ? playerManager->slot(0) : nullptr) gamePlayer->drcLevelSet(level);

    return 1;
}

i32 forceItemHasBeenSeen(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001FDC0 {m_Item} (0x0D9A3632): game player 0 (0x102DBCF0, the players list's +0x10C8) sees
    // the item without the notice (0x10199D90(item, 0)); 1, 0 without the player. (The save manager's
    // 0x101BB530 is read first, its result unused)
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    PlayerManager* playerManager = PlayerManager::instance();
    Player* gamePlayer = playerManager ? playerManager->slot(0) : nullptr;
    if (!gamePlayer) return 0;
    gamePlayer->itemSeen(values->i32Field("m_Item").value_or(0), false);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib

// sharedLib::TriggerExec's mission methods (docs/gameplay/flow/scripts.md 5.2): their parameters
// ({m_mission, m_objective}, data::EnumRef values) to the mission manager (DAT_1039602C). Each first
// asks the save manager 0x101BB530 (GF+0x84 bit 6, or GF+0x14 clear), whose answer none reads.
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 activateMissionObjective(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001E570: with the manager and the objective found (0x102E6BB0), the activation (0x102E7070)
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const i32 mission = enumValue(*values, "m_mission");
    const i32 objective = enumValue(*values, "m_objective");
    MissionManager* missionManager = MissionManager::instance();

    if (!missionManager || !missionManager->objective(mission, objective)) return 0;

    return missionManager->activate(mission, objective) ? 1 : 0;
}

i32 validateMissionObjective(ai::Model*, const reflx::MethodParams* params) {
    // 0x10023F50: with the manager, the objective found and the pad's player (MM+0xB4), the
    // validation (0x102E71B0)
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const i32 mission = enumValue(*values, "m_mission");
    const i32 objective = enumValue(*values, "m_objective");
    MissionManager* missionManager = MissionManager::instance();

    if (!missionManager || !missionManager->objective(mission, objective) || !missionManager->hasPlayer()) return 0;

    return missionManager->validate(mission, objective) ? 1 : 0;
}

i32 validateMissionInSilence(ai::Model*, const reflx::MethodParams* params) {
    // 0x10023EE0 {m_mission}: 0x102E8650
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager) return 0;

    return missionManager->missionSilence(enumValue(*values, "m_mission")) ? 1 : 0;
}

i32 validateMissionObjectiveInSilence(ai::Model*, const reflx::MethodParams* params) {
    // 0x10023FF0: 0x102E8740
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager) return 0;

    return missionManager->objectiveSilence(enumValue(*values, "m_mission"), enumValue(*values, "m_objective")) ? 1 : 0;
}

i32 resetMission(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001BB20 -> 0x10021EC0 {m_mission}: 0x102E7560
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager) return 0;

    return missionManager->reset(enumValue(*values, "m_mission")) ? 1 : 0;
}

}  // namespace exec

}  // namespace sharedLib

namespace sharedLib::exec {

i32 setSpecificRebirthRule(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x10022910, decoded by 0x1001A700: rule, death execs, optional map/state table.
    const reflx::View* view = Rabbids::methodParams(params);
    if (!view) return 0;
    auto* flow = Rabbids::GameFlow::instance();
    if (!flow) return 1;
    flow->rebirthRuleSet(view->i32Field("m_SpecificRebirthRule").value_or(0));
    std::vector<ai::Trigger> triggers;
    for (size_t i = 0; i < view->arraySize("m_ExecutionTriggers"); ++i) {
        ai::Trigger trigger(view->element("m_ExecutionTriggers", i));
        trigger.bind(instance ? instance->modifier : nullptr);
        triggers.push_back(std::move(trigger));
    }

    flow->deathTriggersSet(std::move(triggers));
    const i32 rebirthMap = Rabbids::enumValue(*view, "m_RebirthMapId");
    const Rabbids::KeyByMission states(view->structField("m_RebirthWogByMission"));
    if (rebirthMap && !states.keys.empty()) flow->rebirthOverrideSet(rebirthMap, states);

    return 1;
}

i32 cancelSpecificRebirthRule(ai::Model*, const reflx::MethodParams*) {
    // 0x1001F4B0 -> 0x1019CB80, no parameters.
    if (auto* flow = Rabbids::GameFlow::instance()) flow->specificRebirthCancel();
    return 1;
}

}  // namespace sharedLib::exec

// sharedLib::TriggerExec's exec on the survivor's score (docs/gameplay/score.md 4).
namespace sharedLib {

using namespace Rabbids;

namespace exec {

i32 addSurvivorScorePoints(ai::Model*, const reflx::MethodParams* params) {
    // 0x1001F420 (sharedLib::TriggerExec::SurvivorScorePointsParam, class 0xBA5369FF, whose first word
    // 0x1001A770 reads): the points; the save manager read first (0x101BB530, its result unused),
    // then the game player 0 given them (0x102A8160(0, points)); 1, 0 without parameters.
    // (From the SCR stock, 0xA423B612: its word 0 the points. No shipped trigger or script calls it:
    // docs/formats/census.md)
    u32 points = 0;
    if (const auto stock = methodStock(params); !stock.empty()) {
        points = stockWord(stock, kStockPoints);
    } else if (const reflx::View* values = methodParams(params)) {
        points = values->u32Field("m_Points").value_or(0);
    } else {
        return 0;
    }

    if (ScoreManager* scoreManager = ScoreManager::instance()) scoreManager->awardPoints(0, points);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
