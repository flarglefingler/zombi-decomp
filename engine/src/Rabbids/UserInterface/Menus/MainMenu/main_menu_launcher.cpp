// The developer's level list, the menu machine's state 0xA (enter 0x101ACAA0, exit 0x101ACC20,
// update 0x101AC930; its list 0x101AC7D0): the top menu's MAP LAUNCHER row (action 4, shown only with
// the Universe's +0x113A, which nothing in retail sets) lists the Universe's m_missionList, the 26
// rabbids::mapLauncherParams {m_wogKey, m_wogName} of rabbids_Universe.reflx, and loads the chosen
// level state as a new session. ZD_MAP_LAUNCHER=1 (or ZD_DEBUG=launcher) sets +0x113A.
#include <array>
#include <cstring>

#include "Rabbids/UserInterface/Menus/MainMenu/main_menu.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_input.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_list.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

namespace {
const std::vector<Universe::MapLauncherEntry>& entries() {
    static const std::vector<Universe::MapLauncherEntry> none;
    const Universe* universe = Universe::instance();
    return universe ? universe->mapLauncherList() : none;
}
}  // namespace

void MainMenu::mapLauncherShow() {
    // 0x101AC7D0 -> 0x10008490(names, count, selection, &start, ...): the start row scrolled to keep the
    // selection in view, the eight rows from it and the footer BACK-style pair "Previous" / "Load"
    const std::vector<Universe::MapLauncherEntry>& list = entries();
    const u32 count = u32(list.size());
    const u32 selection = u32(selection_);
    u32 start = launcherStart_;

    if (start == 0 || start < selection) {
        if (count > 7 && count - 7 > start && start + 6 <= selection) {
            start = selection < count - 1 ? selection - 5 : count - 7;
            launcherStart_ = start;
        }
    } else if (selection == 0) {
        launcherStart_ = start = 0;
    } else {
        launcherStart_ = start = selection - 1;
    }

    std::array<std::string, 21> a{};
    a[0] = "1";
    a[1] = std::to_string(i32(selection - start) + 1);
    a[2] = "0";
    a[3] = "0";
    a[4] = "0";  // 0x102DC9D0(0): the online (Uplay) menu skin
    for (u32 j = 0; j < 8; ++j)
        if (start + j < count) a[6 + j] = list[start + j].name;  // "%s" (0x10319798)
    a[14] = "4";
    a[15] = "Previous";
    a[16] = "5";
    a[17] = "Load";
    a[18] = "10";
    a[19] = "";
    a[20] = "0";
    std::array<const char*, 21> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->eventCall(8, "displaySoloMultiEvent", 21, argv.data());
    menuEvent(7, "displaySoloMultiDRCEvent", {"1", "0"});
    menuEvent(8, "hideMultiplayerElementsEvent", {});
    menuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::mapLauncherEnter() {
    // 0x101ACAA0: the selection, the start row and the input's timer cleared, the list shown
    selection_ = 0;
    launcherStart_ = 0;
    timer_ = 0;
    mapLauncherShow();
}

void MainMenu::mapLauncherUpdate() {
    // 0x101AC930
    const i32 count = i32(entries().size());
    const i32 code = menuInputRead(&selection_, u32(count), &timer_, false, 0xFFFF);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart: {
            menuSound(2);
            if (selection_ < 0 || selection_ >= count) return;
            const Universe::MapLauncherEntry& entry = entries()[size_t(selection_)];

            // The name holds "M0" or "M1" (every shipped entry does) -> a single-player start; else the
            // versus flag (GF+0x84 bit 6) would be set. 0x101AFEE0(&{wogKey}, 0, versus, !versus): the state
            // to load (+0xA8), no map (+0xAC), the flag, and +0xB4 = the developer's list
            const bool versus =
                entry.name.find("M0") == std::string::npos && entry.name.find("M1") == std::string::npos;
            stateToLoad_ = entry.wogKey;
            mapToLoad_ = 0;
            if (GameFlow* flow = GameFlow::instance()) flow->flagsSet(GameFlow::kFlagMultiplayer, versus);
            developerList_ = !versus;
            machine_.post(6);  // -> 0x1D, a game chosen

            break;
        }
        case kMenuBack:
            // The top menu again after the transition (event 7, 0.7 s), its frame shown (0x101AFAD0(-1))
            menuSound(3);
            transitionQueue(7, 0.7f, -1);
            break;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            menuSound(0);
            mapLauncherShow();
            break;
        default:
            break;
    }
}

}  // namespace rabbids
