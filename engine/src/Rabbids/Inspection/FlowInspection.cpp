// Tools only, not in the original DLL: what the tools read of the game flow, the developer menus, the save service and the flow's events
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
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
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/enum_skin_set_manager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/PlayerZombieSpawner.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/StringStruct.h"

namespace Rabbids::Inspection {

bool Tools::gamerTagGet(char* text, i32 size) {
    for (const PlayerZombieSpawner* sp : PlayerZombieSpawner::allInstances()) {
        const BunnyActor* a = sp->zombie();
        if (!a || !a->playerZombie()) continue;
        const HudElement* e = a->gamerTag();
        const Hud* hud = gameHud();
        std::snprintf(text, size_t(size), "id %d name \"%s\" score %d made %d shown %d at %.2f,%.2f listed %zu",
                      a->gamerTagId(), a->gamerTagName().c_str(), a->gamerTagScore(), e ? 1 : 0,
                      e && (e->flags() & 1) ? 1 : 0, e ? double(e->x()) : -1.0, e ? double(e->y()) : -1.0,
                      hud ? hud->gamerTagCount() : size_t(0));

        return true;
    }

    return false;
}

i32 Tools::flowStateGet() {
    const GameFlow* flow = GameFlow::instance();
    return flow ? flow->current() : -1;
}

bool Tools::debugMenuActive() {
    const BasicGlobal* global = BasicGlobal::instance();
    return global && const_cast<BasicGlobal*>(global)->menus().active();
}

i32 Tools::debugTextGet(DebugTextLineReport* out, i32 max) {
    const std::vector<DebugTextLine>& lines = DebugText::lastFrame();
    i32 n = 0;
    for (const DebugTextLine& line : lines) {
        if (n >= max) break;
        out[n].x = line.x;
        out[n].y = line.y;
        out[n].argb = line.argb;
        std::snprintf(out[n].text, sizeof(out[n].text), "%s", line.text.c_str());
        ++n;
    }

    return n;
}

bool Tools::saveDifficultyGet(bool* easy, bool* survivor) {
    Universe* u = Universe::instance();
    if (!u) return false;
    *easy = u->saves().casual();
    *survivor = u->saves().survivorMode();

    return true;
}

i32 Tools::flowEventsGet(FlowEvent* out, i32 max) {
    i32 n = 0;
    for (const FlowEvent& e : flowLogTake()) {
        if (n >= max) break;
        out[n++] = e;
    }

    return n;
}

}  // namespace Rabbids::Inspection
