// sharedLib::TriggerExec's execs on the scanner's pickables: a minimap objective's floor and a scan
// state's reset (docs/gameplay/flow/scripts.md 2; docs/gameplay/scanner.md 7).
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 miniMapObjectiveSetFloorId(ai::Model*, const reflx::MethodParams* p) {
    // 0x10021240 {m_miniMap_Objective +0x28, m_floor_ID +0} (decoded by 0x1001AC00): the object's
    // rabbids::MiniMap_Objective (0x1001AFB0) on that floor (0x101F0720); 1, 0 without one. (The struct
    // path, param[2] 0xA423B612, would pass m_floor_ID != 0 as the floor (setne): not taken)
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_miniMap_Objective");
    MiniMap_Objective* m = o ? instanceOf<MiniMap_Objective>(o) : nullptr;
    if (!m) return 0;
    m->floorSet(v->i32Field("m_floor_ID").value_or(0));

    return 1;
}

i32 resetScanState(ai::Model*, const reflx::MethodParams* p) {
    // 0x10021FD0 (sharedLib::TriggerExec::ResetScanState {m_Object +0x28}, decoded by 0x1001A500): the
    // object's ScannerPickable (0x1001B0F0) back to none (0x101E0800(0, 1)) and a candidate again (+0xC3
    // cleared); 1, 0 without one
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_Object");
    ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;
    if (!s) return 0;
    s->stateSet(ScannerPickable::kNone, true);
    s->retiredSet(false);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib
