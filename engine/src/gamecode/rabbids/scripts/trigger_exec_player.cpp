// sharedLib::TriggerExec's execs on the players: the torch's script modes (docs/gameplay/flow/
// scripts.md 2).
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 switchPlayerFlashLightMode(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001BDF0 -> 0x10022F90 {m_FlashLightType}: the SCR stock's word 0, else the trigger's
    // struct (0xB8CC131E, 0x1001A7F0); 0 without parameters. The active players' actors
    // (0x102DB610, at most 4): none, 0; else the first one's torch mode (the jump table at
    // 0x1002307C, PlayableActor::switchFlashLightMode) and 1, a type past 23 included
    i32 type = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        type = i32(stockWord(stock, 0));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        type = v->i32Field("m_FlashLightType").value_or(0);
    }
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* first = nullptr;
    for (u32 slot = 0; pm && slot < 4 && !first; ++slot)
        if (zd_Player* player = pm->player(slot); player && player->state == 0 && player->actor)
            first = player;
    if (!first) return 0;
    first->actor->switchFlashLightMode(type);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
