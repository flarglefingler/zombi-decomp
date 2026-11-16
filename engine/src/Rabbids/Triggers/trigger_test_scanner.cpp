// sharedLib::TriggerTest's tests on the scanner: its enter and exit, an object's scan state and its
// analysis (docs/gameplay/flow/scripts.md 2; docs/gameplay/scanner.md 7).
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

i32 enterScanner(ai::Model*, const reflx::MethodParams*) {
    // 0x10030AD0: the DRC manager's (the AI manager's +0x5C, no null check) +0x6E0 bit 7 (0x80: the
    // scanner opened the frame before); m_Invert isn't read
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kScannerEntered) ? 1 : 0;
}

i32 exitScanner(ai::Model*, const reflx::MethodParams*) {
    // 0x10030BE0: bit 8 (0x100: the scanner closed the frame before)
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kScannerExited) ? 1 : 0;
}

i32 scanObject(ai::Model*, const reflx::MethodParams* p) {
    // 0x10034140 {m_ScanType +0, m_ObjectToScan +0x28} (0xA423B612): the object's ScannerPickable's
    // state (+0xC8, 0 without one) is m_ScanType
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const i32 type = v->i32Field("m_ScanType").value_or(0);
    OBJ* o = paramObject(*v, "m_ObjectToScan");
    i32 state = 0;

    if (const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr) state = s->state();  // 0x1001B0F0
    return state == type ? 1 : 0;
}

i32 objectIsScannerAnalyzed(ai::Model*, const reflx::MethodParams* p) {
    // 0x10032A90 {m_ObjectToScan}: the object's ScannerPickable analysed (0x101E0570: 4 or 5); false
    // without one
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_ObjectToScan");
    const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;

    return s && s->analysed() ? 1 : 0;
}

i32 blueLightMsgLDIsAnalyzed(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002DFE0 -> 0x10030310: the message object uses the same analyzed states
    // as other scanner pickables, but the parameter is m_Object.
    const auto stock = methodStock(p);
    const reflx::View* v = methodParams(p);
    OBJ* o = !stock.empty() ? stockObject(stock, 0x28) : v ? paramObject(*v, "m_Object") : nullptr;
    const ScannerPickable* pickable = o ? instanceOf<ScannerPickable>(o) : nullptr;

    return pickable && pickable->analysed();
}

i32 objectIsScannerFocused(ai::Model*, const reflx::MethodParams* p) {
    // 0x1002E7C0 -> 0x10032B30 {m_ObjectToScan} (the SCR stock: the object at +0x28): the object's
    // ScannerPickable's focused flag (+0xC2, the scanner's current target, 0x101DB380); false without one
    OBJ* o = nullptr;
    if (const auto stock = methodStock(p); !stock.empty()) {
        o = stockObject(stock, 0x28);
    } else if (const reflx::View* v = methodParams(p)) {
        o = paramObject(*v, "m_ObjectToScan");
    }

    const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;
    return s && s->focused() ? 1 : 0;
}

i32 blueLightEnter(ai::Model*, const reflx::MethodParams*) {
    // 0x1002DF80 -> 0x100302D0: the DRC manager's (the AI manager's +0x5C, no null check) +0x6E0 bit 22
    // (0x400000: the scanner's look turned on in the frame before, 0x101D88C0..); m_Invert isn't read
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & 0x400000u) ? 1 : 0;
}

i32 blueLightExit(ai::Model*, const reflx::MethodParams*) {
    // 0x1002DFB0 -> 0x100302F0: bit 23 (0x800000: the look turned off)
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & 0x800000u) ? 1 : 0;
}

i32 objectIsScannerMarked(ai::Model*, const reflx::MethodParams* p) {
    // 0x10032BD0 {m_ObjectToScan}: the object's ScannerPickable detected or analysed for good
    // (0x101E05B0: 2 or 5); false without one
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    OBJ* o = paramObject(*v, "m_ObjectToScan");
    const ScannerPickable* s = o ? instanceOf<ScannerPickable>(o) : nullptr;

    return s && s->scanDone() ? 1 : 0;
}

i32 isAutoInjectorIsFull(ai::Model*, const reflx::MethodParams*) {
    // 0x10030C50: the DRC manager's inventory (12) and quest items (20) applications (0x102AABF0): the
    // quest items hold the auto-injector (0x10210BE0(0x1FB)) and its count is 1 (0x101F6E30); its
    // m_Invert isn't read
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;
    const AppInventory* inventory = drc ? drc->inventory() : nullptr;

    return quest && quest->has(0x1FB) && inventory && inventory->countOf(0x1FB) == 1 ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
