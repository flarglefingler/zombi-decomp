// The outgame front end's start screen and menu. The screen is the shipped
// HUD_MENU FIRe movie, driven by the DLL's displayStartScreenEvent.

#include "rabbids/dialog/dialog_manager.h"
#include "rabbids/flow/game_flow.h"

#include <string>

#include "rabbids/flow/main_menu/menu_input.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {


void zd_GameFlow::startScreenEnter() {
    // 0x1019F530 -> 0x101AFF50(0): the menu reset without starting it (on PC with no game manager at
    // the outgame state, player mask 0x180, the two menu displays). The boot reaches this state only
    // when the save manager's machine isn't in its state 6 (0x1019F660); the PC's start screen is
    // otherwise the menu's own (state 5, 0x101AEB30)
    mainMenu_.reset(false);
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
    // the dialogues ended (0x10298CC0), +0xD8 from the menu's +0xB4 (0 here);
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
            loadFlagD8_ = mainMenu_.developerList();  // +0xD8 from the menu's +0xB4 (the map launcher's)
            loadFlagD9_ = false;
            stateToLoad_ = mainMenu_.stateToLoad();
            mapId_ = mainMenu_.mapToLoad();
            post(9);
            if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();  // 0x10298CC0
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
