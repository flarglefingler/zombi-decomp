#include "Rabbids/Gameplay/MiniMap/nav_geometry_ghost.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

NavGeometryGhost::NavGeometryGhost(const reflx::View& values) {
    // 0x1010C090 with the reflected fields (0x1010C0D0)
    Tuning t(values, kClassName);
    m_pathFindLayer = t.i("m_pathFindLayer");
    m_FloorID = t.i("m_FloorID");
    visible_ = t.b("mb_Visible");
    m_CCTV_Hub = t.key("m_CCTV_Hub");
}

NavGeometryGhost::~NavGeometryGhost() {
    // 0x1010BF60
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapGhostRemove(object);
}

OBJ* NavGeometryGhost::hub() const { return m_CCTV_Hub ? g_ai_EngineInterface->levelObjectGet(m_CCTV_Hub) : nullptr; }

void NavGeometryGhost::start() {
    // 0x1010BFF0
    g_AIFunctionTable->OBJ_SetViewportVisibility(object, 0x300010, 0x300070);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapGhostAdd(object, this);
    if (OBJ* h = hub())
        if (ScannerPickable* p = instanceOf<ScannerPickable>(h)) p->relatedMiniMapAdd(object);  // 0x101E0380
}

}  // namespace rabbids
