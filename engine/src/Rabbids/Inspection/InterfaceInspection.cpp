// Tools only, not in the original DLL: what the tools read of the gamepad's applications: the DRC, the workbench, the macro map, the CCTV and the inventory
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of).

#include "Rabbids/Inspection/Tools.h"

#include <algorithm>
#include <array>
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/MountedWeapon/MountedWeapon.h"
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
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/Cctv/APP_CCTV.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/Inventory/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/CharactersCyclingManager.h"
#include "Rabbids/Managers/EnemyManager.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Managers/WeatherManager.h"
#include "Rabbids/Managers/RessourcesManager.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/PlayerZombieSpawner.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/Gameplay/Props/workbench.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/PickableObject.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids::Inspection {

DrcInfo Tools::drcGet() {
    DrcInfo out;
    const DRCManager* d = DRCManager::instance();
    if (!d) return out;
    out.present = true;
    out.ready = d->ready();
    out.current = d->current();
    out.backpack = d->hasBackpack();
    out.prepperPad = d->hasPrepperPad();
    out.events = d->events();
    for (i32 i = 0; i < 5; i++) out.tutorials[i] = d->tutorialState(i);
    if (auto* app = dynamic_cast<const AppDoorPicking*>(d->applicationAt(17)); app && app->on()) {
        out.pickingPin = i32(app->pin());
        out.pickingGoal = app->goal();
        out.pickingAngle = app->angle();
        out.pickingTolerance = app->tolerance();
        out.pickingBlend = app->blend();
    }

    if (auto* app = dynamic_cast<const APPDigicode*>(d->applicationAt(29)); app && app->on()) {
        out.keypadDigits = app->digits();
        out.keypadAccepted = app->accepted();
    }

    PlayerManager* m = PlayerManager::instance();
    if (const Player* p = m ? m->slot(0) : nullptr) {
        out.level = p->drcLevel;
        out.display = p->drcDisplay;
    }

    if (m) out.actionSet = m->actionSet();
    if (m) out.mouseHeld = m->mouseHeld();
    if (m) {
        out.touchFlags = m->touchFlags();
        out.touchDown = m->touching();
        out.pointerShown = m->pointerShown();
        out.zonesUsed = m->zonesUsed();
        out.touchX = m->touchPosition().x;
        out.touchY = m->touchPosition().y;
    }

    if (const AppInventory* inv = d->inventory()) {
        out.selection = inv->selection();
        out.dragged = inv->dragged();
        out.draggedLoot = inv->draggedLoot();
        out.trashShown = inv->trashShown();
        for (i32 i = 0; i < 4; i++) out.hotkeys[i] = inv->hotkey(i);
    }

    const PlayableActor* a = m ? m->actor() : nullptr;
    out.searching = a && a->isRunning(0x43);
    if (const APPQuestItems* q = d->questItems())
        for (i32 i = 0; i < APPQuestItems::kEntries; i++) out.quest[i] = {q->entry(i).type, q->entry(i).count};

    return out;
}

