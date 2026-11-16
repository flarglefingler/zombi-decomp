// Tools only, not in the original DLL: what the tools read of the doors
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/UserInterface/GamePad/DoorPicking/AppDoorPicking.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/Gameplay/Props/workbench.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/StringStruct.h"

namespace Rabbids::Inspection {

i32 Tools::doorsGet(DoorState* out, i32 max) {
    const PlayerManager* m = PlayerManager::instance();
    if (!m) return 0;
    i32 n = 0;

    for (const Door* d : m->doors()) {
        if (n >= max) break;
        DoorState& s = out[n++];
        s.object = d->object;
        s.state = d->state();
        s.flags = d->flags();
        s.angle = d->openAngle();
        s.progress = d->progress();
        s.direction = d->direction();
        s.enabled = d->callback().enabled();
        s.locks = i32(d->locks().size());
        s.lockedMask = d->lockedMask();
        for (const DoorBlocker& lock : d->locks())
            if (lock.type() == 9) s.keypadCode = lock.digicodeUnlockNumber();
        for (size_t i = 0; i < d->locks().size() && i < 4; i++) {
            const DoorBlocker& lock = d->locks()[i];
            DoorState::Lock& l = s.lockInfo[i];
            l.type = lock.type();
            l.active = lock.active();
            l.on = lock.on();
            l.offered = lock.offered();
            l.enabled = lock.callback().enabled();
            std::snprintf(l.text, sizeof(l.text), "%s", lock.callback().text().text().c_str());
            std::snprintf(l.failText, sizeof(l.failText), "%s", lock.failText().text().c_str());
        }

        s.fieldBind[0] = d->fieldBind(0);
        s.fieldBind[1] = d->fieldBind(1);
        s.unstickRuns = d->unstickReport().runs;
        s.unstickFound = d->unstickReport().found;
        s.unstickPlaced = d->unstickReport().placed;
    }

    return n;
}

}  // namespace Rabbids::Inspection
