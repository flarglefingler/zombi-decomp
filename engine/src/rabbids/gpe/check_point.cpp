#include "rabbids/gpe/check_point.h"

#include <cstdio>
#include <cstdlib>

#include "rabbids/interfaces.h"
#include "rabbids/managers/level_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void CheckPoint::zd_Update(f32) {
    // 0x10286F70
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    LevelManager* level = LevelManager::instance();
    if (!level || level->spawn(0) == object) return;

    PlayerManager* players = PlayerManager::instance();
    if (!players) return;

    // The ZDE modifiers the object has (OBJ_MdfCountGetByType 0x13)
    const i64 zones = ai.OBJ_MdfCountGetByType(object, 0x13);
    for (int i = 0; i < 4; i++) {
        // 0x102DB660: a game player of state 0 with an actor
        zd_Player* player = players->slot(i);
        if (!player || player->state != 0 || !player->actor) continue;

        // 0x1019A150: the actor's object position
        core::Vec3 position = player->actor->object->zd_PosGet();
        for (i64 k = 0; k < zones; k++) {
            zd_MDF* zone = ai.OBJ_MDFGet(object, 0x13, k);
            if (!zone || ai.MDF_IsApply(zone) == 0) continue;
            if (ai.ZDE_OverlapBvPos(zone, &position) == 0) continue;

            // 0x1000B810: this object becomes the player spawn
            level->spawnSet(0, object);

            // Tools: ZD_CHECKPOINT_TRACE prints each checkpoint taken ("checkpoint t=<clock> at x,y,z")
            static const bool trace = std::getenv("ZD_CHECKPOINT_TRACE") != nullptr;
            if (trace) {
                const core::Vec3 at = object->zd_PosGet();
                std::fprintf(stderr, "checkpoint t=%.3f at %.3f,%.3f,%.3f\n", f64(ai.TIME_Get()), at.x, at.y, at.z);
            }

            return;
        }
    }
}

}  // namespace rabbids
