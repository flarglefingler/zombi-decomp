#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_text.h"
#include "Rabbids/UserInterface/Menus/Developer/developer_menus.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/enemy_manager.h"

namespace rabbids {

namespace {
constexpr u32 kWhite = 0xFFFFFFFF;
constexpr u32 kSelected = 0xFF00FFFF;

CheatModes* modes() {
    Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}

const char* onOff(bool on) { return on ? "On" : "Off"; }

// 0x101220E0: the difficulty's name
const char* levelName(i32 level) { return level == 1 ? "Easy" : level == 2 ? "Medium" : "Hard"; }
}  // namespace

void DebugMenu::start() {
    // 0x10124210 on this menu: the context stored, event 7 posted -> the page's enter
    active_ = true;
    enter(kTop);  // (updated before the pause menu: its opening press is over by its next update)
    draw();  // (no frame without the page's text)
}

void DebugMenu::stop() { active_ = false; }

i32 DebugMenu::itemCount(Page page) {
    // 0x10121F00 .. 0x10122110's thunks (the pages' enter): the item counts
    switch (page) {
        case kTop:
            return 5;
        case kGeneral:
            return 8;
        case kDifficulty:
            return 3;
        case kDisplay:
            return 10;
        case kTracking:
            return 3;
        case kAiDirector:
            return 3;
    }

    return 0;
}

void DebugMenu::enter(Page page) {
    page_ = page;
    list_.reset(itemCount(page));
}

void DebugMenu::back() {
    // 0x10121C60 (the top page) -> the pause menu's list again (event 6, then 0x10123B10); the other
    // pages (0x10120FB0 ...) post event 7: back to the top page
    if (page_ == kTop) {
        active_ = false;
        owner_.pause().show();
        owner_.pause().resume();
        return;
    }

    enter(kTop);
}

void DebugMenu::update() {
    if (!active_) return;

    // 0x10122490 / 0x10122110: A (pad mask 1) confirms, down 0x4000 / up 0x1000 move; B (2) goes back
    if (DebugInput::pressed(DebugInput::kBack)) {
        back();
        if (!active_) return;
    } else {
        if (DebugInput::pressed(DebugInput::kDown)) list_.down();
        if (DebugInput::pressed(DebugInput::kUp)) list_.up();
        if (DebugInput::pressed(DebugInput::kConfirm)) pick(page_, list_.selection);
    }

    draw();
}

std::string DebugMenu::label(Page page, i32 item) const {
    // 0x10122500
    switch (page) {
        case kTop: {
            static const char* const names[] = {"General", "Difficulty", "Display", "Tracking", "Ai Director"};
            return item >= 0 && item < 5 ? names[item] : "";
        }
        case kGeneral: {
            static const char* const names[] = {"Re-init Map",
                                                "Kill All Bunnies",
                                                "Allow Bonus",
                                                "Activate RTS",
                                                "Unlock all (game completed)",
                                                "Force Game Over",
                                                "Start AutoTest (unavailable)",
                                                "Can spray paint offline"};

            return item >= 0 && item < 8 ? names[item] : "";
        }
        case kDifficulty: {
            static const char* const names[] = {"Difficulty Min", "Difficulty Max", "Player Level"};
            return item >= 0 && item < 3 ? names[item] : "";
        }
        case kDisplay: {
            static const char* const names[] = {"Display Debug Help",
                                                "Display HUD",
                                                "Display DRC Viewport",
                                                "Display 3Cs Look-at HUD",
                                                "Display 3Cs Pad Motion info HUD",
                                                "Display Mapping",
                                                "Display Weapons XP",
                                                "Display DRC Touch",
                                                "Display Score updates",
                                                "Display Enemy Count"};

            return item >= 0 && item < 10 ? names[item] : "";
        }
        case kTracking: {
            if (item == 0) return "Curves";
            if (item == 1) return "Statistics";
            if (item == 2) return animTracker() ? "Anim [X]" : "Anim [ ]";
            return "";
        }
        case kAiDirector: {
            static const char* const names[] = {"Display notes", "Force Init Level", "Difficulty Max"};
            return item >= 0 && item < 3 ? names[item] : "";
        }
    }

    return "";
}

bool DebugMenu::animTracker() const {
    const CheatModes* c = modes();
    return c && c->animTracker;
}

std::string DebugMenu::value(Page page, i32 item) const {
    // 0x101221C0
    const CheatModes* c = modes();
    const GameFlow* flow = GameFlow::instance();
    if (!c) return "";
    if (page == kGeneral) {
        switch (item) {
            case 2:
                return onOff(c->allowBonus);
            case 3:
                return onOff(flow && (flow->flags() & GameFlow::kFlagMultiplayer));  // GF+0x84 bit 6
            case 4:
                return "Unavailable";
            case 7:
                return onOff(c->sprayPaintOffline);
            default:
                return "";
        }
    }

    if (page == kDisplay) {
        switch (item) {
            case 0:
                return onOff(c->feedbackDisplay);
            case 1:
                return onOff(c->hudDisplay);
            case 2:
                return onOff(c->drcDisplay);
            case 3:
                return onOff(c->lookAtHud);
            case 4:
                return onOff(c->padMotionInfo);
            case 5:
                return c->displayedMapping > 0x7F ? "Off" : "On";  // (the byte's sign)
            case 6:
                return onOff(c->weaponsXP);
            case 7:
                return onOff(c->drcTouch);
            case 8:
                return onOff(c->scoreUpdates);
            case 9:
                return onOff(c->enemyCount);
            default:
                return "";
        }
    }

    if (page == kAiDirector) {
        // The AI manager's +0x60 (the AIDirector): +0x27C, +0x27D through 0x101220E0, and the third row's
        // 0x1029B3A0 (its tuning's +0x398 / +0x39C against its +0x264, which start() zeroes; the tuning is
        // the data's and the director isn't mirrored: [I] "Medium", docs/deviations.md T346)
        switch (item) {
            case 0:
                return onOff(displayNotes_);
            case 1:
                return levelName(forceInitLevel_);
            case 2:
                return levelName(2);
            default:
                return "";
        }
    }

    return "";
}

void DebugMenu::pick(Page page, i32 item) {
    // 0x10122740
    CheatModes* c = modes();
    GameFlow* flow = GameFlow::instance();
    if (!c) return;
    switch (page) {
        case kTop:
            // events 8, 9, 10, 0xB, 0xF -> the pages
            switch (item) {
                case 0:
                    enter(kGeneral);
                    break;
                case 1:
                    enter(kDifficulty);
                    break;
                case 2:
                    enter(kDisplay);
                    break;
                case 3:
                    enter(kTracking);
                    break;
                case 4:
                    enter(kAiDirector);
                    break;
            }

            break;
        case kGeneral:
            switch (item) {
                case 0:
                    g_AIFunctionTable->WOR_Reinit();
                    break;  // the world's reinit
                case 1:
                    // FUN_1002FC90 (the AI manager's +0x54) and 0x102928A0: every registered enemy's object
                    // is asked to be destroyed
                    if (EnemyManager* enemies = EnemyManager::instance())
                        for (const EnemyManager::Enemy& enemy : enemies->alive())
                            if (enemy.object) g_AIFunctionTable->OBJ_DestroyRequest(enemy.object);

                    break;
                case 2:
                    c->allowBonus = !c->allowBonus;
                    break;
                case 3:
                    // 0x10122A90: GF+0x84 ^= 0x40 (the versus flag), then the world's reinit
                    if (flow) flow->flagsToggle(GameFlow::kFlagMultiplayer);
                    g_AIFunctionTable->WOR_Reinit();
                    break;
                case 5:
                    if (flow) flow->post(0x15);
                    break;  // 0x1019F8B0: the game flow's event 0x15 (game over)
                case 7:
                    c->sprayPaintOffline = !c->sprayPaintOffline;
                    break;
                default:
                    break;  // 4 (no case), 6 (AutoTest: unavailable)
            }

            break;
        case kDisplay:
            switch (item) {
                case 0:
                    c->feedbackDisplay = !c->feedbackDisplay;
                    break;
                case 1:
                    c->hudDisplay = !c->hudDisplay;
                    break;
                case 2:
                    c->drcDisplay = !c->drcDisplay;
                    break;
                case 3:
                    c->lookAtHud = !c->lookAtHud;
                    break;
                case 4:
                    c->padMotionInfo = !c->padMotionInfo;
                    break;
                case 5:
                    c->displayedMapping = c->displayedMapping > 0x7F ? 0 : 0xFF;
                    break;
                case 6:
                    c->weaponsXP = !c->weaponsXP;
                    break;
                case 7:
                    c->drcTouch = !c->drcTouch;
                    break;
                case 8:
                    // (no break in the DLL: Display Score updates flips +0x108B and then falls into the next
                    // case, which flips Display Enemy Count, +0x1080, too)
                    c->scoreUpdates = !c->scoreUpdates;
                    c->enemyCount = !c->enemyCount;

                    break;
                case 9:
                    c->enemyCount = !c->enemyCount;
                    break;
            }

            break;
        case kTracking:
            // Curves / Statistics post the events that open the tracking graphs (0x1028B6B0 ...: not
            // mirrored); Anim toggles +0x108A
            if (item == 2) c->animTracker = !c->animTracker;
            break;
        case kAiDirector:
            // 0x10122740's case 0xF: item 0 flips +0x27C ((v + 1) & 0x80000001: 0 or 1); item 1 steps +0x27D
            // through 1 Easy, 2 Medium, 3 Hard (v % 3 + 1: from the constructor's 100 it goes to 2); item 2 has
            // no case
            if (item == 0) displayNotes_ = !displayNotes_;
            if (item == 1) forceInitLevel_ = u8(forceInitLevel_ % 3 + 1);

            break;
        case kDifficulty:
            // No case in 0x10122740
            break;
    }
}

void DebugMenu::draw() const {
    // 0x10121C60 / 0x10120FB0 ...: the header ("Pause" over DEBUG, "Pause -> Debug" over the other
    // pages), the rows (0x10121F20: label at x = 0.2, value at x = 0.6, from y = 0.3, 0.06 apart),
    // the footer (0x10122030)
    if (page_ == kTop) {
        DebugText::print(0.5f, 0.05f, kWhite, "Pause");
        DebugText::print(0.5f, 0.15f, kWhite, "DEBUG");
    } else {
        DebugText::print(0.5f, 0.05f, kWhite, "Pause -> Debug");
        const char* title = page_ == kGeneral      ? "GENERAL"
                            : page_ == kDifficulty ? "DIFFICULTY"
                            : page_ == kDisplay    ? "DISPLAY"
                            : page_ == kTracking   ? "TRACKING"
                                                   : "DIFFICULTY";

        DebugText::print(0.5f, 0.15f, kWhite, title);
    }

    DebugText::print(0.1f, 0.9f, kWhite, "Exit (Back & B)");
    DebugText::print(0.6f, 0.9f, kWhite, "Confirm (A)");
    DebugText::print(0.8f, 0.9f, kWhite, "Back (B)");
    f32 y = 0.3f;
    for (i32 item = list_.first; item < list_.count; ++item, y += 0.06f) {
        const bool selected = item == list_.selection;
        DebugText::print(0.2f, y, selected ? kSelected : kWhite, label(page_, item));
        DebugText::print(0.6f, y, kWhite, value(page_, item));
    }
}

}  // namespace rabbids
