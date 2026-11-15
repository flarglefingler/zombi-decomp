// rabbids::GameManager's list of the scanner's pickables (docs/gameplay/scanner.md 2).
#include "rabbids/class_registration.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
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

void GameManager::scannableMarkers() {
    // 0x10289BA0: each handle (held while it's used) on a live object that applies (vt+0x68), its
    // rabbids::ScannerPickable (0x1001B0F0: the first AI instance of that class) marking it
    const auto handles = scannables_;
    for (zd_OBJRef* r : handles) {
        if (!r) continue;
        zd_OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r);
        if (o && o->zd_ControlAppliedGet())
            if (ScannerPickable* p = instanceOf<ScannerPickable>(o)) p->worldMarker();
    }
}

}  // namespace rabbids
