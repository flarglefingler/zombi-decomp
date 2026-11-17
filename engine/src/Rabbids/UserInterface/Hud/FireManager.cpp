#include "Rabbids/UserInterface/Hud/FireManager.h"

#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// FireManager (source): FireManager registers its listener with FIRe's interface and keeps the last values of the
// movies' fscommand2 commands (commandGet hands them out and clears the one-shot ones); FireLocalizer turns a movie's
// text reference ("file entry sub-entry") into the menu bank's text.
// Was: fire_manager.cpp, fire_localizer.cpp.
// Specified in docs/formats/fire.md 3 (the listeners), 4 (the localizer) and 7.1 (the commands).

namespace Rabbids {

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

FireLocalizer::FireLocalizer(const reflx::View&) {}

const char* FireLocalizer::localize(const char* reference) {
    // 0x1024F640: the player manager's menu text owner (+0x1000; none, no text); "blank" has none;
    // the reference's three space-separated numbers, the TXT file, its entry and sub-entry
    // (0x10010D10). [I] Our strings are UTF-8 where the original's are wchar_t (T35).
    if (!reference || !*reference || std::strcmp(reference, "blank") == 0) return nullptr;
    int file = -1, entry = -1, sub = -1;
    char extra = 0;
    constexpr int kReferenceNumbers = 3;  // the reference is exactly these three numbers, with nothing after them

    if (std::sscanf(reference, "%d %d %d %c", &file, &entry, &sub, &extra) != kReferenceNumbers) return nullptr;
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager || !playerManager->localizationMenuBank()) return nullptr;
    OBJ* owner = g_ai_EngineInterface->objectGet(playerManager->localizationMenuBank());
    if (!owner) return nullptr;
    text_ = StringStruct::textOf(owner, file, entry, sub);

    return text_.empty() ? nullptr : text_.c_str();
}

}  // namespace Rabbids
