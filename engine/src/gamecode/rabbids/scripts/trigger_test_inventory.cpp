// sharedLib::TriggerTest's inventory tests (docs/gameplay/inventory.md 13): the GamePad inventory
// application just turned on or off, the DRC manager's events (+0x6E0) of the frame before.

#include "rabbids/managers/drc_manager.h"
#include "rabbids/scripts/trigger_test.h"

namespace sharedLib {

using namespace rabbids;

namespace test {

i32 enterInventory(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10030AB0: the AI manager's +0x5C's +0x6E0 bit 9 (no null test; the parameters, m_Invert,
    // aren't read). [I] Without the DRC manager: 0
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kInventoryEntered) ? 1 : 0;
}

i32 exitInventory(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x10030BC0: bit 10
    const DRCManager* drc = DRCManager::instance();
    return drc && (drc->events() & DRCManager::kInventoryExited) ? 1 : 0;
}

}  // namespace test

}  // namespace sharedLib
