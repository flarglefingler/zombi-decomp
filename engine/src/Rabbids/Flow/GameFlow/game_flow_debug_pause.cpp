// The game flow's state 0x16 (0x1019D010 / 0x1019D060 / 0x1019CFE0): the developer pause that
// rabbids::BasicGlobal's pause menu (Rabbids/UserInterface/Menus/Developer) runs in. Its transitions are
// (play 0x14 or pause 0x15, event 0xE) -> 0x16, (0x16, 0x13) -> 0x14 and (0x16, 0x14) -> 0x1E.
// Nothing in the shipped DLL posts event 0xE; ZD_DEBUG=menu does, from the window's F10.
#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Interfaces.h"

namespace rabbids {

bool GameFlow::debugMenuOpen() {
    if (!currentIs(kPlay) && !currentIs(kPause)) return false;
    post(0xE);
    return true;
}

void GameFlow::debugPauseEnter() {
    // 0x1019D010: GF+0x84 |= 0x10 (paused), +0xF5 = 0; BasicGlobal's +0x4C = 1 and its pause menu shown
    // for player 0 (0x10123B10); the world paused (WOR_PauseApply(0, 0, 1, 0))
    flagsSet(kFlagPaused, true);
    if (BasicGlobal* global = BasicGlobal::instance()) {
        global->pausedSet(true);
        global->menus().open();
    }

    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
}

void GameFlow::debugPauseExit() {
    // 0x1019D060: GF+0x84 &= ~0x10, +0xF5 = 1, the world unpaused (WOR_UnPauseApply(0, 0, 0, 0)), the
    // menu's overlay closed (0x101A6A40: [I] nothing here), BasicGlobal's +0x4C = 0, the pause menu
    // hidden (0x10123BA0) and the Debug and Cheat menus told to stop (0x10124240)
    flagsSet(kFlagPaused, false);
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
    if (BasicGlobal* global = BasicGlobal::instance()) {
        global->pausedSet(false);
        global->menus().close();
    }
}

void GameFlow::debugPauseUpdate() {
    // 0x1019CFE0: a pad's Start (0x101A13A0(0x200): a pad that exists and is in use, just pressed)
    // posts event 0x13, back to play (the window's F10 is the same press, [I])
    if (DebugInput::pressed(DebugInput::kStart)) {
        post(0x13);
        return;
    }

    if (!g_io_Interface) return;
    for (i32 pad = 0; pad < 7; ++pad)
        if (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
            g_io_Interface->padJustPressed(pad, 0x200)) {
            post(0x13);
            return;
        }
}

void GameFlow::debugRestart() {
    // 0x10123C00: GF+0xD8 = 0 and +0xD9 = 1 (a word 0x100), then WOR_Reinit
    loadFlagD8_ = false;
    loadFlagD9_ = true;
    g_AIFunctionTable->WOR_Reinit();
}

}  // namespace rabbids
