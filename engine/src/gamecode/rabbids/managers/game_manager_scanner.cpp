// rabbids::GameManager's list of the scanner's pickables (docs/gameplay/scanner.md 2).
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"

namespace rabbids {

void GameManager::scannableAdd(zd_OBJ* object) {
    // 0x10288A10: a handle on a live object, unless one of the list's (+0x4EC, +0x4F0) is on that
    // object already (0x1001E210 for each), pushed (0x10042350)
    if (!object) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (zd_OBJRef* r : scannables_)
        if (ai.SCR_ObjRefResolve(r) == object) return;
    scannables_.push_back(ai.OBJ_ObjRefGet(object));
}

}  // namespace rabbids
