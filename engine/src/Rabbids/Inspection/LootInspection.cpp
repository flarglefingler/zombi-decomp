// Tools only, not in the original DLL: what the tools read of the loot containers, the pickups, the resources manager and the commodes
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "Abi/Inspection.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Weapons/aiming_help_manager.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Zombies/interest_manager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Zombies/Spawning/PlayerZombieSpawner.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/Gameplay/Interactive/workbench.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Effects/MatAnimGroup.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Rabbids/Library/Interfaces.h"

namespace Rabbids::Inspection {

i32 Tools::lootCallbacksGet(LootCallbackState* out, i32 max) {
    i32 n = 0;
    for (const AI_InteractiveObjectCallback* c : AI_InteractiveObjectCallback::allInstances()) {
        if (n >= max) break;
        LootCallbackState& s = out[n++];
        s.object = c->object;
        s.enterSaved = c->enterCallback().savedAction();
        s.exitSaved = c->exitCallback().savedAction();
        s.enterPoint = c->enterCallback().globalPosition();
        s.exitPoint = c->exitCallback().globalPosition();
    }

    return n;
}

i32 Tools::lootsGet(LootState* out, i32 max, bool* looting, i32* lootCount, i32 (*entries)[3]) {
    const DRCManager* drc = DRCManager::instance();
    const AppInventory* app = drc ? drc->inventory() : nullptr;
    const AI_InteractiveObjectCallback* looted = app && app->looting() ? app->lootContainer() : nullptr;

    if (looting) *looting = app && app->looting();
    if (lootCount) *lootCount = app ? app->lootCount() : 0;
    if (entries)
        for (i32 i = 0; i < 8; i++) {
            const AppInventory::Slot s = app ? app->lootEntry(i) : AppInventory::Slot{};
            entries[i][0] = s.type;
            entries[i][1] = s.count;
            entries[i][2] = s.countMax;
        }

    i32 n = 0;
    for (const AI_InteractiveObjectCallback* c : AI_InteractiveObjectCallback::allInstances()) {
        if (n >= max) break;
        LootState& s = out[n++];
        s.object = c->object;
        s.type = c->lootType();
        s.applied = c->modifier && g_AIFunctionTable->MDF_IsApply && g_AIFunctionTable->MDF_IsApply(c->modifier) != 0;
        s.enterOn = c->enterCallback().enabled();
        s.enterUse = c->enterCallback().inUse();
        s.exitOn = c->exitCallback().enabled();
        s.exitUse = c->exitCallback().inUse();
        s.parts = c->partsState();
        s.open = c->open();
        s.looted = c == looted;
        s.count = c->entryCount();
        s.dialogs = c->dialogCount();
        s.dialogIndex = c->dialogIndex();
        s.noMoreDialog = c->noMoreDialog();
        for (i32 i = 0; i < 8 && i < s.count; i++) {
            s.items[i][0] = c->item(i).type;
            s.items[i][1] = c->item(i).count;
        }
    }

    return n;
}

i32 Tools::ressourcesGet(RessourceState* out, i32 max, i32* areas, i32 maxAreas, i32* scanned, bool* dealt,
                         i32* place) {
    const RessourcesManager* m = RessourcesManager::instance();
    *scanned = 0;
    *dealt = false;
    *place = -1;
    if (!m) return -1;
    *dealt = m->dealt();
    if (const DRCManager* drc = DRCManager::instance())
        if (const auto* mm = dynamic_cast<const APPMacroMap*>(drc->applicationAt(24))) *place = mm->currentPlace();
    i32 n = 0;
    for (const RessourcesManager::Weapon& w : m->weapons())
        if (n < max) out[n++] = {true, 1, w.type, w.mapId, w.area};
    for (const RessourcesManager::Item& i : m->items())
        if (n < max) out[n++] = {false, i.qty, i.type, i.mapId, i.area};
    for (const i32 a : m->scannedCapture())
        if (*scanned < maxAreas) areas[(*scanned)++] = a;

    return n;
}

i32 Tools::pickupsGet(PickupState* out, i32 max) {
    i32 n = 0;
    for (const PickableObject* p : PickableObject::allInstances()) {
        if (n >= max) break;
        PickupState& s = out[n++];
        s.object = p->object;
        s.type = p->inventoryType();
        s.count = p->capacityCount();
        s.countMax = p->capacityMax();
        s.picked = p->picked();
        s.applied = p->modifier && g_AIFunctionTable->MDF_IsApply && g_AIFunctionTable->MDF_IsApply(p->modifier) != 0;
        s.copy = p->object && g_AIFunctionTable->OBJ_IsDuplicated(p->object) != 0;
    }

    return n;
}

i32 Tools::commodesGet(CommodeState* out, i32 max) {
    const PlayerManager* m = PlayerManager::instance();
    if (!m) return 0;
    i32 n = 0;
    for (const Door* d : m->doors())
        for (const DoorBlocker& l : d->locks()) {
            if (l.type() != 5 || n >= max) continue;
            CommodeState& s = out[n++];
            s.door = d->object;
            s.commode = l.blocker();
            s.on = l.on();
            s.active = l.active();
            s.offered = l.offered();
            s.enabled = l.callback().enabled();
            s.inUse = l.callback().inUse();
        }

    return n;
}

}  // namespace Rabbids::Inspection
