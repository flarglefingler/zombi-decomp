#include "rabbids/gpe/minimap/nav_geometry_ghost.h"

#include "rabbids/class_registration.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

NavGeometryGhost::NavGeometryGhost(const reflx::View& values) {
    // 0x1010C090 with the reflected fields (0x1010C0D0)
    Tuning t(values, kClassName);
    layer_ = t.i("m_pathFindLayer");
    floor_ = t.i("m_FloorID");
    visible_ = t.b("mb_Visible");
    hubKey_ = t.key("m_CCTV_Hub");
}

NavGeometryGhost::~NavGeometryGhost() {
    // 0x1010BF60
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapGhostRemove(object);
}

zd_OBJ* NavGeometryGhost::hub() const { return hubKey_ ? g_ai_EngineInterface->zd_LevelObjectGet(hubKey_) : nullptr; }

void NavGeometryGhost::zd_Start() {
    // 0x1010BFF0
    g_AIFunctionTable->OBJ_SetViewportVisibility(object, 0x300010, 0x300070);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapGhostAdd(object, this);
    if (zd_OBJ* h = hub())
        if (ScannerPickable* p = instanceOf<ScannerPickable>(h)) p->relatedMiniMapAdd(object);  // 0x101E0380
}

}  // namespace rabbids
