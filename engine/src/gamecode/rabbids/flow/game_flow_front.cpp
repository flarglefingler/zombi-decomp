// The outgame front end's start screen and menu. The screen is the shipped
// HUD_MENU FIRe movie, driven by the DLL's displayStartScreenEvent.

#include "rabbids/flow/game_flow.h"

#include <string>

#include "rabbids/flow/main_menu/menu_input.h"
#include "rabbids/flow/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

#include <cstdio>
#include <cstdlib>

namespace rabbids {


void zd_GameFlow::startScreenEnter() {
    // 0x1019F530 -> 0x101AFF50(0): the menu reset without starting it (on PC with no game manager at
    // the outgame state, player mask 0x180, the two menu displays). The boot reaches this state only
    // when the save manager's machine isn't in its state 6 (0x1019F660); the PC's start screen is
    // otherwise the menu's own (state 5, 0x101AEB30)
    mainMenu_.reset(false);
    if (std::getenv("ZD_FRONT_TRACE")) {
        const PlayerManager* pm = PlayerManager::instance();
        const u32 bank = pm ? pm->localizationMenuBank() : 0;
        std::fprintf(stderr, "front: player manager %s menu bank %08X label %s\n",
                     pm ? "present" : "absent", bank,
                     StringStruct::textOf(bank ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr, 5, 1, -1).c_str());
        if (bank) {
            zd_OBJ* owner = g_ai_EngineInterface->zd_ObjectGet(bank);
            for (i32 rank : {1, 2, 0xB, 0xC, 0xB1, 0xB2, 0x52, 0x63, 0x9D, 0xAB, 0xAC, 0xAE, 0x19, 0x53, 0x54, 0x103, 0x106,
                             0x12, 0x14, 0x25, 0x28, 0xA3, 0xA4, 0xA5, 0xA7, 0xA8, 0xAF, 0xB0, 0x11F, 0x138,
                             0xC7, 0xC8, 0xC5, 0xC6, 0xC1, 0xC2, 0x50, 0x51, 0x4E, 0x4F,
                             0x43, 0x44, 0xB7, 0xB8, 0x45, 0x46, 0xBB, 0xBC, 0xF9, 0xFA, 0xBD, 0xBE, 0x47, 0x48,
                             0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x36, 0x37, 0x38, 0x9E, 0xFF, 0x100, 0x114,
                             0x3A, 0x3B, 0x135, 0x136, 0xB3, 0xB4, 0xF4, 0xFD, 0xF5, 0xFE, 0x3E, 0x3F, 0x6D, 0x6E, 0x40, 0x41})
                std::fprintf(stderr, "front text %03X: %s\n", rank, StringStruct::textOf(owner, 5, rank, 0).c_str());
        }
    }
    // 0x1019F530 sends player 8 and 7 the same three strings. The third
    // comes from TXT rank 5 / TXD rank 0x9D of the PlayerManager's current
    // menu bank. 0x1037B1C4 is the unused TextGet argument; 0x10006150
    // first copies the bank's object into its shared pointer receiver.
    if (g_FIRe_FIRe_Interface) {
        const PlayerManager* pm = PlayerManager::instance();
        const u32 bank = pm ? pm->localizationMenuBank() : 0;
        const std::string prompt = StringStruct::textOf(bank ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr,
                                                        5, 0x9D, 0);
        const char* args[3] = {"1", "0", prompt.c_str()};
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
    // 0x1019F440: the version line ("/S0.5//jxcyc/Ver. %s" with ai::EngineInterface vt+0x70, at
    // (0.5, 0.9), option 0x3727C5AC, viewport 0), then the menu input with no rows: a code 1 or 2
    // posts 0x19. Its timer is a local 0, under the input's 0.05 s, so no code ever comes
    // (docs/known-bugs.md #130). ("Save disabled (...)" is the debug display's, DAT_10397C88: null.)
    if (g_AIFunctionTable && g_ai_EngineInterface) {
        std::u16string line = u"/S0.5//jxcyc/Ver. ";
        for (const char* c = g_ai_EngineInterface->zd_VersionGet(); c && *c; ++c) line += char16_t(u8(*c));
        core::Vec3 at{0.5f, 0.9f, 0.0f};
        g_AIFunctionTable->STR_DisplayViewport_W(line.c_str(), &at, 0x3727C5AC, 0);
    }
    i32 selection = 0;
    f32 timer = 0.0f;
    const i32 code = zd_MenuInputRead(&selection, 0, &timer, false, 0xFFFF);
    if (code == kMenuConfirm || code == kMenuStart) post(0x19);
}

void zd_GameFlow::mainMenuUpdate(f32 dt) {
    // 0x1019E0E0: while no game is chosen (the menu's state 0x1E), the menu's update while the game's
    // window is active (0x10001BB0), the volume (+0x124) muted while it isn't (0x1018EAE0(0)); once
    // one is, and the save manager is idle, the load's mode (0 a new game, 1 a continue, 2 a dead
    // survivor's: 1 + 0x101BD1A0), +0xD8 / +0xD9 cleared, the state and map the menu chose, event 9,
    // (0x10298CC0, the dialogues' HUD texts: [I] not mirrored), +0xD8 from the menu's +0xB4 (0 here);
    // then the menu's overlays (0x101B0190)
    Universe* u = Universe::instance();
    const bool active = !g_io_Interface || g_io_Interface->zd_WindowActive();
    const auto volumeRestore = [&] {
        if (menuVolume_ == -1 || !u) return;
        u->saves().optionIntSet("volume", menuVolume_);
        u->saves().optionsApply();
        menuVolume_ = -1;
    };
    if (!mainMenu_.ready()) {
        if (!active) {
            if (menuVolume_ == -1 && u) {
                menuVolume_ = u->saves().optionInt("volume", 100);
                u->saves().optionIntSet("volume", 0);
                u->saves().optionsApply();
            }
        } else {
            volumeRestore();
            mainMenu_.update(dt);
        }
    } else {
        volumeRestore();
        if (u && !u->saves().busy()) {
            mode_ = mainMenu_.newGame() ? 0 : (u->saves().newCharacter() ? 2 : 1);
            loadFlagD8_ = loadFlagD9_ = false;
            stateToLoad_ = mainMenu_.stateToLoad();
            mapId_ = mainMenu_.mapToLoad();
            post(9);
        }
    }
    mainMenu_.overlayUpdate(dt);
}

void zd_GameFlow::quitToMenu() {
    // 0x101A0760
    post(0x14);
    if (currentIs(kPause)) pauseQuit_ = true;
}

}  // namespace rabbids
