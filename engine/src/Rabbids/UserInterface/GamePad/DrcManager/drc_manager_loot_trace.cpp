// rabbids::DRCManager: ZD_LOOT_TRACE's line of its state (docs/gameplay/loot.md 9). A diagnostic of
// ours: it reads, it changes nothing.
#include <cstdio>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

// A slot holder (the player's puncher or grabber, +0xE54 / +0xE50) as "-" or "<key>/<serial> alive 0|1"
void holderText(OBJ* holder, char* out, size_t size) {
    if (!holder) {
        std::snprintf(out, size, "-");
        return;
    }

    const Actor* actor = instanceOf<Actor>(holder);
    std::snprintf(out, size, "%08X/%u alive %d", holder->saveKeyGet(), holder->debugSerialGet(),
                  actor && actor->alive() ? 1 : 0);
}

}  // namespace

void DRCManager::lootTrace(const char* why) const {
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