WorkbenchInfo Tools::workbenchGet(u32 benchKey) {
    WorkbenchInfo out;
    OBJ* object = benchKey && g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(benchKey) : nullptr;
    if (const GPE_Workbench* bench = object ? instanceOf<GPE_Workbench>(object) : nullptr) {
        out.bench = true;
        out.benchOn = bench->on();
        out.benchEnded = bench->ended();
        out.prompt = bench->callback().offered();
    }

    const DRCManager* d = DRCManager::instance();
    if (const auto* app =
            d ? dynamic_cast<const APPWorkbench*>(d->applicationAt(DRCManager::kWorkbenchApplication)) : nullptr) {
        out.present = true;
        out.on = app->on();
        out.closeAsked = app->closeAsked();
        out.popup = app->popupShown();
        out.current = app->current();
        out.kitSelected = app->kitSelected();
        out.popupChoice = app->popupChoice();
        out.carousel = app->selectedCarouselIndex();
        for (const APPWorkbench::WeaponLine& w : app->weapons()) {
            if (out.weapons >= 13) break;
            out.weapon[out.weapons].type = w.type;
            for (int i = 0; i < 4; i++) out.weapon[out.weapons].states[i] = w.states[size_t(i)];
            out.weapons++;
        }

        for (const APPWorkbench::KitLine& k : app->kits()) {
            if (out.kits >= 4) break;
            out.kit[out.kits++] = {k.index, k.icon, k.count, k.type, k.available};
        }
    }

    const PlayerManager* pm = PlayerManager::instance();
    const PlayableActor* actor = pm ? pm->actor() : nullptr;
    if (const Weapon_Entity* w = actor ? actor->weaponInHand() : nullptr) {
        out.handType = w->weaponType();
        for (u32 i = 0; i < WeaponPerkForUpdagrade::kPerks; i++)
            if (w->perks().perks[i].onWeapon) out.handPerks |= 1u << i;
        out.handDamage = w->damage();
        out.handTimer = w->shootAnimTimerBeforeSkip();
        out.handAngleIdle = w->openingAngleIdle();
        out.handAngleMove = w->openingAngleMove();
        out.handCapacity = w->clipCapacityNow();
        out.handClip = w->clip();
    }

    return out;
}

MacroMapInfo Tools::macroMapGet() {
    MacroMapInfo out;
    DRCManager* d = DRCManager::instance();
    const APPMacroMap* m = d ? d->macroMap() : nullptr;

    if (!m) return out;
    out.present = true;
    out.travel = m->travel();
    out.quickView = m->quickView();
    out.travelling = m->travelling();
    out.popup = m->popupShown();
    out.popupChoice = m->popupChoice();
    out.currentPlace = m->currentPlace();
    out.selection = m->selection();
    out.destination = m->destination();
    out.scrollX = m->scroll().x;
    out.scrollY = m->scroll().y;
    out.shelter = m->shelter();
    for (i32 i = 0; i < APPMacroMap::kLevels; i++) {
        if (m->visited(i)) out.visited |= 1u << i;
        if (m->sewer(i)) out.sewers |= 1u << i;
        if (m->shelterFlag(i)) out.shelters |= 1u << i;
    }

    return out;
}

CctvInfo Tools::cctvGet() {
    CctvInfo out;
    const DRCManager* d = DRCManager::instance();
    const auto* app = d ? dynamic_cast<const APP_CCTV*>(d->applicationAt(27)) : nullptr;

    if (!app) return out;
    out.present = true;
    out.on = app->on();
    out.lettersUnlocked = app->lettersUnlocked();
    out.category = app->category();
    out.ward = app->ward();
    out.row = app->row();
    out.popup = app->popup();
    app->pictoFrames(out.pictoFrames);

    return out;
}

InventoryInfo Tools::inventoryGet() {
    InventoryInfo out;
    const PlayerManager* m = PlayerManager::instance();
    const PlayableActor* a = m ? m->actor() : nullptr;
    const Inventory* inv = a ? a->inventory() : nullptr;
    const AppInventory* app = inv ? inv->application() : nullptr;

    if (!app) return out;
    out.present = true;
    out.nbSlot = app->slotCount();
    out.equipped = app->equipped();
    out.currentType = app->currentType();
    out.currentSlot = app->currentSlot();
    out.emptySlots = app->emptySlots();
    out.naked = app->naked();
    const DRCManager* d = DRCManager::instance();
    out.backpack = d && d->hasBackpack();
    for (i32 i = 0; i < AppInventory::kSlots; i++) {
        const AppInventory::Slot& sl = app->slot(i);
        out.slots[i] = {sl.type, sl.count, sl.countMax};
    }

    out.itemCount = inv->itemCount() < 64 ? inv->itemCount() : 64;
    for (i32 i = 0; i < out.itemCount; i++) out.items[i] = {inv->itemType(i), inv->itemObject(i)};
    return out;
}

}  // namespace Rabbids::Inspection
