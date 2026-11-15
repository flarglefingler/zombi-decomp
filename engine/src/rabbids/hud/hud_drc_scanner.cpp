// The HUD's GamePad part's scanner: the TV HUD's scanner and its info lines (docs/gameplay/scanner.md 6).
#include <string>

#include "rabbids/hud/hud_drc.h"
#include "rabbids/interfaces.h"

namespace rabbids {

void zd_HudDrc::scannerDisplay(bool shown, i32 progress, const std::string& name, const std::string& line1,
                               const std::string& line2, i32 icon, i32 level, i32 last) {
    // 0x1012A650: sent when one of them changed (0x10129270 against +0xB8..+0xD4): HUD.fir's
    // displayScannerEvent(shown, progress, name, last, line1, line2, icon, level) on player 4, the numbers
    // as "%d"
    const ScannerShown now{shown, progress, name, line1, line2, icon, level, last};
    if (scannerSent_ && now == scanner_) return;
    scanner_ = now;
    scannerSent_ = true;
    if (!g_FIRe_FIRe_Interface) return;
    const std::string a0 = std::to_string(shown ? 1 : 0), a1 = std::to_string(progress), a3 = std::to_string(last),
                      a6 = std::to_string(icon), a7 = std::to_string(level);
    const char* args[8] = {a0.c_str(),    a1.c_str(),    name.c_str(), a3.c_str(),
                           line1.c_str(), line2.c_str(), a6.c_str(),   a7.c_str()};

    g_FIRe_FIRe_Interface->zd_EventCall(4, "displayScannerEvent", 8, args);
}

void zd_HudDrc::scannerLineDisplay(bool shown, i32 index, const std::string& text, i32 icon, bool flag) {
    // 0x1012A790: sent when one of them changed (0x10129300 against +0xD8..+0xE8): displayLootEvent(shown,
    // index + 1, text, icon, flag) on player 4, the numbers as "%d"
    const ScannerLine now{shown, index, text, icon, flag};
    if (lineSent_ && now == line_) return;
    line_ = now;
    lineSent_ = true;
    if (!g_FIRe_FIRe_Interface) return;
    const std::string a0 = std::to_string(shown ? 1 : 0), a1 = std::to_string(index + 1), a3 = std::to_string(icon),
                      a4 = std::to_string(flag ? 1 : 0);
    const char* args[5] = {a0.c_str(), a1.c_str(), text.c_str(), a3.c_str(), a4.c_str()};

    g_FIRe_FIRe_Interface->zd_EventCall(4, "displayLootEvent", 5, args);
}

void zd_HudDrc::scannerInit(const std::string& a, const std::string& b, const std::string& c, const std::string& d) {
    // 0x1012B170: scannerInitEvent(a, b, c, d) on player 4
    if (!g_FIRe_FIRe_Interface) return;
    const char* args[4] = {a.c_str(), b.c_str(), c.c_str(), d.c_str()};
    g_FIRe_FIRe_Interface->zd_EventCall(4, "scannerInitEvent", 4, args);
}

void zd_HudDrc::scannerLight(i32 visible, i32 state) {
    // 0x1012B1B0: setScannerLightEvent(visible, state, text) on player 4; the text is the empty wide string
    // (0x103191A0) whatever 0x101D83E0 loaded for its page
    if (!g_FIRe_FIRe_Interface) return;
    const std::string a0 = std::to_string(visible), a1 = std::to_string(state);
    const char* args[3] = {a0.c_str(), a1.c_str(), ""};
    g_FIRe_FIRe_Interface->zd_EventCall(4, "setScannerLightEvent", 3, args);
}

}  // namespace rabbids
