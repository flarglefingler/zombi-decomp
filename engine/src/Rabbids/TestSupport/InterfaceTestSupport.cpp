// Tools only, not in the original DLL: the fixtures of the inventory (a whole layout, one item), the DRC level, the
// weather's state and the material animation channels (the zombie's decay channel, the arms' or the weapon's).
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)
// Test fixtures: they set state for the check scripts.

#include "Rabbids/Inspection/Tools.h"

#include "Abi/Inspection.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Weapons/AimingHelper.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids::Inspection {

namespace {

// How many items of an InventoryStateInfo the fixture takes (the ABI table's size, Abi/Inspection.h).
constexpr i32 kInventoryItemsTaken = 30;

// The material animation's parameters and regions the channel fixtures use (docs/gameplay/gore.md).
constexpr i32 kMatAnimClockParam = 0x1C;          // a level's clock (set to 0 when its layer starts)
constexpr i64 kMatAnimLevelOnParam = 0x10000001;  // a level on or off (MATANIM_SetInt)
constexpr u32 kZombieChannelRegions = 0x7F;       // every body part's region: the decay's start (0x10265D90)
constexpr u32 kArmsChannelRegions = 4;            // the arms' region: the close headshot's (0x100DC660)

}  // namespace

void Tools::inventoryStateSet(const InventoryStateInfo* state) {
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return;
    if (!state) {
        playerManager->inventoryStateSet(nullptr);
        return;
    }

    InventoryLayout layout;
    layout.nbSlot = state->nbSlot;
    layout.nbHolster = state->nbHolster;
    layout.hotkeys = state->hotkeys;
    for (i32 i = 0; i < state->itemCount && i < kInventoryItemsTaken; i++)
        layout.items.push_back({state->items[i].type, state->items[i].count, state->items[i].countMax});
    layout.currentItem = state->currentItem;
    playerManager->inventoryStateSet(&layout);
}

bool Tools::inventoryItemGive(i32 type, i32 count, i32 countMax) {
    // Exec_InventoryAddItem's body (0x10020C60; the save's 0x101BB530 first: [I] not mirrored)
    PlayerManager* playerManager = PlayerManager::instance();
    PlayableActor* actor = playerManager ? playerManager->actor() : nullptr;
    Inventory* inventory = actor ? actor->inventory() : nullptr;

    if (!inventory || !inventory->fits(type, count)) return false;  // 0x1024A290
    inventory->add(type, count, countMax, true);  // 0x1024A1C0
    return true;
}

bool Tools::drcLevelSet(i32 level) {
    PlayerManager* playerManager = PlayerManager::instance();
    Player* player = playerManager ? playerManager->slot(0) : nullptr;
    if (!player) return false;
    player->drcLevelSet(level);  // 0x1019A820

    return true;
}

bool Tools::weatherSet(i32 target) {
    WeatherManager* weather = WeatherManager::instance();
    if (!weather || target < 0 || target > 2) return false;
    weather->stateSet(target);
    return true;
}

i32 Tools::matAnimChannelSet(i32 target, i32 channel, bool on) {
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || !playerManager->actor() || !playerManager->puppet()) return -1;
    matAnimPuppet_ = nullptr;
    matAnimLevels_.clear();
    matAnimChannel_ = channel;
    if (target == 0 || target == 2) {
        // Through the puppet's Shape_Manager's channel calls, as the gamecode makes them: the zombie's
        // as its decay's start does (0x10265D90: 0x102742D0(channel, 1, 0x7F), then 0x102742F0(channel,
        // 0x1C, 0)), the arms' as the player's close headshot does (0x100DC660: 0x1027B550(0xE, 1, 4),
        // then 0x1027B490(0xE, 0x1C, 0))
        Puppet* body = target == 0 ? const_cast<Puppet*>(nearestZombie()) : playerManager->puppet();
        const Shape_Manager* shapeManager = body ? instanceOf<Shape_Manager>(body->object) : nullptr;
        if (!shapeManager) return -1;
        const u32 regions = target == 0 ? kZombieChannelRegions : kArmsChannelRegions;
        body->channelSet(channel, on, regions);
        if (on) body->channelFloatSet(channel, kMatAnimClockParam, 0.0f);
        matAnimPuppet_ = body;

        return shapeManager->channelEntries(channel, regions);
    }

    // The weapon in use's weapon puppet (vt+0x1D4, its +0xBC's vt+0x94(0), its object +0x1C), as
    // 0x100DC660 reaches it: 0x1005C470 with its calls, the level on (SetInt 0x10000001) and its clock
    // at 0 (SetFloat 0x1C); off, the switch alone (0x10010E20's). The levels matched are kept for the
    // reads.
    const Weapon_Entity* weapon = playerManager->actor()->weaponInUse();
    const Weapon_Puppet* weaponPuppet = weapon ? weapon->weaponPuppet(0) : nullptr;
    if (!weaponPuppet) return -1;
    OBJ* weaponObject = weaponPuppet->object;
    std::vector<MatAnimCall> calls{matAnimSetIntCall(kMatAnimLevelOnParam, on ? 1 : 0)};
    if (on) calls.push_back(matAnimSetFloatCall(kMatAnimClockParam, 0.0f));
    calls.push_back(
        [this, weaponObject](i64 inst, i64 level) { matAnimLevels_.push_back({weaponObject, inst, level}); });

    return matAnimGroupApply(weaponObject, 0, channel, calls, false);
}

}  // namespace Rabbids::Inspection
