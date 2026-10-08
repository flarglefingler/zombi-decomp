// rabbids::GameManager: the items' names the loot log shows (docs/gameplay/inventory.md 8).

#include "rabbids/drc/app_aim.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"

namespace rabbids {

std::string GameManager::itemName(i32 type) {
    // 0x10289010: the DRC manager's application 18 (0x102AABF0(0x12)); 0x1FB asks the quest items'
    // application (0x14, 0x10210BE0) whether it holds one: then 0x101DAC80(0x1A) (0x101DB0E0(1,
    // 0x1A)). [I] The quest items' application isn't mirrored: it holds nothing
    const DRCManager* drc = DRCManager::instance();
    const APPAim* aim = drc ? dynamic_cast<const APPAim*>(drc->application(DRCManager::kAim)) : nullptr;
    if (!aim) return {};
    constexpr bool questItemHeld = false;
    if (type == 0x1FB && questItemHeld) return APPAim::text(1, 0x1A);
    return aim->itemName(type, true);
}

}  // namespace rabbids
