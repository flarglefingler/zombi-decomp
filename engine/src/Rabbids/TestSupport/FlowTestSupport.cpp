// Tools only, not in the original DLL: the fixtures of the game flow: a level script's method call and a sequencer's
// triggers, the developer menu's keys and its rows pressed by name, the save service (start, step, continue, the test switches that mark chickens,
// the survival mode, a sequence or an activator as done), an area change, a bed, the missions' execs, the subtitles,
// the profile and a discovered shortcut.
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)
// Test fixtures: they set state for the check scripts.

#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Inspection/Tools.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <string>

#include "Abi/Inspection.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/SafeHouseStations.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Triggers/Sequencer_LD.h"
#include "Rabbids/UserInterface/GamePad/APPDigicode.h"
#include "Rabbids/UserInterface/GamePad/AppDoorPicking.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Rabbids/UserInterface/Menus/DeveloperRows.h"

namespace Rabbids::Inspection {

namespace {

// The component class of an object's AI instances (OBJ_MDFGet's `type`, Abi/AiFunctionTable.h: 69 AI).
constexpr i64 kAiModifierClass = 0x45;

// The SCR stock a script method is called with (Trigger.h: 0x841960): its size, its class hash and where it keeps the
// object word of the stock's object (the four object words start at +0x28, as the trigger tests read them).
constexpr size_t kScrStockSize = 0x8c;
constexpr u32 kScrStockClassHash = 0xA423B612u;
constexpr size_t kScrStockObjectOffset = 0x28;

// The load mode of an area change by the tools (rabbids::SynchroLoading's, GameFlow::levelChange: modes 5 and 6).
constexpr i32 kAreaChangeLoadMode = 6;

}  // namespace

i32 Tools::scriptMethodCall(OBJ* object, const char* className, i32 rank, const char* method, u32 argument,
                            u32 argument1, OBJ* stockObject) {
    // The binding of ai::Trigger (0x6DBA50: the object's rank-th AI modifier of the class, 0x102FE760: the
    // class registrator's method of the name), then the call with the SCR stock (0x6688B0)
    const u32 classId = reflx::hashName(className);
    MDF* modifier = nullptr;
    for (i64 i = 0, found = 0; !modifier; i++) {
        MDF* candidate = g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierClass, i);
        if (!candidate) break;
        const char* name = g_ai_EngineInterface->modelClassNameGet(candidate);
        if (name && reflx::hashName(name) == classId && found++ == rank) modifier = candidate;
    }

    ai::Model* instance = modifier ? g_ai_EngineInterface->modelGet(modifier) : nullptr;
    if (!instance) return -2;
    const reflx::Method* record = g_reflx_ClassRegistratorInterface->methodGet(classId, reflx::hashName(method));
    if (!record) return -3;
    std::array<u8, kScrStockSize> stock{};
    std::memcpy(stock.data(), &argument, sizeof(argument));
    std::memcpy(stock.data() + sizeof(argument), &argument1, sizeof(argument1));
    if (stockObject) {
        const u32 word = g_ai_EngineInterface->scrObjectWordGet(stockObject);  // the SCR object word at +0x28
        std::memcpy(stock.data() + kScrStockObjectOffset, &word, sizeof(word));
    }

    const reflx::MethodParams params{stock.data(), u32(stock.size()), kScrStockClassHash, false};
    return record->function(instance, &params);
}

i32 Tools::sequencerTriggersRun(OBJ* object, i32 index, bool execution) {
    const Sequencer_LD* sequencer = instanceOf<Sequencer_LD>(object);
    if (!sequencer) return -1;
    i32 passed = 0;
    for (size_t i = 0; i < sequencer->sequences().size(); i++) {
        const Sequencer_LD::Sequence& sequence = sequencer->sequences()[i];
        if (index < 0 ? sequence.complete : size_t(index) != i) continue;
        for (const ai::Trigger& trigger : execution ? sequence.execution : sequence.activation)
            if (trigger.hasMethod() && trigger.run() != 0) passed++;
    }

    return passed;
}

void Tools::localSecondSet(i32 second) { Rabbids::localSecondSet(second); }

bool Tools::debugMenuOpen() {
    GameFlow* flow = GameFlow::instance();
    return flow && flow->debugMenuOpen();
}

void Tools::debugMenuKey(i32 button) {
    if (button >= 0 && button < DebugInput::kCount) DebugInput::hostPress(DebugInput::Button(button));
}

