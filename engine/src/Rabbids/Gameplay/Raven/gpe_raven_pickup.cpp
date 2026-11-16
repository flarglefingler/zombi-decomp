#include "Rabbids/Gameplay/Raven/gpe_raven.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

bool GPE_Raven::pickup() {
    // 0x10181440: rat 212, pigeon 213, raven 211. The callback's user owns the inventory.
    if (pickedUp_) return false;
    pickedUp_ = true;
    Player* user = pickup_.user();
    Inventory* inventory = user && user->actor ? user->actor->inventory() : nullptr;
    if (!inventory) return false;
    const i32 item = animalType_ == 1 ? 212 : animalType_ == 2 ? 213 : 211;
    if (inventory->fits(item, 1)) {
        pickup_.promptShow(false);
        pickup_.enable(false);
        g_AIFunctionTable->OBJ_ControlRenderSet(object, 0);

        // 0x100DC1E0 -> 0x1024A1C0, the campaign path. The game-flags bit-6 versus path
        // calls 0x100E1B10 instead; versus remains outside the PC campaign (T18).
        inventory->add(item, 1, 1, true);
        if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
        if (ScannerPickable* scanner = instanceOf<ScannerPickable>(object)) scanner->retiredSet(true);

        return true;
    }

    pickedUp_ = false;
    StringStruct full;
    full.owner = 0xA6D027CE;
    full.txdRank = 0x24;
    pickup_.timedTextShow(full, 1.5f);

    return false;
}

}  // namespace rabbids
