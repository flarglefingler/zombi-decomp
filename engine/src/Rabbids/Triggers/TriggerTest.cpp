#include "Rabbids/Triggers/TriggerTest.h"

#include <vector>

#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"

// sharedLib::TriggerTest (hash 0x71DDC7CA, registration 0x10036F60): the generic script tests. A test is true when
// its method's result is not 0. This file holds the class's constructor, the method table (the records of
// 0x10036F60, each forwarding to its body) and the bodies of the tests on the inventory, the missions, the sound
// signals and the spawners; the tests on the objects, the timers and the zones are in TriggerTestObjects.cpp, those
// on the GamePad, the dialogue, the lockpick and the scanner in TriggerTestGamePad.cpp.
// Folded together from five files, each part keeps its own comments, addresses and markers. Was:
//   trigger_test.cpp            the constructor and the method table
//   trigger_test_inventory.cpp  the inventory tests (looting, applications' state, inventory enter and exit)
//   trigger_test_missions.cpp   the mission, objective, game flow and player-start tests
//   trigger_test_sound.cpp      the sound signal test
//   trigger_test_spawners.cpp   the test on a group of spawners' dead zombies

namespace sharedLib {

TriggerTest::TriggerTest(const reflx::View&) {}

namespace {
// The methods' records (0x10036F60: {name, hash, 0, the method}; each forwards to its body,
// Test_PivotInBV 0x1002E8E0 -> 0x10033600...), the mirrored ones in the registration's order. [I] The
// others (69 in all) aren't registered yet: docs/gameplay/flow/plan.md 2, packages 6 and 11
reflx::Method g_methods[] = {
    {"Test_AlwaysTrue", 0, 0, &test::alwaysTrue},                                    // 0x1002DF20
    {"Test_AlwaysFalse", 0, 0, &test::alwaysFalse},                                  // 0x10212D40
    {"Test_MultiGAOApply", 0, 0, &test::multiGaoApply},                              // 0x1002E670
    {"Test_MultiGAORender", 0, 0, &test::multiGaoRender},                            // 0x1002E6A0
    {"Test_PivotInBV", 0, 0, &test::pivotInBV},                                      // 0x1002E8E0
    {"Test_ActorPivotInBV", 0, 0, &test::actorPivotInBV},                            // 0x1002DEC0 -> 0x1002FFC0
    {"Test_OBJ_CustomBits", 0, 0, &test::objCustomBits},                             // 0x1002E6D0
    {"Test_OBJ_MultipleCustomBits", 0, 0, &test::objMultipleCustomBits},             // 0x1002E700
    {"Test_ObjIsOnScreen", 0, 0, &test::objIsOnScreen},                              // 0x1002E730
    {"Test_SNF_ActivatorInArea", 0, 0, &test::snfActivatorInArea},                   // 0x1002EA30
    {"Test_IsNearEnough", 0, 0, &test::isNearEnough},                                // 0x1002E460
    {"Test_Timer", 0, 0, &test::timer},                                              // 0x1002EB20
    {"Test_EnemiesNumber", 0, 0, &test::enemiesNumber},                              // 0x1002E190
    {"Test_IsLooting", 0, 0, &test::isLooting},                                      // 0x1002E430
    {"Test_AppsState", 0, 0, &test::appsState},                                      // 0x1002DF50
    {"Test_EnterInventory", 0, 0, &test::enterInventory},                            // 0x1002E1F0
    {"Test_PlayerIsInDeepWater", 0, 0, &test::playerIsInDeepWater},                  // 0x1002E970
    {"Test_ExitInventory", 0, 0, &test::exitInventory},                              // 0x1002E2B0
    {"Test_EnterDoorPicking", 0, 0, &test::enterDoorPicking},                        // 0x1002E1C0 -> 0x10030A00
    {"Test_LockPickUnlockLevel", 0, 0, &test::lockPickUnlockLevel},                  // 0x1002E580 -> 0x100315C0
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
    {"Test_BlueLight_MsgLD_IsAnalyzed", 0, 0, &test::blueLightMsgLDIsAnalyzed},      // 0x1002DFE0
    {"Test_ObjectIsScannerMarked", 0, 0, &test::objectIsScannerMarked},              // 0x1002E7F0
    {"Test_IsAutoInjectorIsFull", 0, 0, &test::isAutoInjectorIsFull},                // 0x1002E370
    {"Test_ObjectIsScannerFocused", 0, 0, &test::objectIsScannerFocused},            // 0x1002E7C0 -> 0x10032B30
    {"Test_BlueLightEnter", 0, 0, &test::blueLightEnter},                            // 0x1002DF80 -> 0x100302D0
    {"Test_BlueLightExit", 0, 0, &test::blueLightExit},                              // 0x1002DFB0 -> 0x100302F0
    {"Test_ObjectInBlueLightRange", 0, 0, &test::objectInBlueLightRange},            // 0x1002E760
    {"Test_GameflowOutro", 0, 0, &test::gameflowOutro},                              // 0x1002E340
    {"Test_IsSurvivorMode", 0, 0, &test::isSurvivorMode},                            // 0x1002E550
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

void TriggerTest::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace sharedLib

// sharedLib::TriggerTest's inventory tests (docs/gameplay/inventory.md 13): the GamePad inventory
// application just turned on or off, the DRC manager's events (+0x6E0) of the frame before.
namespace sharedLib {

using namespace Rabbids;

namespace test {

i32 isLooting(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E430 -> 0x10030DB0: the open inventory's current loot object's identity.
    const reflx::View* values = methodParams(params);
    if (!values) return 1;

    const DRCManager* drcManager = DRCManager::instance();
    const AppInventory* inventory = drcManager ? drcManager->inventory() : nullptr;
    OBJ* target = paramObject(*values, "m_lootTarget");

    if (!target || !inventory || !inventory->on()) return 0;

    const AI_InteractiveObjectCallback* container = inventory->lootContainer();
    return container && container->object == target;
}

i32 enterInventory(ai::Model*, const reflx::MethodParams*) {
    // 0x10030AB0: the AI manager's +0x5C's +0x6E0 bit 9 (no null test; the parameters, m_Invert,
    // aren't read). [I] Without the DRC manager: 0
    const DRCManager* drcManager = DRCManager::instance();
    return drcManager && (drcManager->events() & DRCManager::kInventoryEntered) ? 1 : 0;
}

i32 appsState(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002DF50 -> 0x10030220: the selected application's m_status, with an optional
    // comparison against an APP_Radar target at +0x298 (type 17, [I] unmirrored).
    const reflx::View* values = methodParams(params);
    if (!values) return 1;

    const i32 type = values->i32Field("m_apps").value_or(0);
    const i32 status = values->i32Field("m_state").value_or(0);
    const DRCManager* drcManager = DRCManager::instance();
    const DRCApplication* application = drcManager ? drcManager->applicationAt(type) : nullptr;

    return application && application->status() == status;
}

i32 exitInventory(ai::Model*, const reflx::MethodParams*) {
    // 0x10030BC0: bit 10
    const DRCManager* drcManager = DRCManager::instance();
    return drcManager && (drcManager->events() & DRCManager::kInventoryExited) ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib

// sharedLib::TriggerTest's mission tests (docs/gameplay/flow/scripts.md 5.2): the mission manager's
// flags of the mission or objective their parameters name ({m_mission, m_objective}, data::EnumRef
// values); false without them. No inversion.
namespace sharedLib {

using namespace Rabbids;

namespace test {

namespace {
// The SCR stock's words of the mission tests (0x10031772..0x1003177C): the mission at +0, the objective at +4
constexpr size_t kStockMission = 0;
constexpr size_t kStockObjective = 4;

// The SCR stock's first word of the tests with an inversion (playerRebirth, playerComeFromShortcut) and of
// zombiSpawnedDead (m_invert): non-zero reverses the result
constexpr size_t kStockInvert = 0;

// GameFlow's +0x84 flags: bit 3 is set while the outro plays (0x10030C20)
constexpr u32 kGameFlowOutroBit = 8u;

// GameFlow's +0xDC mode, the way the world was entered (GameFlow::mode)
constexpr i32 kFlowModeContinue = 1;  // the saved game was resumed (0x10033AA0)
constexpr i32 kFlowModeRebirth = 2;   // the player was reborn (0x10033A30)
constexpr i32 kFlowModeShortcut = 3;  // the macro map's travel (0x10033880, 0x10217C30)
}  // namespace

i32 missionIsActive(ai::Model*, const reflx::MethodParams* params) {
    // 0x10031690: 0x102E6E90 (m_active)
    const reflx::View* values = methodParams(params);
    MissionManager* missionManager = MissionManager::instance();
    if (!values || !missionManager) return 0;

    return missionManager->missionActive(enumValue(*values, "m_mission")) ? 1 : 0;
}

i32 missionIsValidated(ai::Model*, const reflx::MethodParams* params) {
    // 0x100316F0: 0x102E6FB0 (m_validated)
    const reflx::View* values = methodParams(params);
    MissionManager* missionManager = MissionManager::instance();
    if (!values || !missionManager) return 0;

    return missionManager->missionValidated(enumValue(*values, "m_mission")) ? 1 : 0;
}

i32 missionObjectiveIsActive(ai::Model*, const reflx::MethodParams* params) {
    // 0x10031750: 0x102E6ED0. The SCR stock holds the mission at +0 and the objective at +4
    // (0x10031772..0x1003177C)
    MissionManager* missionManager = MissionManager::instance();

    // (the two stock words stay in the call's arguments: as named locals they compile to another order)
    if (const auto stock = methodStock(params); !stock.empty()) {
        const bool active = missionManager && missionManager->objectiveActive(i32(stockWord(stock, kStockMission)),
                                                                              i32(stockWord(stock, kStockObjective)));

        return active ? 1 : 0;
    }

    const reflx::View* values = methodParams(params);
    if (!values || !missionManager) return 0;

    return missionManager->objectiveActive(enumValue(*values, "m_mission"), enumValue(*values, "m_objective")) ? 1 : 0;
}

i32 missionObjectiveIsValidated(ai::Model*, const reflx::MethodParams* params) {
    // 0x100317C0: 0x102E6F40
    const reflx::View* values = methodParams(params);
    MissionManager* missionManager = MissionManager::instance();
    if (!values || !missionManager) return 0;

    const bool validated =
        missionManager->objectiveValidated(enumValue(*values, "m_mission"), enumValue(*values, "m_objective"));

    return validated ? 1 : 0;
}

i32 gameflowOutro(ai::Model*, const reflx::MethodParams*) {
    // 0x10030C20: only GameFlow +0x84 bit 3; the trigger's m_Invert is not read.
    const GameFlow* flow = GameFlow::instance();
    return flow && (flow->flags() & kGameFlowOutroBit) ? 1 : 0;
}

i32 isSurvivorMode(ai::Model*, const reflx::MethodParams* params) {
    // 0x10031200 -> 0x101BD280: missing parameters give true; m_invertTest negates the mode.
    const reflx::View* values = methodParams(params);
    if (!values) return 1;

    const Universe* universe = Universe::instance();
    const bool survival = universe && universe->saves().survivorMode();

    return survival != values->boolField("m_invertTest").value_or(false);
}

i32 isJapanVersion(ai::Model*, const reflx::MethodParams*) {
    // 0x1002E400 -> 0x10030DA0 (no parameters read): the game object's Japan flag (+0x1139), false on PC
    // (docs/gameplay/gore.md 10). Without the object the DLL reads a null pointer: [I] false.
    const Universe* universe = Universe::instance();
    return universe && universe->japanVersion() ? 1 : 0;
}

i32 playerRebirth(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E9A0 -> 0x10033A30: flow +0xDC is 2. EmptyParam's
    // m_Invert (0x01E8F312) reverses the result. The shipped
    // CineEvt_RebirthVIDEO trigger has m_Invert = 0.
    bool invert = false;
    if (const auto stock = methodStock(params); !stock.empty())
        invert = stockWord(stock, kStockInvert) != 0;
    else if (const reflx::View* values = methodParams(params))
        invert = values->boolField("m_Invert").value_or(false);
    else
        return 0;

    const GameFlow* flow = GameFlow::instance();

    return ((flow && flow->mode() == kFlowModeRebirth) != invert) ? 1 : 0;
}

i32 playerComeFromShortcut(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002E910 -> 0x10033880: flow +0xDC is 3 (the macro map's travel, 0x10217C30); EmptyParam's
    // m_Invert reverses the result
    bool invert = false;
    if (const auto stock = methodStock(params); !stock.empty())
        invert = stockWord(stock, kStockInvert) != 0;
    else if (const reflx::View* values = methodParams(params))
        invert = values->boolField("m_Invert").value_or(false);
    else
        return 0;

    const GameFlow* flow = GameFlow::instance();

    return ((flow && flow->mode() == kFlowModeShortcut) != invert) ? 1 : 0;
}

i32 playerResumeSavedGame(ai::Model*, const reflx::MethodParams*) {
    // 0x1002E9D0 -> 0x10033AA0 reads only flow +0xDC.
    const GameFlow* flow = GameFlow::instance();
    return flow && flow->mode() == kFlowModeContinue ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib

// sharedLib::TriggerTest's sound test (docs/gameplay/ambient_animals.md 6): the animals managers'
// "Stop Animals" sequences ask whether SLib raises a sound signal.
namespace sharedLib {

namespace {
constexpr size_t kTrackCount = 16;  // SLib's signal tracks, the length of m_Track
constexpr u32 kAllTracks = 0xFFFF;  // the mask when no track is ticked (0x10034320: -1 becomes 0xFFFF)
}  // namespace

i32 test::soundSignal(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002EAC0 -> 0x10034320 {m_Track (16 flags, 0x1002DBC0), m_Id}: the mask is the ticked tracks'
    // bits (none ticked: every track); the answer is slib::ai vt+0x154 (0xC32380 -> 0x5D35F0) with the
    // mask and the id. Without parameters 0 (0x10034320 returns before the call)
    const reflx::View* values = Rabbids::methodParams(params);
    if (!values) return 0;

    u32 mask = 0;
    for (size_t track = 0; track < kTrackCount; ++track)
        if (values->byteElement("m_Track", track).value_or(0) != 0) mask |= 1u << track;
    if (mask == 0) mask = kAllTracks;
    const i32 id = values->i32Field("m_Id").value_or(0);

    return Rabbids::g_slib_ai->soundSignalTest(mask, id) ? 1 : 0;
}

}  // namespace sharedLib

// sharedLib::TriggerTest's test on a group of spawners: how many of their zombies are dead
// (docs/gameplay/flow/scripts.md 2). The revisit sequencers of Missions 8 and 13 and the beach and
// labyrinth clears of Mission 10 wait on it.
namespace sharedLib {

using namespace Rabbids;

namespace test {

namespace {
// The SCR stock's object slots (0x1003040F.. the four words at +0x28, +0x2C, +0x30, +0x34) and ratio
constexpr size_t kStockObjectCount = 4;
constexpr size_t kStockObjects[kStockObjectCount] = {0x28, 0x2C, 0x30, 0x34};
constexpr size_t kStockRatio = 0x14;

// The component class of an object's AI modifier, class 69 "AI" of the AI function table's list
constexpr i64 kAiModifierClass = 0x45;

// The spawner status of a spawner whose zombie is dead or gone ([I] the first of the two statuses 0x1023D790 tests)
constexpr i32 kSpawnerStatusDead = 1;

// OBJ_MDFGet(object, 0x45, 0) and ai::EngineInterface vt+0x2C: the object's first AI instance, a spawner
// or none ([I] the DLL's class test, vt+0x20(0x1AB0B55D) and the registrator's vt+0x2C, is C++'s here)
AI_Spawner_Template* spawnerOf(OBJ* object) {
    MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierClass, 0);
    return modifier ? dynamic_cast<AI_Spawner_Template*>(g_ai_EngineInterface->modelGet(modifier)) : nullptr;
}
}  // namespace

i32 zombiSpawnedDead(ai::Model*, const reflx::MethodParams* params) {
    // 0x1002EB50 -> 0x10034880 {m_objects, m_ratio, m_invert}: the SCR stock's four object words, ratio
    // float (+0x14) and invert word (+0); else the trigger's struct (0x1002DC10). Each listed object in
    // order, ending the walk at the first one that is null or not loaded (the references' test); its
    // first AI instance, when it is a spawner, counts as spawned, and as dead when the spawner's status
    // (0x1023D790: 0x1023DBF0 first, then status 1 or 2) says its zombie is dead or gone. True when
    // spawned × m_ratio <= dead (so none at all is true), the opposite with m_invert.
    std::vector<OBJ*> objects;
    f32 ratio = 0.0f;
    bool invert = false;

    if (const auto stock = methodStock(params); !stock.empty()) {
        for (const size_t offset : kStockObjects) objects.push_back(stockObject(stock, offset));
        ratio = stockFloat(stock, kStockRatio);
        invert = stockWord(stock, kStockInvert) != 0;
    } else {
        const reflx::View* values = methodParams(params);
        if (!values) return 0;
        objects = paramObjects(*values, "m_objects");
        ratio = values->f32Field("m_ratio").value_or(0.0f);
        invert = values->boolField("m_invert").value_or(false);
    }

    i32 spawned = 0;
    i32 dead = 0;
    for (OBJ* object : objects) {
        if (!object) break;

        AI_Spawner_Template* spawner = spawnerOf(object);
        if (!spawner) continue;

        spawned++;
        if (spawner->statusIs(kSpawnerStatusDead)) dead++;
    }

    bool result = invert;
    if (f32(spawned) * ratio <= f32(dead)) result = !invert;
    return result ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
