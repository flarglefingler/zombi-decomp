#include "Rabbids/UserInterface/Hud/fire_manager.h"

#include <cstdlib>

#include "Rabbids/Library/Interfaces.h"

namespace rabbids {

namespace {
FireManager* g_fireManager = nullptr;  // DAT_10397118
}

FireManager::FireManager(const reflx::View&) {
    // 0x102F31B0
    g_fireManager = this;
    if (g_FIRe_FIRe_Interface && listener_.slot == -1) {
        listener_.iface = g_FIRe_FIRe_Interface;
        g_FIRe_FIRe_Interface->listenerAdd(&listener_);  // vt+0xA0
    }
}

FireManager::~FireManager() {
    // 0x102F3370
    if (listener_.iface && listener_.slot != -1) {
        listener_.iface->listenerRemove(&listener_);  // vt+0xA4
        listener_.iface = nullptr;
    }

    if (g_fireManager == this) g_fireManager = nullptr;
}

FireManager* FireManager::instance() { return g_fireManager; }

// 0x102F3580: by the first argument (none: ""), the second as a number (_wtoi) for the notebook's
void FireManager::Listener::fsCommand(u16, u16 count, const char* const* args) {
    const std::string name = count > 0 && args[0] ? args[0] : "";
    const char* value = count > 1 && args[1] ? args[1] : "";
    if (name == "NotebookPage")
        manager.notebookPage_ = std::atoi(value);  // +0x10
    else if (name == "NotebookIsFlipping")
        manager.notebookIsFlipping_ = std::atoi(value);  // +0x14
    else if (name == "AutoflipBegin")
        manager.autoflipBegin_ = 1;  // +0x18
    else if (name == "FlipProceeded")
        manager.flipProceeded_ = 1;  // +0x1C
    else if (name == "CreditsFinished")
        manager.creditsFinished_ = 1;  // +0x20
    else if (name == "ClearCross")
        manager.clearCross_ = 1;  // +0x24
}

i32 FireManager::commandGet(const std::string& name) {
    // 0x102F33F0
    auto once = [](i32& flag) {
        const i32 was = flag;
        flag = 0;
        return was != 0 ? 1 : 0;
    };

    if (name == "NotebookPage") return notebookPage_;
    if (name == "NotebookIsFlipping") return notebookIsFlipping_;
    if (name == "AutoflipBegin") return once(autoflipBegin_);
    if (name == "FlipProceeded") return once(flipProceeded_);
    if (name == "CreditsFinished") return once(creditsFinished_);
    if (name == "ClearCross") return once(clearCross_);

    return -1;
}

}  // namespace rabbids
