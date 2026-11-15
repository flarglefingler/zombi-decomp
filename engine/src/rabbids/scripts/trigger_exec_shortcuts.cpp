// sharedLib::TriggerExec's exec on the sewer shortcuts: a shortcut locked for the mission
// (docs/gameplay/flow/macro_map.md 5).
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 shortcutLoadingLocking(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x10022AF0 (sharedLib::TriggerExec::ShortcutLoadingLockingParam {m_ShortcutId}, decoded by
    // 0x1001A680): the save manager read first (0x101BB530, its result unused); with the game manager,
    // the shortcut locked (0x101B3370); 1, 0 without parameters
    // (From the SCR stock, 0xA423B612: its word 0 the id)
    i32 id = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        id = i32(stockWord(stock, 0));
    } else if (const reflx::View* v = methodParams(p)) {
        id = zd_EnumValue(*v, "m_ShortcutId");
    } else {
        return 0;
    }

    if (GameManager* gm = GameManager::instance()) gm->shortcutLock(id);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
