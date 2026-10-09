#include "rabbids/flow/save_manager.h"

#include <cstdio>

#include "rabbids/flow/flow_log.h"

namespace rabbids {

void SaveManager::newGame(u32 slot) {
    // 0x101BB750
    if (slot >= 2) return;
    slot_ = slot;
    hasProfile_ = true;
}

void SaveManager::snapshot() {
    // 0x101C0020: [I] nothing kept (package 8)
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "save: the snapshot (not kept)");
    zd_FlowLogAdd(e);
}

}  // namespace rabbids
