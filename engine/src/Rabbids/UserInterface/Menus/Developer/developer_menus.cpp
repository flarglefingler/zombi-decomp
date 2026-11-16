#include "Rabbids/UserInterface/Menus/Developer/developer_menus.h"

#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
constexpr u32 kWhite = 0xFFFFFFFF;
constexpr u32 kSelected = 0xFF00FFFF;  // the selected row (cyan)
}  // namespace

void DeveloperMenus::update(f32 dt) {
    (void)dt;

    // 0x1018DE90: +0x38 (0x10122AC0), +0x3C (0x10124030), +0x40 (0x10122AC0)
    if (!active()) return;
    debug_.update();
    pause_.update();
    cheat_.update();

    // (0x10124030's last lines, run by the pause menu's machine whichever page holds the screen)
    pause_.actionSetKeep();
}

void DeveloperMenus::open() {
    // 0x1019D010's call: 0x10123B10(player 0, save the action set)
    pause_.show();
}

void DeveloperMenus::close() {
    // 0x1019D060's: the pause menu hidden (0x10123BA0), the Debug and Cheat menus told to stop (their
    // event 6, 0x10124240)
    pause_.hide();
    debug_.stop();
    cheat_.stop();
}

void PauseDebugMenu::show() {
    // 0x10123B10: the player's actor, its controller, its pad and the controller's action set saved
    // (+0x4C, on the first show); then the machine's event 8 -> state 6, the list
    if (!active_) {
        if (PlayerManager* controller = PlayerManager::instance()) {
            savedActionSet_ = controller->actionSet();  // +0x4C (0x10123B10, on the first show)
            controller->actionSetSet(kPagesActionSet);  // 0x10124030 sets it each frame from here
        }
    }

    active_ = true;
    suspended_ = false;
    page_ = kList;
    list_.reset(5);
}

void PauseDebugMenu::hide() {
    // 0x10123BA0: the selection back at 0, the controller's action set restored
    if (active_)
        if (PlayerManager* controller = PlayerManager::instance()) controller->actionSetSet(savedActionSet_);
    active_ = false;
    suspended_ = false;
    list_.selection = 0;
}

void PauseDebugMenu::actionSetKeep() {
    // 0x10124030: with the context held (+0x30 != 0), 0x10196A90(2): a change tells every binding
    if (!active_) return;
    if (PlayerManager* controller = PlayerManager::instance()) controller->actionSetSet(kPagesActionSet);
}

void PauseDebugMenu::update() {
    if (!active_ || suspended_) return;

    // 0x101236F0: down and up move the selection (0x203 / 0x202)
    if (DebugInput::pressed(DebugInput::kDown)) list_.down();
    if (DebugInput::pressed(DebugInput::kUp)) list_.up();
    if (page_ == kOptions && DebugInput::pressed(DebugInput::kBack)) {
        // 0x10123390: B (0x201) leaves OPTIONS for the list (event 8)
        page_ = kList;
        list_.reset(5);
        draw(page_);

        return;
    }

    if (DebugInput::pressed(DebugInput::kConfirm)) confirm(page_, list_.selection);  // 0x101239A0
    if (active_ && !suspended_) draw(page_);
}

std::string PauseDebugMenu::label(Page page, i32 item) const {
    // 0x10123C20
    if (page == kList) {
        static const char* const names[] = {"Resume", "Options", "Debug", "Cheat", "Restart"};
        return item >= 0 && item < 5 ? names[item] : "";
    }

    switch (item) {
        case 0:
            return "Inverse Aim";
        case 1:
            return "Pad type : X360";  // 0x102DB2E0(0): the pad type of player 0; [I] the X360 pad
        case 2:
            return "BAD TARGET !!!";   // the GamePad's display target (0x10024240(0)): none on PC
        case 3:
            return forceUseDrc_ ? "Force use DRC : YES" : "Force use DRC : NO";
        case 4:
            return "Use gyroscope : NO";  // the pad's +0x33A8 bit 0
        case 5:
            return "Language";
        default:
            return "";
    }
}

void PauseDebugMenu::confirm(Page page, i32 item) {
    // 0x10123DD0
    GameFlow* flow = GameFlow::instance();
    if (page == kList) {
        switch (item) {
            case 0:  // RESUME: the game flow's event 0x13
                if (flow) flow->post(0x13);
                break;
            case 1:  // OPTIONS: event 6 -> state 7
                page_ = kOptions;
                list_.reset(6);
                break;
            case 2:  // DEBUG: events 9 and 0xB, 0x10123070: the Debug menu has the screen
                suspended_ = true;
                owner_.debug().start();
                break;
            case 3:  // CHEAT: events 10 and 0xB, 0x10123040
                suspended_ = true;
                owner_.cheat().start();
                break;
            case 4:  // RESTART (0x10123C00): GF+0xD8 = 0, +0xD9 = 1 and the world reinit
                if (flow) flow->debugRestart();
                break;
        }

        return;
    }

    // OPTIONS: only the DRC switch has a state to flip here (the pad type, the display target and the
    // gyroscope are the GamePad's: 0x102D8880, 0x102DF440, the pad object's +0x33A8)
    if (item == 3) forceUseDrc_ = !forceUseDrc_;
}

void PauseDebugMenu::draw(Page page) const {
    // 0x101230A0 / 0x10123390: the title, the footer, the rows
    if (page == kList) {
        DebugText::print(0.5f, 0.15f, kWhite, "PAUSE");
    } else {
        DebugText::print(0.5f, 0.05f, kWhite, "Pause");
        DebugText::print(0.5f, 0.15f, kWhite, "OPTIONS");
    }

    // 0x10123620: "Exit (Back & B)", "Confirm (A)" and, with the list, "Leave (Start)" ("Back (B)")
    DebugText::print(0.1f, 0.9f, kWhite, "Exit (Back & B)");
    DebugText::print(0.6f, 0.9f, kWhite, "Confirm (A)");
    DebugText::print(0.8f, 0.9f, kWhite, page == kList ? "Leave (Start)" : "Back (B)");

    // 0x10123510: the rows from y = 0.3, 0.08 apart
    f32 y = 0.3f;
    for (i32 item = list_.first; item < list_.count; ++item, y += 0.08f)
        DebugText::print(0.4f, y, item == list_.selection ? kSelected : kWhite, label(page, item));
}

}  // namespace rabbids
