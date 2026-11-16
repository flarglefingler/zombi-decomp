// Tools only, not in the original DLL: what the tools read of the weather, the gore events and the material animation channels
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Hazards/mine_trap.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/AimingHelp/aiming_help_manager.h"
#include "Rabbids/Weapons/AimingHelp/AimingHelper.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/Shape_Manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/Gameplay/Props/workbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Effects/gore_log.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Effects/MatAnimGroup.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids::Inspection {

WeatherInfo Tools::weatherGet() {
    WeatherInfo out;
    if (const WeatherManager* w = WeatherManager::instance()) {
        out.present = true;
        out.covered = w->covered();
        out.target = w->state();
        out.value = w->value();
        out.outsideObjects = w->listCount(5);
        out.insideObjects = w->listCount(6);
        out.cone = w->coneValue();
        out.inside = w->insideValue();
        out.cameraRainSerial = w->cameraRainSerial();
        out.cameraRainRendered = w->cameraRainRendered();
        out.cameraRainActiveLayers = w->cameraRainActiveLayers();
        out.cameraRainGroups = w->cameraRainGroups();
        out.onLensEmitterMask = w->onLensEmitterMask();
        out.coneLightAlpha = w->coneLightAlpha();
        out.coneHeavyAlpha = w->coneHeavyAlpha();
        out.drcGate = w->drcGate();
        out.drcRendered = w->drcRainRendered();
        out.drcActiveLayers = w->drcRainActiveLayers();
        out.drcScale = w->drcRainScale();
        const PlayerManager* pm = PlayerManager::instance();
        const Player* p0 = pm ? pm->player(0) : nullptr;
        if (const auto* third =
                p0 && p0->actor ? dynamic_cast<const HumanPuppetThird*>(p0->actor->puppet()) : nullptr) {
            out.thirdFxRunning = 0;
            for (i32 i = 0; i < 3; i++) {
                if (third->fxItemRunning(i)) out.thirdFxRunning |= 1 << i;
                out.thirdFxKept[i] = i32(third->fxItemEffects(i));
            }
        }
    }

    return out;
}

i32 Tools::goreEventsGet(GoreEvent* out, i32 max) {
    i32 n = 0;
    for (const GoreEvent& e : goreLogTake()) {
        if (n >= max) break;
        out[n++] = e;
    }

    return n;
}

bool Tools::matAnimChannelGet(f32 out[3]) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (matAnimPuppet_) {
        // 0x10274290 -> 0x1027AB70: the channel's first entry whose object renders and whose level is on
        const Shape_Manager* sm = instanceOf<Shape_Manager>(matAnimPuppet_->object);
        if (!sm || !sm->channelOn(matAnimChannel_)) return false;
        out[0] = matAnimPuppet_->channelFloatGet(matAnimChannel_, 0x1C);
        out[1] = matAnimPuppet_->channelFloatGet(matAnimChannel_, 0x1D);
        out[2] = matAnimPuppet_->channelFloatGet(matAnimChannel_, 0x1E);

        return true;
    }

    // As 0x1027AB70 reads one: the first level that's on (MATANIM_GetInt 0x10000001) of an object
    // that renders (OBJ_IsRender)
    for (const MatAnimLevel& l : matAnimLevels_) {
        if (!ai.OBJ_IsRender(l.object) || ai.MATANIM_GetInt(l.inst, l.level, 0x10000001) != 1) continue;
        out[0] = ai.MATANIM_GetFloat(l.inst, l.level, 0x1C);
        out[1] = ai.MATANIM_GetFloat(l.inst, l.level, 0x1D);
        out[2] = ai.MATANIM_GetFloat(l.inst, l.level, 0x1E);

        return true;
    }

    return false;
}

}  // namespace Rabbids::Inspection
