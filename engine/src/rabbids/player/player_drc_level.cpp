// The game player's Prepper pad level (+0x45C): docs/gameplay/inventory.md 13.
#include "rabbids/drc/app_aim.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/drc/minimap/minimap.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void zd_Player::drcLevelSet(i32 level) {
    // 0x1019A820
    drcLevel = level;
    if (DRCManager* drc = DRCManager::instance())
        if (APPQuestItems* q = drc->questItems()) q->countSet(0x208, drcLevel);

    // 0x1019A390: with the DRC manager, the applications told: the quest items' pad (0x10210D90(0x208):
    // [I] its screen's line isn't mirrored), the scanner's levels (0x101DCFF0), the minimap's (0x101EDA10)
    if (DRCManager* drc = DRCManager::instance()) {
        if (auto* aim = dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim))) aim->levelsUpdate();
        if (auto* map = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) map->levelRead();
    }
}

}  // namespace rabbids
