#include "Rabbids/Weapons/Projectiles/projectile_throwing.h"

#include "Rabbids/Library/Interfaces.h"

namespace rabbids {

void Projectile_Throwing::throwingReset() {
    // 0x1004B280
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_CustomBitsSet(object, 4, 0);
    kit_ = ai.OBJ_MDFGet(object, 0x16, 0);
    sounds_.init(object);    // 0x10039B30
    impacts_ = {{-1}, -1};   // 0x10039B10: untracked
}

}  // namespace rabbids
