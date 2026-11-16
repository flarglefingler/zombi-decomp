// sharedLib::TriggerExec's inventory and Prepper pad methods (docs/gameplay/inventory.md 13): an
// item given to a player's inventory, the Prepper pad's level set. Each first asks the save manager
// (0x101BB530, [I] not mirrored), whose answer none reads.

#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 inventoryAddItem(ai::Model*, const reflx::MethodParams* p) {
    // 0x10020C60 {m_PlayerId +0, m_ItemType +4, m_Count +8} (0x88F6759F): the player's actor
    // (0x102DB320: an active slot's +0x44) with an inventory (+0xDB0), when the count fits
    // (0x1024A290), the item added (0x1024A1C0 with the template's count and the stack's maximum);
    // 1 whatever
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 player = v->i32Field("m_PlayerId").value_or(0);
    const i32 type = v->i32Field("m_ItemType").value_or(0);
    const i32 count = v->i32Field("m_Count").value_or(0);
    PlayerManager* pm = PlayerManager::instance();
    Player* gp = pm && 0 <= player && player < 4 ? pm->slot(player) : nullptr;
    Inventory* inv = gp && gp->actor ? gp->actor->inventory() : nullptr;

    if (inv && inv->fits(type, count)) inv->add(type, count, -1, true);
    return 1;
}

i32 inventoryRemoveItem(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001B8B0 -> 0x10020DD0. Same parameter struct as add; m_Count
    // is read into the block but never consumed. The two itemRemove calls
    // are intentional: the second is inside Inventory::remove (0x1024A710).
    const auto stock = methodStock(p);
    const reflx::View* values = methodParams(p);
    if (stock.empty() && !values) return 0;
    const i32 player = !stock.empty() ? i32(stockWord(stock, 0)) : values->i32Field("m_PlayerId").value_or(0);
    const i32 type = !stock.empty() ? i32(stockWord(stock, 4)) : values->i32Field("m_ItemType").value_or(0);
    PlayerManager* players = PlayerManager::instance();
    Player* gamePlayer = players && player >= 0 && player < 4 ? players->slot(player) : nullptr;

    if (!gamePlayer || !gamePlayer->actor) return 1;

    DRCManager* drc = DRCManager::instance();
    if (AppInventory* inventory = drc ? drc->inventory() : nullptr) inventory->itemRemove(type);
    if (Inventory* inventory = gamePlayer->actor->inventory()) inventory->remove(type, inventory->indexOf(type));
    return 1;
}

i32 drcUpgrade(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001E300 {m_level}: game player 0's Prepper pad level (0x1019A820); 1
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 level = v->i32Field("m_level").value_or(0);
    PlayerManager* pm = PlayerManager::instance();
    if (Player* gp = pm ? pm->slot(0) : nullptr) gp->drcLevelSet(level);

    return 1;
}

i32 forceItemHasBeenSeen(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001FDC0 {m_Item} (0x0D9A3632): game player 0 (0x102DBCF0, the players list's +0x10C8) sees
    // the item without the notice (0x10199D90(item, 0)); 1, 0 without the player. (The save manager's
    // 0x101BB530 is read first, its result unused)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    PlayerManager* pm = PlayerManager::instance();
    Player* gp = pm ? pm->slot(0) : nullptr;
    if (!gp) return 0;
    gp->itemSeen(v->i32Field("m_Item").value_or(0), false);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib
