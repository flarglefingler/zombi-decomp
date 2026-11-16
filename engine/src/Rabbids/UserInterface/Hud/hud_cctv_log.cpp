// The HUD's CCTV log (Hud's 0x1012E9A0): the resources manager's notice that the areas'
// resources were dealt again (docs/gameplay/loot.md 8), to the HUD movie (FIRe vt+0xC on the HUD's
// FIRe player, +4).

#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

void Hud::cctvLogShow(bool shown, const std::string& text) {
    // 0x1012E9A0: displayCCTVLogEvent(L"%d" 0x10319260 of shown, the text)
    if (!g_FIRe_FIRe_Interface) return;
    const std::string flag = formatW(8, 7, "%d", i32(shown));
    const char* argv[2] = {flag.c_str(), text.c_str()};
    g_FIRe_FIRe_Interface->eventCall(firePlayer_, "displayCCTVLogEvent", 2, argv);
}

}  // namespace rabbids
