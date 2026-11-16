// sharedLib::TriggerExec's execs on the minimap: a floor plan's visibility and the minimap's
// (docs/gameplay/flow/scripts.md 2; docs/gameplay/minimap.md 6).
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Gameplay/MiniMap/nav_geometry_ghost.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 miniMapNavGeoGhostVisibleSet(ai::Model*, const reflx::MethodParams* p) {
    // 0x10021140 (sharedLib::TriggerExec::s_MiniMap_NavGeoGhost_VisibleSet {navGeoGhost +0, visible +8},
    // decoded by 0x1001AB80): the object's rabbids::NavGeometryGhost (0x1001B050) visible or not
    // (0x1010BFE0); with the DRC manager's minimap (0x102AAB80(0xB)) on the ghost's floor (its +0x3E4
    // the ghost's m_FloorID), the object rendered or not (vt+0x74); 1
    const reflx::View* v = methodParams(p);
    if (!v) return 1;
    OBJ* o = paramObject(*v, "navGeoGhost");
    const bool visible = v->boolField("visible").value_or(false);
    NavGeometryGhost* ghost = o ? instanceOf<NavGeometryGhost>(o) : nullptr;

    if (!ghost) return 1;
    ghost->visibleSet(visible);
    const DRCManager* drc = DRCManager::instance();
    const auto* map = drc ? dynamic_cast<const MiniMap*>(drc->application(DRCManager::kMiniMap)) : nullptr;
    if (map && ghost->floor() == map->floor()) o->controlRenderSet(visible);

    return 1;
}

i32 miniMapVisibilitySet(ai::Model*, const reflx::MethodParams* p) {
    // 0x100212F0 (sharedLib::TriggerExec::s_MiniMap_VisibilitySet {m_visible +0}, decoded by 0x1001AC80):
    // with the DRC manager's application 11 (0x102AABF0), its visibility (0x101E85B0); 1, 0 without
    // parameters
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const bool visible = v->boolField("m_visible").value_or(false);
    if (DRCManager* drc = DRCManager::instance())
        if (auto* map = dynamic_cast<MiniMap*>(drc->applicationAt(DRCManager::kMiniMap))) map->visibleSet(visible);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib
