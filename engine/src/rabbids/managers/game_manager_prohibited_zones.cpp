// rabbids::GameManager's list of the prohibited player-zombie zones (docs/gameplay/flow/death.md 4).
#include <algorithm>

#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"

namespace rabbids {

void GameManager::prohibitedZoneAdd(zd_OBJ* object) {
    // 0x10289200: a handle on the object pushed at the end of the list (+0x4FC, count +0x500), whether
    // or not it is there already
    prohibitedZones_.push_back(g_AIFunctionTable->OBJ_ObjRefGet(object));
}

void GameManager::prohibitedZoneRemove(zd_OBJ* object) {
    // 0x10289830: the first handle on that object, taken out (the ones after it close the gap)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const auto it = std::find_if(prohibitedZones_.begin(), prohibitedZones_.end(),
                                 [&](zd_OBJRef* r) { return ai.SCR_ObjRefResolve(r) == object; });

    if (it != prohibitedZones_.end()) prohibitedZones_.erase(it);
}

bool GameManager::prohibitedZoneMove(core::Vec3& position) const {
    // 0x10288EA0: each listed object that still exists and applies (vt+0x68, OBJ_IsApply), each of its
    // ZDE modifiers in turn (OBJ_MDFGet 0x13, up to the first missing one) that applies and holds the
    // position: the position becomes the object's
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (zd_OBJRef* ref : prohibitedZones_) {
        zd_OBJ* object = ref ? ai.SCR_ObjRefResolve(ref) : nullptr;
        if (!object || ai.OBJ_IsApply(object) == 0) continue;
        for (i64 k = 0; zd_MDF* zone = ai.OBJ_MDFGet(object, 0x13, k); k++) {
            if (ai.MDF_IsApply(zone) == 0 || ai.ZDE_OverlapBvPos(zone, &position) == 0) continue;
            position = object->zd_PosGet();
            return true;
        }
    }

    return false;
}

}  // namespace rabbids
