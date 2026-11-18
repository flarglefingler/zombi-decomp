// Tools only, not in the original DLL: what the tools read of the gamepad's applications (the DRC manager's
// applications; docs/gameplay/inventory.md, docs/gameplay/workbench.md, docs/gameplay/minimap.md).
// drcGet: the DRC manager, the lockpick's and the keypad's pads, the touch input, the inventory's selection and the
// quest items. workbenchGet: the workbench object, its application and the weapon in hand. macroMapGet, cctvGet
// and inventoryGet (the player's inventory and its application).
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)

#include "Rabbids/Inspection/Tools.h"

#include "Abi/Inspection.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Interactive/SafeHouseStations.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/APP_CCTV.h"
#include "Rabbids/UserInterface/GamePad/APPDigicode.h"
#include "Rabbids/UserInterface/GamePad/AppDoorPicking.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids::Inspection {

namespace {

// The DRC manager's application types this file asks for by number (DRCManager::Application names the others).
constexpr i32 kDoorPickingApplication = 17;  // the lockpick's pad (AppDoorPicking)
constexpr i32 kDigicodeApplication = 29;     // the keypad's pad (APPDigicode)

// The sizes of the ABI's tables (Abi/Inspection.h) that the loops below fill; what does not fit is left out.
constexpr i32 kHotkeysListed = 4;            // DrcInfo::hotkeys
constexpr i32 kWorkbenchWeaponsListed = 13;  // WorkbenchInfo::weapon
constexpr int kWorkbenchWeaponStates = 4;    // WorkbenchInfo::weapon[].states
constexpr i32 kWorkbenchKitsListed = 4;      // WorkbenchInfo::kit
constexpr i32 kInventoryItemsListed = 64;    // InventoryInfo::items

}  // namespace

DrcInfo Tools::drcGet() {
    DrcInfo out;
    const DRCManager* drcManager = DRCManager::instance();
    if (!drcManager) return out;
    out.present = true;
    out.ready = drcManager->ready();
    out.current = drcManager->current();
    out.backpack = drcManager->hasBackpack();
    out.prepperPad = drcManager->hasPrepperPad();
    out.events = drcManager->events();
    for (i32 slot = 0; slot < DRCManager::kTutorialSlots; slot++) out.tutorials[slot] = drcManager->tutorialState(slot);
    if (auto* pickingApp = dynamic_cast<const AppDoorPicking*>(drcManager->applicationAt(kDoorPickingApplication));
        pickingApp && pickingApp->on()) {
        out.pickingPin = i32(pickingApp->pin());
        out.pickingGoal = pickingApp->goal();
        out.pickingAngle = pickingApp->angle();
        out.pickingTolerance = pickingApp->tolerance();
        out.pickingBlend = pickingApp->blend();
    }

    if (auto* digicodeApp = dynamic_cast<const APPDigicode*>(drcManager->applicationAt(kDigicodeApplication));
        digicodeApp && digicodeApp->on()) {
        out.keypadDigits = digicodeApp->digits();
        out.keypadAccepted = digicodeApp->accepted();
    }

    PlayerManager* playerManager = PlayerManager::instance();
    if (const Player* player = playerManager ? playerManager->slot(0) : nullptr) {
        out.level = player->drcLevel;
        out.display = player->drcDisplay;
    }

    if (playerManager) out.actionSet = playerManager->actionSet();
    if (playerManager) out.mouseHeld = playerManager->mouseHeld();
    if (playerManager) {
        out.touchFlags = playerManager->touchFlags();
        out.touchDown = playerManager->touching();
        out.pointerShown = playerManager->pointerShown();
        out.zonesUsed = playerManager->zonesUsed();
        out.touchX = playerManager->touchPosition().x;
        out.touchY = playerManager->touchPosition().y;
    }

    if (const AppInventory* inventoryApp = drcManager->inventory()) {
        out.selection = inventoryApp->selection();
        out.dragged = inventoryApp->dragged();
        out.draggedLoot = inventoryApp->draggedLoot();
        out.trashShown = inventoryApp->trashShown();
        for (i32 hotkey = 0; hotkey < kHotkeysListed; hotkey++) out.hotkeys[hotkey] = inventoryApp->hotkey(hotkey);
    }

    const PlayableActor* actor = playerManager ? playerManager->actor() : nullptr;
    out.searching = actor && actor->isRunning(kBehaviourBackpack);
    if (const APPQuestItems* questItems = drcManager->questItems())
        for (i32 entry = 0; entry < APPQuestItems::kEntries; entry++)
            out.quest[entry] = {questItems->entry(entry).type, questItems->entry(entry).count};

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

    const DRCManager* drcManager = DRCManager::instance();
    if (const auto* workbenchApp =
            drcManager ? dynamic_cast<const APPWorkbench*>(drcManager->applicationAt(DRCManager::kWorkbenchApplication))
                       : nullptr) {
        out.present = true;
        out.on = workbenchApp->on();
        out.closeAsked = workbenchApp->closeAsked();
        out.popup = workbenchApp->popupShown();
        out.current = workbenchApp->current();
        out.kitSelected = workbenchApp->kitSelected();
        out.popupChoice = workbenchApp->popupChoice();
        out.carousel = workbenchApp->selectedCarouselIndex();
        for (const APPWorkbench::WeaponLine& weaponLine : workbenchApp->weapons()) {
            if (out.weapons >= kWorkbenchWeaponsListed) break;
            out.weapon[out.weapons].type = weaponLine.type;
            for (int state = 0; state < kWorkbenchWeaponStates; state++)
                out.weapon[out.weapons].states[state] = weaponLine.states[size_t(state)];
            out.weapons++;
        }

        for (const APPWorkbench::KitLine& kitLine : workbenchApp->kits()) {
            if (out.kits >= kWorkbenchKitsListed) break;
            out.kit[out.kits++] = {kitLine.index, kitLine.icon, kitLine.count, kitLine.type, kitLine.available};
        }
    }

    const PlayerManager* playerManager = PlayerManager::instance();
    const PlayableActor* actor = playerManager ? playerManager->actor() : nullptr;
    if (const Weapon_Entity* handWeapon = actor ? actor->weaponInHand() : nullptr) {
        out.handType = handWeapon->weaponType();
        for (u32 perk = 0; perk < WeaponPerkForUpdagrade::kPerks; perk++)
            if (handWeapon->perks().perks[perk].onWeapon) out.handPerks |= 1u << perk;
        out.handDamage = handWeapon->damage();
        out.handTimer = handWeapon->shootAnimTimerBeforeSkip();
        out.handAngleIdle = handWeapon->openingAngleIdle();
        out.handAngleMove = handWeapon->openingAngleMove();
        out.handCapacity = handWeapon->clipCapacityNow();
        out.handClip = handWeapon->clip();
    }

    return out;
}

