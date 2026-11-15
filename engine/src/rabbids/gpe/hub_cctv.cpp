#include "rabbids/gpe/hub_cctv.h"

#include "rabbids/class_registration.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ressources_manager.h"

namespace rabbids {

HUB_CCTV::HUB_CCTV(const reflx::View& values) {
    // 0x102512B0 (m_area 6, the rest 0) with the reflected fields (0x10251710)
    mapId_ = values.structField("m_mapId").i32Field("m_value").value_or(0);
    area_ = values.i32Field("m_area").value_or(6);
    areaTitle_ = values.stringField("m_areaTitle").value_or("");
    alreadyScanned_ = values.boolField("m_alreadyScanned").value_or(false);
}

void HUB_CCTV::zd_Reset() {
    // 0x102516B0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0x11);
}

void HUB_CCTV::zd_Init() {
    // 0x10251600
    Universe* u = Universe::instance();
    scanned_ = u && object && u->saves().hubScanned(object->zd_SaveKeyGet());  // 0x101BE770
}

void HUB_CCTV::zd_Start() {
    // 0x102515E0
    if (RessourcesManager* m = RessourcesManager::instance()) m->hubRegister(this);  // 0x102C4B70
}

void HUB_CCTV::zd_Update(f32) {
    // 0x10251620
    if (scanned_ && !alreadyScanned_) return;
    const ScannerPickable* sp = object ? instanceOf<ScannerPickable>(object) : nullptr;  // 0x1001B0F0
    if (!(sp && sp->analysed()) && !alreadyScanned_) return;  // 0x101E0570
    scanned_ = true;
    if (RessourcesManager* m = RessourcesManager::instance()) m->areaScanned(area_);  // 0x102C5DB0
    if (Universe* u = Universe::instance()) u->saves().hubWrite(object->zd_SaveKeyGet(), scanned_);  // 0x101C0220
    alreadyScanned_ = false;
}

}  // namespace rabbids
