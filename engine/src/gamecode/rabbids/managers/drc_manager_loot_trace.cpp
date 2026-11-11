// rabbids::DRCManager: ZD_LOOT_TRACE's line of its state (docs/gameplay/loot.md 9). A diagnostic of
// ours: it reads, it changes nothing.
#include "rabbids/drc/app_inventory.h"
#include "rabbids/gpe/loot/loot_trace.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void DRCManager::zd_LootTrace(const char* why) const {
    if (!loot_trace::on()) return;
    const AppInventory* inv = inventory();
    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    loot_trace::line("drc %s: ready %d current %d asked %d open %d close %d | inventory entry %d on %d looting %d "
                     "ref %d naked %d | pause %d usable %d canDo43 %d level %d may-open %d may-pause %d",
                     why, ready_ ? 1 : 0, current_, asked_, open_ ? 1 : 0, close_ ? 1 : 0,
                     entries_[kInventory].present ? 1 : 0, inv && inv->on() ? 1 : 0, inv && inv->looting() ? 1 : 0,
                     inv && inv->lootRefSet() ? 1 : 0, inv && inv->naked() ? 1 : 0,
                     int(g_AIFunctionTable->WOR_PauseIsActive(0, 0)), appsUsable() ? 1 : 0,
                     actor && actor->canDo(0x43, false) ? 1 : 0, player_ ? player_->drcLevel : -1,
                     groupOneMayOpen() ? 1 : 0, pauseMayCome() ? 1 : 0);
}

}  // namespace rabbids