MacroMapInfo Tools::macroMapGet() {
    MacroMapInfo out;
    DRCManager* drcManager = DRCManager::instance();
    const APPMacroMap* macroMap = drcManager ? drcManager->macroMap() : nullptr;

    if (!macroMap) return out;
    out.present = true;
    out.travel = macroMap->travel();
    out.quickView = macroMap->quickView();
    out.travelling = macroMap->travelling();
    out.popup = macroMap->popupShown();
    out.popupChoice = macroMap->popupChoice();
    out.currentPlace = macroMap->currentPlace();
    out.selection = macroMap->selection();
    out.destination = macroMap->destination();
    out.scrollX = macroMap->scroll().x;
    out.scrollY = macroMap->scroll().y;
    out.shelter = macroMap->shelter();
    for (i32 level = 0; level < APPMacroMap::kLevels; level++) {
        if (macroMap->visited(level)) out.visited |= 1u << level;
        if (macroMap->sewer(level)) out.sewers |= 1u << level;
        if (macroMap->shelterFlag(level)) out.shelters |= 1u << level;
    }

    return out;
}

CctvInfo Tools::cctvGet() {
    CctvInfo out;
    const DRCManager* drcManager = DRCManager::instance();
    const auto* cctvApp =
        drcManager ? dynamic_cast<const APP_CCTV*>(drcManager->applicationAt(DRCManager::kCctvApplication)) : nullptr;

    if (!cctvApp) return out;
    out.present = true;
    out.on = cctvApp->on();
    out.lettersUnlocked = cctvApp->lettersUnlocked();
    out.category = cctvApp->category();
    out.ward = cctvApp->ward();
    out.row = cctvApp->row();
    out.popup = cctvApp->popup();
    cctvApp->pictoFrames(out.pictoFrames);

    return out;
}

InventoryInfo Tools::inventoryGet() {
    InventoryInfo out;
    const PlayerManager* playerManager = PlayerManager::instance();
    const PlayableActor* actor = playerManager ? playerManager->actor() : nullptr;
    const Inventory* inventory = actor ? actor->inventory() : nullptr;
    const AppInventory* inventoryApp = inventory ? inventory->application() : nullptr;

    if (!inventoryApp) return out;
    out.present = true;
    out.nbSlot = inventoryApp->slotCount();
    out.equipped = inventoryApp->equipped();
    out.currentType = inventoryApp->currentType();
    out.currentSlot = inventoryApp->currentSlot();
    out.emptySlots = inventoryApp->emptySlots();
    out.naked = inventoryApp->naked();
    const DRCManager* drcManager = DRCManager::instance();
    out.backpack = drcManager && drcManager->hasBackpack();
    for (i32 slotIndex = 0; slotIndex < AppInventory::kSlots; slotIndex++) {
        const AppInventory::Slot& slot = inventoryApp->slot(slotIndex);
        out.slots[slotIndex] = {slot.type, slot.count, slot.countMax};
    }

    out.itemCount = inventory->itemCount() < kInventoryItemsListed ? inventory->itemCount() : kInventoryItemsListed;
    for (i32 itemIndex = 0; itemIndex < out.itemCount; itemIndex++)
        out.items[itemIndex] = {inventory->itemType(itemIndex), inventory->itemObject(itemIndex)};
    return out;
}

}  // namespace Rabbids::Inspection
