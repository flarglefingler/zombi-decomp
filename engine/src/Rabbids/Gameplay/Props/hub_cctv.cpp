#include "Rabbids/Gameplay/Props/hub_cctv.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ressources_manager.h"

namespace rabbids {

HUB_CCTV::HUB_CCTV(const reflx::View& values) {
    // 0x102512B0 (m_area 6, the rest 0) with the reflected fields (0x10251710)
    m_mapId = values.structField("m_mapId").i32Field("m_value").value_or(0);
    m_area = values.i32Field("m_area").value_or(6);
    m_areaTitle = values.stringField("m_areaTitle").value_or("");
    m_alreadyScanned = values.boolField("m_alreadyScanned").value_or(false);
}

void HUB_CCTV::reset() {
    // 0x102516B0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0x11);
}

void HUB_CCTV::init() {
    // 0x10251600
    Universe* u = Universe::instance();
    scanned_ = u && object && u->saves().hubScanned(object->saveKeyGet());  // 0x101BE770
}

void HUB_CCTV::start() {
    // 0x102515E0
    if (RessourcesManager* m = RessourcesManager::instance()) m->hubRegister(this);  // 0x102C4B70
}

void HUB_CCTV::update(f32) {
    // 0x10251620
    if (scanned_ && !m_alreadyScanned) return;
    const ScannerPickable* sp = object ? instanceOf<ScannerPickable>(object) : nullptr;  // 0x1001B0F0
    if (!(sp && sp->analysed()) && !m_alreadyScanned) return;  // 0x101E0570
    scanned_ = true;
    if (RessourcesManager* m = RessourcesManager::instance()) m->areaScanned(m_area);  // 0x102C5DB0
    if (Universe* u = Universe::instance()) u->saves().hubWrite(object->saveKeyGet(), scanned_);  // 0x101C0220
    m_alreadyScanned = false;
}

}  // namespace rabbids
