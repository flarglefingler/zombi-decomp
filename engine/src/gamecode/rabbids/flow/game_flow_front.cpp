// The outgame front end's start screen and menu. The screen is the shipped
// HUD_MENU FIRe movie, driven by the DLL's displayStartScreenEvent.

#include "rabbids/flow/game_flow.h"

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
bool startPressed() {
    // 0x1019F440 -> 0x10009A60 with mask 0xFFFF: keyboard branch
    // 0x10007D40 maps Return (VK 0x0D) to code 1. The pad branch
    // 0x100079B0 maps A/B or Start to code 1/2/3, all accepted here.
    if (g_AIFunctionTable && g_AIFunctionTable->IO_KeyboardKeyJustPressed(0x0D)) return true;
    if (g_io_Interface)
        for (i32 pad = 0; pad < 4; ++pad)
            if (g_io_Interface->zd_PadExists(pad) && g_io_Interface->zd_PadInUse(pad) &&
                (g_io_Interface->zd_PadJustPressed(pad, 1) ||
                 g_io_Interface->zd_PadJustPressed(pad, 2) ||
                 g_io_Interface->zd_PadJustPressed(pad, 0x200))) return true;
    return false;
}
}  // namespace

void zd_GameFlow::startScreenEnter() {
    // 0x1019F530 -> 0x101AFF50(0): on PC with no game manager at the
    // outgame state, player mask 0x180 (the two menu displays).
    firePlayersSet(0x180);
    // 0x1019F530 sends player 8 and 7 the same three strings. The first is
    // "1", the second is 0 for no UbiServices player, and 0x1037B1C4 is
    // null in the shipped PC DLL, so 0x10010D10 leaves the third empty.
    if (g_FIRe_FIRe_Interface) {
        const char* args[3] = {"1", "0", ""};
        g_FIRe_FIRe_Interface->zd_EventCall(8, "displayStartScreenEvent", 3, args);
        g_FIRe_FIRe_Interface->zd_EventCall(7, "displayStartScreenEvent", 3, args);
    }
}

void zd_GameFlow::startScreenExit() {
    // 0x1019F610 sends the hide event to both menu displays.
    if (g_FIRe_FIRe_Interface) {
        const char* args[1] = {"0"};
        g_FIRe_FIRe_Interface->zd_EventCall(8, "displayStartScreenEvent", 1, args);
        g_FIRe_FIRe_Interface->zd_EventCall(7, "displayStartScreenEvent", 1, args);
    }
}

void zd_GameFlow::startScreenUpdate() {
    // 0x1019F440: the STR version line is a separate draw consumer; the
    // 0x10009A60 input's result 1 or 2 posts event 0x19.
    if (startPressed()) post(0x19);
}

}  // namespace rabbids