bool Tools::developerRowPress(const char* group, const char* word, const char* value, char* answer, i32 answerSize) {
    std::string text;
    const bool done = Rabbids::developerRowPress(group ? group : "", word ? word : "", value, text);
    if (answer && answerSize > 0) std::snprintf(answer, size_t(answerSize), "%s", text.c_str());
    return done;
}

void Tools::saveServiceStart() {
    if (Universe* universe = Universe::instance()) universe->saves().activate();
}

void Tools::saveServiceStep() {
    if (Universe* universe = Universe::instance()) universe->saves().update();
}

bool Tools::saveServiceReady() {
    Universe* universe = Universe::instance();
    return universe && universe->saves().listed() && !universe->saves().busy();
}

bool Tools::saveContinue(u32 slot) {
    Universe* universe = Universe::instance();
    return universe && universe->saves().continueLoad(slot);
}

void Tools::testChickenSet(bool on) {
    if (Universe* universe = Universe::instance()) universe->saves().testChickenSet(on);
}

void Tools::testSurvivalSet(bool on) {
    if (Universe* universe = Universe::instance()) universe->saves().testSurvivalSet(on);
}

void Tools::testSequenceDone(i32 map, u32 sequencerKey, u32 index) {
    if (Universe* universe = Universe::instance()) universe->saves().testSequenceDone(map, sequencerKey, index);
}

void Tools::testActivatorDone(i32 map, u32 eventKey) {
    if (Universe* universe = Universe::instance()) universe->saves().testActivatorDone(map, eventKey);
}

void Tools::testMissionPlayerTake() {
    if (MissionManager* missionManager = MissionManager::instance()) missionManager->testPlayerTake();
}

bool Tools::testAreaChange(u32 state, i32 mapId) {
    Universe* universe = Universe::instance();
    if (!universe || universe->gameFlow().current() != GameFlow::kPlay) return false;
    if (!universe->gameFlow().lifeEnded()) universe->saves().snapshot();
    universe->gameFlow().levelChange(state, mapId, kAreaChangeLoadMode, true);

    return true;
}

void Tools::coopFrame(f32 dt) { CoopLink::frame(dt); }

bool Tools::bedUse(u32 objectKey) {
    OBJ* object = g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(objectKey) : nullptr;
    InteractiveBed* bed = object ? instanceOf<InteractiveBed>(object) : nullptr;
    PlayerManager* playerManager = PlayerManager::instance();

    return bed && playerManager && bed->useForCheck(playerManager->slot(0));
}

bool Tools::missionAct(i32 action, i32 mission, i32 objective) {
    // The exec bodies' checks (Rabbids/Triggers/TriggerExec.cpp) and calls
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager) return false;
    switch (action) {
        case 0:  // activates the objective (Exec_ActivateMissionObjective, 0x1001E570)
            return missionManager->objective(mission, objective) && missionManager->activate(mission, objective);
        case 1:  // validates the objective (0x10023F50)
            return missionManager->objective(mission, objective) && missionManager->hasPlayer() &&
                   missionManager->validate(mission, objective);
        case 2:  // validates the mission in silence (0x10023EE0)
            return missionManager->missionSilence(mission);
        case 3:  // validates the objective in silence (0x10023FF0)
            return missionManager->objectiveSilence(mission, objective);
        case 4:  // resets the mission (0x10021EC0)
            return missionManager->reset(mission);
        default:
            return false;
    }
}

bool Tools::subtitlesShow(bool show) {
    Universe* universe = Universe::instance();
    if (!universe) return false;
    // The option as the options menu's item 7 sets it (MainMenuOptions.cpp): the save's, which the options' later
    // applications (the input's reset, the first frame's) read back
    universe->saves().optionBoolSet("noSubtitles", !show);
    universe->subtitlesOffSet(!show);
    return true;
}

bool Tools::profileSelect(bool rebirth) {
    Universe* universe = Universe::instance();
    return universe && universe->saves().testProfileSelect(rebirth);
}

bool Tools::shortcutDiscover(i32 shortcutId) {
    GameManager* gameManager = GameManager::instance();
    if (!gameManager) return false;
    gameManager->shortcutDiscover(shortcutId);  // 0x101B38D0
    return true;
}

}  // namespace Rabbids::Inspection
