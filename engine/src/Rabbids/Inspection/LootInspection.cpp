// Tools only, not in the original DLL: what the tools read of the loot containers (their callbacks and their
// contents), the pickups, the resources manager (the weapons and items dealt, the areas scanned) and the commodes
// (the door locks of type 5).
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)

#include "Rabbids/Inspection/Tools.h"

#include "Abi/Inspection.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Hazards/C4_Wall.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"

namespace Rabbids::Inspection {

namespace {

// How many entries of a loot container the ABI's tables hold (LootState::items, the inventory application's entries).
constexpr i32 kLootEntriesListed = 8;

// The lock type of a commode (m_LockType 5, docs/gpe/doors.md 11.1): a shelf pushed in front of the door.
constexpr i32 kCommodeLockType = 5;

}  // namespace

i32 Tools::lootCallbacksGet(LootCallbackState* out, i32 maxCount) {
    i32 count = 0;
    for (const AI_InteractiveObjectCallback* callback : AI_InteractiveObjectCallback::allInstances()) {
        if (count >= maxCount) break;
        LootCallbackState& callbackState = out[count++];
        callbackState.object = callback->object;
        callbackState.enterSaved = callback->enterCallback().savedAction();
        callbackState.exitSaved = callback->exitCallback().savedAction();
        callbackState.enterPoint = callback->enterCallback().globalPosition();
        callbackState.exitPoint = callback->exitCallback().globalPosition();
    }

    return count;
}

i32 Tools::lootsGet(LootState* out, i32 maxCount, bool* looting, i32* lootCount, i32 (*entries)[3]) {
    const DRCManager* drcManager = DRCManager::instance();
    const AppInventory* inventoryApp = drcManager ? drcManager->inventory() : nullptr;
    const AI_InteractiveObjectCallback* looted =
        inventoryApp && inventoryApp->looting() ? inventoryApp->lootContainer() : nullptr;

    if (looting) *looting = inventoryApp && inventoryApp->looting();
    if (lootCount) *lootCount = inventoryApp ? inventoryApp->lootCount() : 0;
    if (entries)
        for (i32 entryIndex = 0; entryIndex < kLootEntriesListed; entryIndex++) {
            const AppInventory::Slot slot = inventoryApp ? inventoryApp->lootEntry(entryIndex) : AppInventory::Slot{};
            entries[entryIndex][0] = slot.type;
            entries[entryIndex][1] = slot.count;
            entries[entryIndex][2] = slot.countMax;
        }

    i32 count = 0;
    for (const AI_InteractiveObjectCallback* callback : AI_InteractiveObjectCallback::allInstances()) {
        if (count >= maxCount) break;
        LootState& lootState = out[count++];
        lootState.object = callback->object;
        lootState.type = callback->lootType();
        lootState.applied = callback->modifier && g_AIFunctionTable->MDF_IsApply &&
                            g_AIFunctionTable->MDF_IsApply(callback->modifier) != 0;
        lootState.enterOn = callback->enterCallback().enabled();
        lootState.enterUse = callback->enterCallback().inUse();
        lootState.exitOn = callback->exitCallback().enabled();
        lootState.exitUse = callback->exitCallback().inUse();
        lootState.parts = callback->partsState();
        lootState.open = callback->open();
        lootState.looted = callback == looted;
        lootState.count = callback->entryCount();
        lootState.dialogs = callback->dialogCount();
        lootState.dialogIndex = callback->dialogIndex();
        lootState.noMoreDialog = callback->noMoreDialog();
        for (i32 entryIndex = 0; entryIndex < kLootEntriesListed && entryIndex < lootState.count; entryIndex++) {
            lootState.items[entryIndex][0] = callback->item(entryIndex).type;
            lootState.items[entryIndex][1] = callback->item(entryIndex).count;
        }
    }

    return count;
}

i32 Tools::ressourcesGet(RessourceState* out, i32 maxCount, i32* areas, i32 maxAreas, i32* scanned, bool* dealt,
                         i32* place) {
    const RessourcesManager* resources = RessourcesManager::instance();
    *scanned = 0;
    *dealt = false;
    *place = -1;
    if (!resources) return -1;
    *dealt = resources->dealt();
    if (const DRCManager* drcManager = DRCManager::instance())
        if (const auto* macroMap = dynamic_cast<const APPMacroMap*>(drcManager->applicationAt(DRCManager::kMacroMap)))
            *place = macroMap->currentPlace();
    i32 count = 0;
    for (const RessourcesManager::Weapon& weapon : resources->weapons())
        if (count < maxCount) out[count++] = {true, 1, weapon.type, weapon.mapId, weapon.area};
    for (const RessourcesManager::Item& item : resources->items())
        if (count < maxCount) out[count++] = {false, item.qty, item.type, item.mapId, item.area};
    for (const i32 area : resources->scannedCapture())
        if (*scanned < maxAreas) areas[(*scanned)++] = area;

    return count;
}

i32 Tools::pickupsGet(PickupState* out, i32 maxCount) {
    i32 count = 0;
    for (const PickableObject* pickup : PickableObject::allInstances()) {
        if (count >= maxCount) break;
        PickupState& pickupState = out[count++];
        pickupState.object = pickup->object;
        pickupState.type = pickup->inventoryType();
        pickupState.count = pickup->capacityCount();
        pickupState.countMax = pickup->capacityMax();
        pickupState.picked = pickup->picked();
        pickupState.applied =
            pickup->modifier && g_AIFunctionTable->MDF_IsApply && g_AIFunctionTable->MDF_IsApply(pickup->modifier) != 0;
        pickupState.copy = pickup->object && g_AIFunctionTable->OBJ_IsDuplicated(pickup->object) != 0;
    }

    return count;
}

i32 Tools::commodesGet(CommodeState* out, i32 maxCount) {
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return 0;
    i32 count = 0;
    for (const Door* door : playerManager->doors())
        for (const DoorBlocker& lock : door->locks()) {
            if (lock.type() != kCommodeLockType || count >= maxCount) continue;
            CommodeState& commodeState = out[count++];
            commodeState.door = door->object;
            commodeState.commode = lock.blocker();
            commodeState.on = lock.on();
            commodeState.active = lock.active();
            commodeState.offered = lock.offered();
            commodeState.enabled = lock.callback().enabled();
            commodeState.inUse = lock.callback().inUse();
        }

    return count;
}

}  // namespace Rabbids::Inspection
