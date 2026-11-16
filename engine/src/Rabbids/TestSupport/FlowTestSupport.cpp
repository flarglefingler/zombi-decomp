// Tools only, not in the original DLL: the fixtures of the game flow: script calls, the developer menu's keys, the save service, the test switches, the missions
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of). Test fixtures: they set state for the check scripts.

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/UserInterface/GamePad/DoorPicking/AppDoorPicking.h"
#include "Rabbids/UserInterface/GamePad/Digicode/APPDigicode.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelp/AimingHelper.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Triggers/Sequencer_LD.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/Cctv/APP_CCTV.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/Shape_Manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/PlayerZombieSpawner.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/Gameplay/Props/workbench.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/LocalTime.h"
#include "Rabbids/Effects/MatAnimGroup.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids::Inspection {

i32 Tools::scriptMethodCall(OBJ* object, const char* className, i32 rank, const char* method, u32 argument,
                            u32 argument1, OBJ* stockObject) {
    // The binding of ai::Trigger (0x6DBA50: the object's rank-th AI modifier of the class, 0x102FE760: the
    // class registrator's method of the name), then the call with the SCR stock (0x6688B0)
    const u32 classId = reflx::hashName(className);
    MDF* modifier = nullptr;
    for (i64 i = 0, found = 0; !modifier; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x45, i);
        if (!m) break;
        const char* name = g_ai_EngineInterface->modelClassNameGet(m);
        if (name && reflx::hashName(name) == classId && found++ == rank) modifier = m;
    }

    ai::Model* instance = modifier ? g_ai_EngineInterface->modelGet(modifier) : nullptr;
    if (!instance) return -2;
    const reflx::Method* record = g_reflx_ClassRegistratorInterface->methodGet(classId, reflx::hashName(method));
    if (!record) return -3;
    std::array<u8, 0x8c> stock{};
    std::memcpy(stock.data(), &argument, sizeof(argument));
    std::memcpy(stock.data() + sizeof(argument), &argument1, sizeof(argument1));
    if (stockObject) {
        const u32 word = g_ai_EngineInterface->scrObjectWordGet(stockObject);  // the SCR object word at +0x28
        std::memcpy(stock.data() + 0x28, &word, sizeof(word));
    }

    const reflx::MethodParams params{stock.data(), u32(stock.size()), 0xA423B612u, false};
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

void Tools::saveServiceStart() {
    if (Universe* u = Universe::instance()) u->saves().activate();
}

void Tools::saveServiceStep() {
    if (Universe* u = Universe::instance()) u->saves().update();
}

bool Tools::saveServiceReady() {
    Universe* u = Universe::instance();
    return u && u->saves().listed() && !u->saves().busy();
}

bool Tools::saveContinue(u32 slot) {
    Universe* u = Universe::instance();
    return u && u->saves().continueLoad(slot);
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
    if (MissionManager* mm = MissionManager::instance()) mm->testPlayerTake();
}

bool Tools::testAreaChange(u32 state, i32 mapId) {
    Universe* universe = Universe::instance();
    if (!universe || universe->gameFlow().current() != 0x14) return false;
    if (!universe->gameFlow().lifeEnded()) universe->saves().snapshot();
    universe->gameFlow().levelChange(state, mapId, 6, true);

    return true;
}

bool Tools::bedUse(u32 objectKey) {
    OBJ* object = g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(objectKey) : nullptr;
    InteractiveBed* bed = object ? instanceOf<InteractiveBed>(object) : nullptr;
    PlayerManager* pm = PlayerManager::instance();

    return bed && pm && bed->useForCheck(pm->slot(0));
}

bool Tools::missionAct(i32 action, i32 mission, i32 objective) {
    // The exec bodies' checks (Rabbids/Triggers/trigger_exec_missions.cpp) and calls
    MissionManager* mm = MissionManager::instance();
    if (!mm) return false;
    switch (action) {
        case 0:
            return mm->objective(mission, objective) && mm->activate(mission, objective);
        case 1:
            return mm->objective(mission, objective) && mm->hasPlayer() && mm->validate(mission, objective);
        case 2:
            return mm->missionSilence(mission);
        case 3:
            return mm->objectiveSilence(mission, objective);
        case 4:
            return mm->reset(mission);
        default:
            return false;
    }
}

bool Tools::subtitlesShow(bool show) {
    Universe* u = Universe::instance();
    if (!u) return false;
    u->subtitlesOffSet(!show);
    return true;
}

bool Tools::profileSelect(bool rebirth) {
    Universe* u = Universe::instance();
    return u && u->saves().testProfileSelect(rebirth);
}

bool Tools::shortcutDiscover(i32 shortcutId) {
    GameManager* gm = GameManager::instance();
    if (!gm) return false;
    gm->shortcutDiscover(shortcutId);  // 0x101B38D0
    return true;
}

}  // namespace Rabbids::Inspection
