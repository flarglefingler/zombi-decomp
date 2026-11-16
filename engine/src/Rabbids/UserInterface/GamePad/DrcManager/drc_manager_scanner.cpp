// rabbids::DRCManager's scanner: the open and close behaviour 0x47 asks for (docs/gameplay/scanner.md 3).
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"

#include "Rabbids/Flow/flow_log.h"

namespace rabbids {

void DRCManager::scannerOpen() {
    // 0x102ACAF0: its entry's group at +0x254, the current one's at +0x5C + 0x1C × current; its
    // application (+0x24C) turned on without a check (an entry without one keeps its on state, onState)
    if (current_ == kAim || jammed()) return;
    if (entries_[kAim].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kAim;
    entries_[kAim].activeSet(true);  // vt+0x70(1)
    events_ |= kScannerEntering;
    scannerLog(1);  // (tools)
}

void DRCManager::scannerClose() {
    // 0x102ACDC0
    if (current_ != kAim) return;
    events_ |= kScannerExiting;
    current_ = -1;
    scannerLog(2);  // (tools)
}

}  // namespace rabbids
