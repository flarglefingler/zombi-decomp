#include "Rabbids/Gameplay/Props/check_point.h"

#include <cstdio>
#include <cstdlib>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/level_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Gear/Logging/Trace.h"

namespace Rabbids {

void CheckPoint::update(f32) {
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
        Player* player = players->slot(i);
        if (!player || player->state != 0 || !player->actor) continue;

        // 0x1019A150: the actor's object position
        Gear::Vec3 position = player->actor->object->posGet();
        for (i64 k = 0; k < zones; k++) {
            MDF* zone = ai.OBJ_MDFGet(object, 0x13, k);
            if (!zone || ai.MDF_IsApply(zone) == 0) continue;
            if (ai.ZDE_OverlapBvPos(zone, &position) == 0) continue;

            // 0x1000B810: this object becomes the player spawn
            level->spawnSet(0, object);

            // Tools: ZD_CHECKPOINT_TRACE prints each checkpoint taken ("checkpoint t=<clock> at x,y,z")
            const bool trace = Gear::traceOn(Gear::Channel::Checkpoint);
            if (trace) {
                const Gear::Vec3 at = object->posGet();
                Gear::trace(Gear::Channel::Checkpoint, "checkpoint t=%.3f at %.3f,%.3f,%.3f\n", f64(ai.TIME_Get()),
                            at.x, at.y, at.z);
            }

            return;
        }
    }
}

}  // namespace Rabbids
