// rabbids' PC menus (GF+0xCC): the loading and saving screens on the HUD_MENU movie (FIRe's player
// 8, its MC_LOADING: the title twice, offset, over the screen's corner) and the saving movie
// (player 9), which the game flow's update shows (0x101A0D00, Rabbids/Flow/GameFlow/game_flow.cpp).
// docs/gameplay/flow/streaming.md, The loading text.

#include "Rabbids/UserInterface/Menus/MainMenu/main_menu.h"

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_list.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

void MainMenu::loadingScreenShow(bool full, const std::string& text) {
    // 0x101A4420. [I] The full screen (the game flow's +0x20: its loading states) first takes the
    // game players' cameras out of the views (the views manager's +0x8C 1, then 2 without 4, each
    // with its layout 0x102DF440) and switches the TV's view off (0x102DF750(0), 0x102E0020:
    // lynutils::DisplayInterface vt+0x40), which the menu's close gives back (0x101A6B30, from the
    // loading's end 0x1019DB40): neither half is mirrored (docs/deviations.md T168)
    // Single player (the game flow's +0x84 without 0x40): the four strings, the last the full
    // screen's (the movie's needBackground: its mc_MenuChoose hidden);
    // [I] the multiplayer's twenty (its players' texts, 0x101A69E0) aren't mirrored, nor is its
    // banner's string (0x102FDC20 into a buffer nothing reads here)
    Universe* u = Universe::instance();
    if (!(u && (u->gameFlow().flags() & GameFlow::kFlagMultiplayer)))
        menuEvent(8, "displayLoadingScreenEvent", {"1", "0", text.c_str(), full ? "1" : "0"});
    menuEvent(9, "displaySavingScreenEvent", {"0"});
}

void MainMenu::savingScreenShow(bool paused, const std::string& text) {
    // 0x101A48B0: with the saving movie running (FIRe vt+0x34(9)) its screen and the loading screen
    // hidden; without it, the text on the loading screen
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire && fire->movieRunGet(9)) {
        menuEvent(9, "displaySavingScreenEvent", {"1", text.c_str(), paused ? "1" : "0"});
        menuEvent(8, "displayLoadingScreenEvent", {"0"});
    } else {
        menuEvent(8, "displayLoadingScreenEvent", {"1", "0", text.c_str(), paused ? "1" : "0"});
    }
}

void MainMenu::loadingScreensHide() {
    // 0x101A6BC0
    menuEvent(8, "displayLoadingScreenEvent", {"0"});
    menuEvent(9, "displaySavingScreenEvent", {"0"});
}

}  // namespace rabbids
