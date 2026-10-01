#include "rabbids/ai_manager.h"

#include "rabbids/interactive_objects_manager.h"

namespace rabbids {

namespace {
AIManager* g_aiManager = nullptr;  // DAT_1038D7B4
}

AIManager::AIManager(const reflx::View&) {
    // 0x10284B80 (its reflected fields aren't read: nothing here uses them)
    g_aiManager = this;
}

AIManager::~AIManager() {
    if (g_aiManager == this) g_aiManager = nullptr;
}

AIManager* AIManager::instance() { return g_aiManager; }

void AIManager::zd_Update(f32 dt) {
    // 0x10284E80
    updates_++;
    if (interactiveObjects_) interactiveObjects_->update(dt);
}

}  // namespace rabbids
