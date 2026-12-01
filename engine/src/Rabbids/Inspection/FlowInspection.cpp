// Tools only, not in the original DLL: what the tools read of the game flow: the player zombie's gamer tag, the flow's
// current state, whether the developer menu is active and the text it drew last frame, the developer menus' rows, the save's difficulty and the
// flow's logged events.
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)

#include "Rabbids/Inspection/Tools.h"

#include <cstdio>

#include "Abi/Inspection.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Bunnies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/GamePad/APPDigicode.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Rabbids/UserInterface/Menus/DeveloperRows.h"

namespace Rabbids::Inspection {

bool Tools::gamerTagGet(char* text, i32 size) {
    for (const PlayerZombieSpawner* spawner : PlayerZombieSpawner::allInstances()) {
        const BunnyActor* zombie = spawner->zombie();
        if (!zombie || !zombie->playerZombie()) continue;
        const HudElement* tag = zombie->gamerTag();
        const Hud* hud = gameHud();
        std::snprintf(text, size_t(size), "id %d name \"%s\" score %d made %d shown %d at %.2f,%.2f listed %zu",
                      zombie->gamerTagId(), zombie->gamerTagName().c_str(), zombie->gamerTagScore(), tag ? 1 : 0,
                      tag && (tag->flags() & HudElement::kFlagVisible) ? 1 : 0, tag ? double(tag->x()) : -1.0,
                      tag ? double(tag->y()) : -1.0, hud ? hud->gamerTagCount() : size_t(0));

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

i32 Tools::debugTextGet(DebugTextLineReport* out, i32 maxCount) {
    const std::vector<DebugTextLine>& lines = DebugText::lastFrame();
    i32 count = 0;
    for (const DebugTextLine& line : lines) {
        if (count >= maxCount) break;
        DebugTextLineReport& report = out[count];
        report.x = line.x;
        report.y = line.y;
        report.argb = line.argb;
        std::snprintf(report.text, sizeof(report.text), "%s", line.text.c_str());
        ++count;
    }

    return count;
}

i32 Tools::developerRowsGet(DeveloperRowReport* out, i32 maxCount) {
    i32 count = 0;
    for (const DeveloperRow& row : developerRows()) {
        if (count >= maxCount) break;
        DeveloperRowReport& report = out[count];
        std::snprintf(report.group, sizeof(report.group), "%s", row.group.c_str());
        std::snprintf(report.word, sizeof(report.word), "%s", row.word.c_str());
        std::snprintf(report.label, sizeof(report.label), "%s", row.label.c_str());
        std::snprintf(report.value, sizeof(report.value), "%s", row.value.c_str());
        ++count;
    }

    return count;
}

bool Tools::saveDifficultyGet(bool* easy, bool* survivor) {
    Universe* universe = Universe::instance();
    if (!universe) return false;
    *easy = universe->saves().casual();
    *survivor = universe->saves().survivorMode();

    return true;
}

i32 Tools::flowEventsGet(FlowEvent* out, i32 maxCount) {
    i32 count = 0;
    for (const FlowEvent& flowEvent : flowLogTake()) {
        if (count >= maxCount) break;
        out[count++] = flowEvent;
    }

    return count;
}

}  // namespace Rabbids::Inspection
