#include "rabbids/flow/save_manager.h"

namespace rabbids {

void SaveManager::newGame(u32 slot) {
    // 0x101BB750
    if (slot >= 2) return;
    slot_ = slot;
    hasProfile_ = true;
}

}  // namespace rabbids
