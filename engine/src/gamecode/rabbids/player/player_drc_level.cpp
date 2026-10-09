// The game player's Prepper pad level (+0x45C): docs/gameplay/inventory.md 13.
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void zd_Player::drcLevelSet(i32 level) {
    // 0x1019A820
    drcLevel = level;
    if (DRCManager* drc = DRCManager::instance())
        if (APPQuestItems* q = drc->questItems()) q->countSet(0x208, drcLevel);
    // (0x1019A390: the applications' refresh, [I] not mirrored)
}

}  // namespace rabbids
