// rabbids::DRCManager's minimap entry: its on and off and the elements its activation lays out
// (docs/gameplay/inventory.md 9.2, docs/gameplay/scanner.md 3).
#include "rabbids/managers/drc_manager.h"

#include "rabbids/interfaces.h"

namespace rabbids {

void DRCManager::minimapActiveSet(bool on) {
    zd_Entry& e = entries_[kMiniMap];
    e.activeSet(on);  // vt+0x70
    if (e.app) return;
    // rabbids::MiniMap's vt+0x70 (0x101EBEF0): off, its shown flag (+0xC4) cleared; on while not
    // shown, the flag set and the elements laid out for it (0x102AF880)
    if (!on) {
        minimapShown_ = false;
        return;
    }
    if (minimapShown_) return;
    minimapShown_ = true;
    elementsShow(nullptr);  // (every application's element hidden)
    // 0x102AF880's minimap: player 2's +0x674 and player 7's +0x67C shown
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        fire->movieElementSetVisible(2, elements_[kAllItems], true);
        fire->movieElementSetVisible(7, elements_[kMinimap], true);
    }
}

}  // namespace rabbids
