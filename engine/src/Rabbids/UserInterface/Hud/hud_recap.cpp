// The HUD's missions recap (Hud's 0x1012D9B0, 0x1012DA40, 0x1012ECC0, 0x1012F530): the mission
// manager's banners to the HUD movie (FIRe vt+0xC on the HUD's FIRe player, +4).

#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/Interfaces.h"

namespace Rabbids {

namespace {
void recapEvent(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[4] = {};
    u16 n = 0;
    for (const std::string& a : args) argv[n++] = a.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, n, argv);
}

// The state's word (0x102FDC20 of it into a 0x104 buffer)
const char* stateWord(i32 state) {
    switch (state) {
        case 1:
            return "on";
        case 2:
            return "off";
        case 3:
            return "validate";
        case 4:
            return "offToutNu";
        default:
            return "";  // ([I] the original sends its buffer unwritten)
    }
}
}  // namespace

void Hud::recapDisplay(i32 a, i32 b) {
    // 0x1012ECC0 (L"%d" 0x10319260, L"1" 0x10318CF8)
    recapEvent(firePlayer_, "displayRecapEvent", {formatW(8, 7, "%d", a), "1", "MAIN MISSION", formatW(8, 7, "%d", b)});
}

void Hud::recapHideAll(u8 v) {
    // 0x1012F530
    recapEvent(firePlayer_, "hideAllRecapEvent", {formatW(8, 7, "%d", i32(v))});
}

void Hud::recapSubDisplay(const std::string& text, i32 state) {
    // 0x1012D9B0
    recapEvent(firePlayer_, "displayRecapSubEvent", {stateWord(state), text});
}

void Hud::recapObjectiveDisplay(const std::string& text, i32 state) {
    // 0x1012DA40
    recapEvent(firePlayer_, "displayRecapObjectiveEvent", {stateWord(state), text});
}

}  // namespace Rabbids
