// rabbids::DRCManager: ZD_LOOT_TRACE's line of its state (docs/gameplay/loot.md 9). A diagnostic of
// ours: it reads, it changes nothing.
#include <cstdio>

#include "rabbids/class_registration.h"
#include "rabbids/drc/app_inventory.h"
#include "rabbids/entity/actor.h"
#include "rabbids/gpe/loot/loot_trace.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {

// A slot holder (the player's puncher or grabber, +0xE54 / +0xE50) as "-" or "<key>/<serial> alive 0|1"
void holderText(zd_OBJ* holder, char* out, size_t size) {
    if (!holder) {
        std::snprintf(out, size, "-");
        return;
    }

    const Actor* actor = instanceOf<Actor>(holder);
    std::snprintf(out, size, "%08X/%u alive %d", holder->zd_SaveKeyGet(), holder->zd_DebugSerialGet(),
                  actor && actor->alive() ? 1 : 0);
}

}  // namespace

void DRCManager::zd_LootTrace(const char* why) const {
    if (!loot_trace::on()) return;
    const AppInventory* inv = inventory();
    const PlayableActor* actor = player_ ? player_->actor : nullptr;

    // Who holds the player's attack slots: a zombie that has begun its attack closes the loot screen with no exit
    // (0x101FD4B0, docs/gameplay/loot.md 10), and a holder that never lands its blow leaves the kneel
    char puncher[64], grabber[64];
    holderText(actor ? actor->puncher() : nullptr, puncher, sizeof puncher);
    holderText(actor ? actor->grabber() : nullptr, grabber, sizeof grabber);
    loot_trace::line("drc %s: ready %d current %d asked %d open %d close %d | inventory entry %d on %d looting %d "
                     "ref %d naked %d | pause %d usable %d canDo43 %d level %d may-open %d may-pause %d | "
                     "puncher %s grabber %s",
                     why, ready_ ? 1 : 0, current_, asked_, open_ ? 1 : 0, close_ ? 1 : 0,
                     entries_[kInventory].present ? 1 : 0, inv && inv->on() ? 1 : 0, inv && inv->looting() ? 1 : 0,
                     inv && inv->lootRefSet() ? 1 : 0, inv && inv->naked() ? 1 : 0,
                     int(g_AIFunctionTable->WOR_PauseIsActive(0, 0)), appsUsable() ? 1 : 0,
                     actor && actor->canDo(0x43, false) ? 1 : 0, player_ ? player_->drcLevel : -1,
                     groupOneMayOpen() ? 1 : 0, pauseMayCome() ? 1 : 0, puncher, grabber);
}

}  // namespace rabbids
