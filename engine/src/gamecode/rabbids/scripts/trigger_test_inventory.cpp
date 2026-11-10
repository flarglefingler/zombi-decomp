// sharedLib::TriggerTest's inventory tests (docs/gameplay/inventory.md 13): the GamePad inventory
// application just turned on or off, the DRC manager's events (+0x6E0) of the frame before.

#include "rabbids/drc/app_inventory.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

i32 isLooting(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002E430 -> 0x10030DB0: the open inventory's current loot object's identity.
    const reflx::View* v = methodParams(p);
    if (!v) return 1;
    const DRCManager* drc = DRCManager::instance();
    const AppInventory* inventory = drc ? drc->inventory() : nullptr;
    zd_OBJ* target = paramObject(*v, "m_lootTarget");
    if (!target || !inventory || !inventory->on()) return 0;
    const AI_InteractiveObjectCallback* container = inventory->lootContainer();
    return container && container->object == target;
}

i32 enterInventory(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10030AB0: the AI manager's +0x5C's +0x6E0 bit 9 (no null test; the parameters, m_Invert,
    // aren't read). [I] Without the DRC manager: 0
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kInventoryEntered) ? 1 : 0;
}

i32 enterDoorPicking(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10030A00: the DRC manager's (the AI manager's +0x5C) +0x6E0 bit 19 (0x80000: the door picking
    // opened the frame before); the parameters aren't read. [I] Without the DRC manager: 0
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kDoorPickingEntered) ? 1 : 0;
}

i32 appsState(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1002DF50 -> 0x10030220: the selected application's m_status, with an optional
    // comparison against an APP_Radar target at +0x298 (type 17, [I] unmirrored).
    const reflx::View* values = methodParams(p);
    if (!values) return 1;
    const i32 type = values->i32Field("m_apps").value_or(0);
    const i32 status = values->i32Field("m_state").value_or(0);
    const DRCManager* drc = DRCManager::instance();
    const DRCApplication* app = drc ? drc->applicationAt(type) : nullptr;
    return app && app->status() == status;
}

i32 exitInventory(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10030BC0: bit 10
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kInventoryExited) ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
