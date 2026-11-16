// Campaign credits and the ending's M17 handoff (0x1019E6B0 / 0x1019E7F0 / 0x1019E560).
#include "Rabbids/Flow/GameFlow/game_flow.h"

#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_list.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_input.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/fire_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void GameFlow::launchCredits() {
    // 0x10020F00, called by the ending cinematic's Exec_LaunchCredits.
    flags_ |= 0x8000;
    post(0x1B);
}

void GameFlow::creditsEnter() {
    // 0x1019E6B0: the same shipped presentation as menu credits, with the world paused.
    const SaveManager& saves = Universe::instance()->saves();
    const i32 language = saves.running().languageText;
    const char* japanese = language == 0x1A || language == 7 ? "1" : "0";

    creditsEnding_ = false;
    creditsFinished_ = 0;
    creditsTime_ = 0;
    menuEvent(7, "displayCreditsEvent", {"1", japanese, "0"});
    const std::string title = menuText(0x52);
    menuEvent(8, "displayCreditsEvent", {"1", "4", title.c_str(), japanese, "7500"});
    mainMenu_.creditsMusicSet(true);
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
}

void GameFlow::creditsExit() {
    // 0x1019E7F0
    menuEvent(8, "displayCreditsEvent", {"0"});
    menuEvent(7, "displayCreditsEvent", {"0"});
    mainMenu_.creditsMusicSet(false);
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
}

void GameFlow::creditsUpdate(f32 dt) {
    // 0x1019E560: completion consumes a one-shot FIRe command. The countdown subtracts
    // GameFlow's existing +0x94 clock, not dt or a new credits clock.
    if (FireManager* fire = FireManager::instance())
        if (fire->commandGet("CreditsFinished") != 0) ++creditsFinished_;
    if (creditsFinished_ == 1) {
        creditsEnding_ = true;
        creditsFinished_ = 0;
        creditsTime_ = 500;
    }

    bool done = creditsEnding_ && creditsTime_ <= 0;
    if (creditsEnding_ && creditsTime_ > 0) creditsTime_ -= clock_;
    bool confirm = slotKeyJustPressed(0x65, false) || slotKeyJustPressed(0x63, false);
    if (g_io_Interface)
        for (i32 pad = 0; pad < 4; ++pad)
            confirm = confirm || (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
                                  g_io_Interface->padJustPressed(pad, 1));
    if (done || confirm) {
        if (!(flags_ & 0x8000))
            quitToMenu();
        else {
            flags_ &= ~0x8000u;
            Universe::instance()->saves().snapshot();
            levelChange(0xADD19E04, 10, 7, true);
            if (DialogManager* dialog = DialogManager::instance()) dialog->cineEnd();  // 0x10298CC0
        }
    }

    mainMenu_.overlayUpdate(dt);  // 0x101B0190
}
}  // namespace rabbids
