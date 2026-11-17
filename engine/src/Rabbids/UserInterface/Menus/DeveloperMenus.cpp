#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"

#include <array>
#include <cstdio>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Bunnies/EnemyManager.h"

// DeveloperMenus (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   developer_menus.cpp            (no class of its own)
//   debug_input.cpp                (no class of its own)
//   debug_text.cpp                 (no class of its own)
//   cheat_menu.cpp                 (no class of its own)
//   debug_menu.cpp                 (no class of its own)

namespace Rabbids {

namespace {
constexpr u32 kWhite = 0xFFFFFFFF;
constexpr u32 kSelected = 0xFF00FFFF;  // the selected row (cyan)

CheatModes* modes() {
    Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}

const char* onOff(bool on) { return on ? "On" : "Off"; }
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

namespace {
std::array<bool, DebugInput::kCount> g_host{}, g_now{};

// The LyN pad masks (io::Interface vt+0xA4)
constexpr u32 kMask[DebugInput::kCount] = {0x1000, 0x4000, 0x8000, 0x2000, 1, 2, 0x200, 4, 8, 0};
}  // namespace

void DebugInput::hostPress(Button button) { g_host[button] = true; }

void DebugInput::frame() {
    g_now = g_host;
    g_host = {};
    if (!g_io_Interface) return;
    for (i32 pad = 0, n = 7; pad < n; ++pad) {
        if (!g_io_Interface->padExists(pad)) continue;
        for (u8 b = 0; b < kFlyCombo; ++b)  // (the pad's own LB + RB is action 1, read by the controller)
            if (g_io_Interface->padJustPressed(pad, kMask[b])) g_now[b] = true;
    }
}

bool DebugInput::pressed(Button button) { return g_now[button]; }

namespace {
std::vector<DebugTextLine> g_current, g_last;
}

bool DebugText::available() {
    static const bool on =
        Gear::debugFeature(Gear::DebugFeature::Menu) || Gear::debugFeature(Gear::DebugFeature::Displays);
    return on;
}

void DebugText::print(f32 x, f32 y, u32 argb, const std::string& text) {
    if (!available()) return;
    g_current.push_back({x, y, argb, text});
}

void DebugText::beginFrame() {
    g_last.swap(g_current);
    g_current.clear();
}

const std::vector<DebugTextLine>& DebugText::lastFrame() { return g_last; }

namespace {

// 0x101242B0's argument: player 0's puppet of kind 0 (0x102DB320(0): the actor, its +0xBC table's vt+0x94(0)),
// whose ignoring pafs (0x10273FC0) also counts as God Mode
const Puppet* firstPersonPuppet() {
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;
    return actor && actor->puppet() ? actor->puppet()->puppetOfKind(0) : nullptr;
}
}  // namespace

void CheatMenu::start() {
    // 0x10124210 stores the pause menu's context and posts event 7; the page's enter (0x10125260)
    // starts the machine, shows state 6 and turns the Switch Weapons cheat on (+0x106E = 1)
    if (CheatModes* c = modes()) c->switchWeapon = true;
    active_ = true;
    skip_ = true;
    list_.reset(kItems);
    draw();  // (no frame without the page's text)
}

void CheatMenu::stop() {
    active_ = false;
    skip_ = false;
}

void CheatMenu::update() {
    if (!active_) return;
    if (skip_) {
        // (the frame that opened it: the pause menu's update, which opened it, drew its page already)
        skip_ = false;
        return;
    }

    // 0x101244A0: B (0x201) goes back to the pause menu's list (event 6, then 0x10123B10)
    if (DebugInput::pressed(DebugInput::kBack)) {
        // (the function goes on to print the page this frame, 0x101244A0; the pause list's text comes with
        // its state's next update: no frame is left without text)
        draw();
        active_ = false;
        owner_.pause().show();
        owner_.pause().resume();

        return;
    }

    // 0x10124950: down (0x203) and up (0x202)
    if (DebugInput::pressed(DebugInput::kDown)) list_.down();
    if (DebugInput::pressed(DebugInput::kUp)) list_.up();

    // 0x10124E90: A (0x200) changes the selected cheat (0x101250B0)
    if (DebugInput::pressed(DebugInput::kConfirm)) change(list_.selection);
    draw();
}

std::string CheatMenu::label(i32 item) const {
    // 0x10124FE0
    static const char* const names[] = {
        "God Mode",        "Buddha Mode",         "Invisible",        "Fly Mode (with LB + RB)", "Speed Mode",
        "Unlimited Ammo",  "Unlimited Adrenalin", "Switch Weapons",   "Fullfill Fever meter",    "Unlimited Stamina",
        "Weapon XP Level", "DRC Upgrade Level",   "Force Perk Weapon"};

    return item >= 0 && item < kItems ? names[item] : "";
}

std::string CheatMenu::value(i32 item) const {
    // 0x10124BE0
    const CheatModes* c = modes();
    if (!c) return "";

    switch (item) {
        case 0:
            return onOff(cheatProtected(firstPersonPuppet()));  // 0x101242B0
        case 1:
            return onOff(c->buddha);
        case 2:
            return onOff(c->invisible);
        case 3:
            return onOff(c->fly);
        case 4:
            return onOff(c->doubleSpeed);
        case 5:
            return onOff(c->ammoUnlimited);
        case 6:
            return onOff(c->adrenalinUnlimited);
        case 7:
            return onOff(c->switchWeapon);
        case 8:
            return "";
        case 9:
            return onOff(c->staminaUnlimited);
        case 10:
            switch (c->weaponXPLevel) {
                case -1:
                    return "inactive";
                case 0:
                case 1:
                case 2:
                case 3:
                case 4:
                    return "level " + std::to_string(c->weaponXPLevel);
                default:
                    return "level > 4 (weird)";
            }
        case 11:
            switch (c->drcUpgradeLevel) {
                case 0:
                    return "0 : NO DRC";
                case 1:
                    return "1 : basic Sonar (NO Scanner)";
                case 2:
                    return "2 : add basic Scanner";
                case 3:
                    return "3 : add auto Sonar + improved Scanner";
                case 4:
                    return "4 : add decipher black light";
                case 5:
                    return "5 : add door hacking  + high rande scanner";
                case -1: {
                    // "Cheat disabled (level %d)" with the game player's own level (0x1019A070)
                    const PlayerManager* players = PlayerManager::instance();
                    const Player* player = players ? players->player(0) : nullptr;
                    char text[64];

                    std::snprintf(text, sizeof(text), "Cheat disabled (level %d)", player ? player->drcLevel : 0);
                    return text;
                }
                default:
                    return "level not between 0 and 5 (ERROR !!!???)";
            }
        case 12:
            return onOff(c->forcePerk);
        default:
            return "Unknown selection";
    }
}

void CheatMenu::change(i32 item) {
    // 0x101250B0
    CheatModes* c = modes();
    if (!c) return;

    switch (item) {
        case 0:
            c->god = !cheatProtected(firstPersonPuppet());
            break;  // +0x106B = (0x101242B0() == 0)
        case 1:
            c->buddha = !c->buddha;
            break;
        case 2:
            c->invisible = !c->invisible;
            break;
        case 3:
            c->fly = !c->fly;
            break;
        case 4:
            c->doubleSpeed = !c->doubleSpeed;
            break;
        case 5:
            c->ammoUnlimited = !c->ammoUnlimited;
            break;
        case 6:
            c->adrenalinUnlimited = !c->adrenalinUnlimited;
            break;
        case 7:
            c->switchWeapon = !c->switchWeapon;
            break;
        case 9:
            c->staminaUnlimited = !c->staminaUnlimited;
            break;
        case 10:
            c->weaponXPLevel = (c->weaponXPLevel + 2) % 6 - 1;
            break;  // -1, 0..4
        case 11:
            // +0x107C + 1, past 5 back to -1; 0x10124250 stores it and 0x1019A390 re-tells the GamePad's
            // applications (which read the player's own level)
            c->drcUpgradeLevel = c->drcUpgradeLevel + 1 > 5 ? -1 : c->drcUpgradeLevel + 1;
            break;
        case 12:
            c->forcePerk = !c->forcePerk;
            break;
        default:
            break;  // 8 (Fullfill Fever meter) has no case
    }
}

void CheatMenu::draw() const {
    // 0x101244A0: the title; 0x101248A0: the footer; 0x101246B0: the rows from y = 0.3, 0.04 apart, the
    // label at x = 0.2, the value at x = 0.6, a marker column at x = 0.9
    DebugText::print(0.5f, 0.05f, kWhite, "Pause");
    DebugText::print(0.5f, 0.15f, kWhite, "CHEAT");
    DebugText::print(0.1f, 0.9f, kWhite, "Exit (Back & A)");
    DebugText::print(0.6f, 0.9f, kWhite, "Confirm (A)");
    DebugText::print(0.8f, 0.9f, kWhite, "Change (B)");
    f32 y = 0.3f;
    for (i32 item = list_.first; item < list_.count; ++item, y += 0.04f) {
        const bool selected = item == list_.selection;
        DebugText::print(0.9f, y, kWhite, " |");
        if (selected) DebugText::print(0.9f, y, kWhite, "O");
        DebugText::print(0.2f, y, selected ? kSelected : kWhite, label(item));
        DebugText::print(0.6f, y, selected ? kSelected : kWhite, value(item));
    }
}

namespace {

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

}  // namespace Rabbids
