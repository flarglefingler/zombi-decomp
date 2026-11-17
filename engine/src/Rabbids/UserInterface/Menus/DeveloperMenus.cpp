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

// DeveloperMenus (source): the DLL's developer menus and the debug text they draw with. Only shown with ZD_DEBUG=menu
// (docs/debug_features.md, 1).
//   DeveloperMenus   opens, updates and closes the three menus together (BasicGlobal +0x38, +0x3C, +0x40)
//   PauseDebugMenu   the pause menu: RESUME, OPTIONS, DEBUG, CHEAT, RESTART, and the OPTIONS page
//   DebugMenu        the DEBUG pages: top, General, Difficulty, Display, Tracking, Ai Director
//   CheatMenu        the CHEAT page: thirteen cheat toggles and levels
//   DebugInput       the buttons the pages read (the pads' LyN masks and the host's keys)
//   DebugText        the lines of text the pages print, drawn by the host over the frame
// Was: developer_menus.cpp, debug_input.cpp, debug_text.cpp, cheat_menu.cpp, debug_menu.cpp (each part below keeps its
// own comments, addresses and markers; docs/after-finishing/target-structure.csv).

namespace Rabbids {

namespace {

// ARGB colours of the printed rows
constexpr u32 kWhite = 0xFFFFFFFF;
constexpr u32 kSelected = 0xFF00FFFF;  // the selected row (cyan)

// Where the pages print (fractions of the screen: x across, y down). The title, the header above it and the
// footer's three buttons are the same on every page
constexpr f32 kTitleX = 0.5f;
constexpr f32 kHeaderY = 0.05f;  // "Pause" or "Pause -> Debug"
constexpr f32 kTitleY = 0.15f;   // the page's name
constexpr f32 kFooterY = 0.9f;
constexpr f32 kFooterExitX = 0.1f;
constexpr f32 kFooterConfirmX = 0.6f;
constexpr f32 kFooterBackX = 0.8f;
constexpr f32 kRowsTopY = 0.3f;  // the first row of every page

// Row spacing and columns of each menu
constexpr f32 kPauseRowX = 0.4f;
constexpr f32 kPauseRowSpacing = 0.08f;
constexpr f32 kCheatRowSpacing = 0.04f;
constexpr f32 kDebugRowSpacing = 0.06f;
constexpr f32 kLabelX = 0.2f;   // the Cheat and Debug pages' label column
constexpr f32 kValueX = 0.6f;   // and their value column
constexpr f32 kMarkerX = 0.9f;  // the Cheat page's marker column

// The pause menu's rows (0x10123C20): the list, then the OPTIONS page
enum PauseItem : i32 {
    kPauseItemResume,
    kPauseItemOptions,
    kPauseItemDebug,
    kPauseItemCheat,
    kPauseItemRestart,
    kPauseItemCount
};

enum OptionsItem : i32 {
    kOptionsItemInverseAim,
    kOptionsItemPadType,
    kOptionsItemDisplayTarget,
    kOptionsItemForceUseDrc,
    kOptionsItemGyroscope,
    kOptionsItemLanguage,
    kOptionsItemCount
};

// The Cheat page's rows (0x10124FE0), kItems in the class
enum CheatItem : i32 {
    kCheatItemGodMode,
    kCheatItemBuddhaMode,
    kCheatItemInvisible,
    kCheatItemFlyMode,
    kCheatItemSpeedMode,
    kCheatItemUnlimitedAmmo,
    kCheatItemUnlimitedAdrenalin,
    kCheatItemSwitchWeapons,
    kCheatItemFullfillFeverMeter,
    kCheatItemUnlimitedStamina,
    kCheatItemWeaponXpLevel,
    kCheatItemDrcUpgradeLevel,
    kCheatItemForcePerkWeapon
};

// The Debug pages' rows (0x10122500): the top page, then each page
enum TopItem : i32 {
    kTopItemGeneral,
    kTopItemDifficulty,
    kTopItemDisplay,
    kTopItemTracking,
    kTopItemAiDirector,
    kTopItemCount
};

enum GeneralItem : i32 {
    kGeneralItemReinitMap,
    kGeneralItemKillAllBunnies,
    kGeneralItemAllowBonus,
    kGeneralItemActivateRts,
    kGeneralItemUnlockAll,
    kGeneralItemForceGameOver,
    kGeneralItemStartAutoTest,
    kGeneralItemSprayPaintOffline,
    kGeneralItemCount
};

constexpr i32 kDifficultyItemCount = 3;  // Difficulty Min, Difficulty Max, Player Level (no case in 0x10122740)

enum DisplayItem : i32 {
    kDisplayItemDebugHelp,
    kDisplayItemHud,
    kDisplayItemDrcViewport,
    kDisplayItemLookAtHud,
    kDisplayItemPadMotionInfo,
    kDisplayItemMapping,
    kDisplayItemWeaponsXp,
    kDisplayItemDrcTouch,
    kDisplayItemScoreUpdates,
    kDisplayItemEnemyCount,
    kDisplayItemCount
};

enum TrackingItem : i32 { kTrackingItemCurves, kTrackingItemStatistics, kTrackingItemAnim, kTrackingItemCount };

enum AiDirectorItem : i32 {
    kAiDirectorItemDisplayNotes,
    kAiDirectorItemForceInitLevel,
    kAiDirectorItemDifficultyMax,
    kAiDirectorItemCount
};

// The Cheat page's levels
constexpr i32 kWeaponXpStateCount = 6;  // inactive (-1) and the levels 0..4
constexpr i32 kDrcUpgradeMaxLevel = 5;  // past it the cheat goes back to inactive (-1)

// The Display Mapping flag is a byte whose sign says off: 0x80 and up (CheatModes::kDisplayedMappingOff is 0xFF)
constexpr i32 kDisplayedMappingLastOn = 0x7F;

// The difficulty names the Ai Director rows show (0x101220E0: 1 Easy, 2 Medium, any other Hard) and the
// Force Init Level's cycle (v % 3 + 1)
constexpr i32 kDifficultyEasy = 1;
constexpr i32 kDifficultyMedium = 2;
constexpr i32 kDifficultyLevelCycle = 3;

// The game flow's events the pause and Debug pages post
constexpr i32 kEventResume = GameFlow::kEventResume;   // 0x13: back to play
constexpr i32 kEventGameOver = GameFlow::kEventDeath;  // 0x15: game over (0x1019F8B0)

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
    list_.reset(kPauseItemCount);
}

void PauseDebugMenu::hide() {
    // 0x10123BA0: the selection back at 0, the controller's action set restored
    if (active_) {
        if (PlayerManager* controller = PlayerManager::instance()) controller->actionSetSet(savedActionSet_);
    }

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
        list_.reset(kPauseItemCount);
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
        return item >= 0 && item < kPauseItemCount ? names[item] : "";
    }

    switch (item) {
        case kOptionsItemInverseAim:
            return "Inverse Aim";
        case kOptionsItemPadType:
            return "Pad type : X360";  // 0x102DB2E0(0): the pad type of player 0; [I] the X360 pad
        case kOptionsItemDisplayTarget:
            return "BAD TARGET !!!";  // the GamePad's display target (0x10024240(0)): none on PC
        case kOptionsItemForceUseDrc:
            return forceUseDrc_ ? "Force use DRC : YES" : "Force use DRC : NO";
        case kOptionsItemGyroscope:
            return "Use gyroscope : NO";  // the pad's +0x33A8 bit 0
        case kOptionsItemLanguage:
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
            case kPauseItemResume:  // RESUME: the game flow's event 0x13
                if (flow) flow->post(kEventResume);
                break;
            case kPauseItemOptions:  // OPTIONS: event 6 -> state 7
                page_ = kOptions;
                list_.reset(kOptionsItemCount);
                break;
            case kPauseItemDebug:  // DEBUG: events 9 and 0xB, 0x10123070: the Debug menu has the screen
                suspended_ = true;
                owner_.debug().start();
                break;
            case kPauseItemCheat:  // CHEAT: events 10 and 0xB, 0x10123040
                suspended_ = true;
                owner_.cheat().start();
                break;
            case kPauseItemRestart:  // RESTART (0x10123C00): GF+0xD8 = 0, +0xD9 = 1 and the world reinit
                if (flow) flow->debugRestart();
                break;
        }

        return;
    }

    // OPTIONS: only the DRC switch has a state to flip here (the pad type, the display target and the
    // gyroscope are the GamePad's: 0x102D8880, 0x102DF440, the pad object's +0x33A8)
    if (item == kOptionsItemForceUseDrc) forceUseDrc_ = !forceUseDrc_;
}

void PauseDebugMenu::draw(Page page) const {
    // 0x101230A0 / 0x10123390: the title, the footer, the rows
    if (page == kList) {
        DebugText::print(kTitleX, kTitleY, kWhite, "PAUSE");
    } else {
        DebugText::print(kTitleX, kHeaderY, kWhite, "Pause");
        DebugText::print(kTitleX, kTitleY, kWhite, "OPTIONS");
    }

    // 0x10123620: "Exit (Back & B)", "Confirm (A)" and, with the list, "Leave (Start)" ("Back (B)")
    DebugText::print(kFooterExitX, kFooterY, kWhite, "Exit (Back & B)");
    DebugText::print(kFooterConfirmX, kFooterY, kWhite, "Confirm (A)");
    DebugText::print(kFooterBackX, kFooterY, kWhite, page == kList ? "Leave (Start)" : "Back (B)");

    // 0x10123510: the rows from y = 0.3, 0.08 apart
    f32 y = kRowsTopY;
    for (i32 item = list_.first; item < list_.count; ++item, y += kPauseRowSpacing)
        DebugText::print(kPauseRowX, y, item == list_.selection ? kSelected : kWhite, label(page, item));
}

namespace {
std::array<bool, DebugInput::kCount> g_hostPresses{}, g_framePresses{};

// The LyN pad masks (io::Interface vt+0xA4), as listed in the header's DebugInput comment
constexpr u32 kPadMaskA = 1;
constexpr u32 kPadMaskB = 2;
constexpr u32 kPadMaskX = 4;
constexpr u32 kPadMaskY = 8;
constexpr u32 kPadMaskStart = 0x200;
constexpr u32 kPadMaskUp = 0x1000;
constexpr u32 kPadMaskRight = 0x2000;
constexpr u32 kPadMaskDown = 0x4000;
constexpr u32 kPadMaskLeft = 0x8000;
constexpr u32 kNoPadMask = 0;  // kFlyCombo is the host's key only: no pad mask reads it

constexpr i32 kPadCount = 7;  // the pads io::Interface is asked about

// The mask of each DebugInput::Button, in its order: up, down, left, right, confirm, back, start, X, Y, fly combo
constexpr u32 kMask[DebugInput::kCount] = {kPadMaskUp, kPadMaskDown,  kPadMaskLeft, kPadMaskRight, kPadMaskA,
                                           kPadMaskB,  kPadMaskStart, kPadMaskX,    kPadMaskY,     kNoPadMask};
}  // namespace

void DebugInput::hostPress(Button button) { g_hostPresses[button] = true; }

void DebugInput::frame() {
    g_framePresses = g_hostPresses;
    g_hostPresses = {};
    if (!g_io_Interface) return;

    for (i32 pad = 0, padCount = kPadCount; pad < padCount; ++pad) {
        if (!g_io_Interface->padExists(pad)) continue;

        for (u8 button = 0; button < kFlyCombo;
             ++button)  // (the pad's own LB + RB is action 1, read by the controller)
            if (g_io_Interface->padJustPressed(pad, kMask[button])) g_framePresses[button] = true;
    }
}

bool DebugInput::pressed(Button button) { return g_framePresses[button]; }

namespace {
std::vector<DebugTextLine> g_currentLines, g_lastLines;
}

bool DebugText::available() {
    static const bool on =
        Gear::debugFeature(Gear::DebugFeature::Menu) || Gear::debugFeature(Gear::DebugFeature::Displays);
    return on;
}

void DebugText::print(f32 x, f32 y, u32 argb, const std::string& text) {
    if (!available()) return;
    g_currentLines.push_back({x, y, argb, text});
}

void DebugText::beginFrame() {
    g_lastLines.swap(g_currentLines);
    g_currentLines.clear();
}

const std::vector<DebugTextLine>& DebugText::lastFrame() { return g_lastLines; }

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
    if (CheatModes* cheats = modes()) cheats->switchWeapon = true;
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
    const CheatModes* cheats = modes();
    if (!cheats) return "";

    switch (item) {
        case kCheatItemGodMode:
            return onOff(cheatProtected(firstPersonPuppet()));  // 0x101242B0
        case kCheatItemBuddhaMode:
            return onOff(cheats->buddha);
        case kCheatItemInvisible:
            return onOff(cheats->invisible);
        case kCheatItemFlyMode:
            return onOff(cheats->fly);
        case kCheatItemSpeedMode:
            return onOff(cheats->doubleSpeed);
        case kCheatItemUnlimitedAmmo:
            return onOff(cheats->ammoUnlimited);
        case kCheatItemUnlimitedAdrenalin:
            return onOff(cheats->adrenalinUnlimited);
        case kCheatItemSwitchWeapons:
            return onOff(cheats->switchWeapon);
        case kCheatItemFullfillFeverMeter:
            return "";
        case kCheatItemUnlimitedStamina:
            return onOff(cheats->staminaUnlimited);
        case kCheatItemWeaponXpLevel:
            switch (cheats->weaponXPLevel) {
                case -1:
                    return "inactive";
                case 0:
                case 1:
                case 2:
                case 3:
                case 4:
                    return "level " + std::to_string(cheats->weaponXPLevel);
                default:
                    return "level > 4 (weird)";
            }
        case kCheatItemDrcUpgradeLevel:
            switch (cheats->drcUpgradeLevel) {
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
        case kCheatItemForcePerkWeapon:
            return onOff(cheats->forcePerk);
        default:
            return "Unknown selection";
    }
}

void CheatMenu::change(i32 item) {
    // 0x101250B0
    CheatModes* cheats = modes();
    if (!cheats) return;

    switch (item) {
        case kCheatItemGodMode:
            cheats->god = !cheatProtected(firstPersonPuppet());
            break;  // +0x106B = (0x101242B0() == 0)
        case kCheatItemBuddhaMode:
            cheats->buddha = !cheats->buddha;
            break;
        case kCheatItemInvisible:
            cheats->invisible = !cheats->invisible;
            break;
        case kCheatItemFlyMode:
            cheats->fly = !cheats->fly;
            break;
        case kCheatItemSpeedMode:
            cheats->doubleSpeed = !cheats->doubleSpeed;
            break;
        case kCheatItemUnlimitedAmmo:
            cheats->ammoUnlimited = !cheats->ammoUnlimited;
            break;
        case kCheatItemUnlimitedAdrenalin:
            cheats->adrenalinUnlimited = !cheats->adrenalinUnlimited;
            break;
        case kCheatItemSwitchWeapons:
            cheats->switchWeapon = !cheats->switchWeapon;
            break;
        case kCheatItemUnlimitedStamina:
            cheats->staminaUnlimited = !cheats->staminaUnlimited;
            break;
        case kCheatItemWeaponXpLevel:
            cheats->weaponXPLevel = (cheats->weaponXPLevel + 2) % kWeaponXpStateCount - 1;
            break;  // -1, 0..4
        case kCheatItemDrcUpgradeLevel:
            // +0x107C + 1, past 5 back to -1; 0x10124250 stores it and 0x1019A390 re-tells the GamePad's
            // applications (which read the player's own level)
            cheats->drcUpgradeLevel =
                cheats->drcUpgradeLevel + 1 > kDrcUpgradeMaxLevel ? -1 : cheats->drcUpgradeLevel + 1;

            break;
        case kCheatItemForcePerkWeapon:
            cheats->forcePerk = !cheats->forcePerk;
            break;
        default:
            break;  // 8 (Fullfill Fever meter) has no case
    }
}

void CheatMenu::draw() const {
    // 0x101244A0: the title; 0x101248A0: the footer; 0x101246B0: the rows from y = 0.3, 0.04 apart, the
    // label at x = 0.2, the value at x = 0.6, a marker column at x = 0.9
    DebugText::print(kTitleX, kHeaderY, kWhite, "Pause");
    DebugText::print(kTitleX, kTitleY, kWhite, "CHEAT");
    DebugText::print(kFooterExitX, kFooterY, kWhite, "Exit (Back & A)");
    DebugText::print(kFooterConfirmX, kFooterY, kWhite, "Confirm (A)");
    DebugText::print(kFooterBackX, kFooterY, kWhite, "Change (B)");

    f32 y = kRowsTopY;
    for (i32 item = list_.first; item < list_.count; ++item, y += kCheatRowSpacing) {
        const bool selected = item == list_.selection;
        DebugText::print(kMarkerX, y, kWhite, " |");
        if (selected) DebugText::print(kMarkerX, y, kWhite, "O");
        DebugText::print(kLabelX, y, selected ? kSelected : kWhite, label(item));
        DebugText::print(kValueX, y, selected ? kSelected : kWhite, value(item));
    }
}

namespace {

// 0x101220E0: the difficulty's name
const char* levelName(i32 level) {
    if (level == kDifficultyEasy) return "Easy";
    if (level == kDifficultyMedium) return "Medium";
    return "Hard";
}
}  // namespace

void DebugMenu::start() {
    // 0x10124210 on this menu: the context stored, event 7 posted -> the page's enter
    active_ = true;
    enter(kTop);  // (updated before the pause menu: its opening press is over by its next update)
    draw();       // (no frame without the page's text)
}

void DebugMenu::stop() { active_ = false; }

i32 DebugMenu::itemCount(Page page) {
    // 0x10121F00 .. 0x10122110's thunks (the pages' enter): the item counts
    switch (page) {
        case kTop:
            return kTopItemCount;
        case kGeneral:
            return kGeneralItemCount;
        case kDifficulty:
            return kDifficultyItemCount;
        case kDisplay:
            return kDisplayItemCount;
        case kTracking:
            return kTrackingItemCount;
        case kAiDirector:
            return kAiDirectorItemCount;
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
            return item >= 0 && item < kTopItemCount ? names[item] : "";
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

            return item >= 0 && item < kGeneralItemCount ? names[item] : "";
        }
        case kDifficulty: {
            static const char* const names[] = {"Difficulty Min", "Difficulty Max", "Player Level"};
            return item >= 0 && item < kDifficultyItemCount ? names[item] : "";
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

            return item >= 0 && item < kDisplayItemCount ? names[item] : "";
        }
        case kTracking: {
            if (item == kTrackingItemCurves) return "Curves";
            if (item == kTrackingItemStatistics) return "Statistics";
            if (item == kTrackingItemAnim) return animTracker() ? "Anim [X]" : "Anim [ ]";
            return "";
        }
        case kAiDirector: {
            static const char* const names[] = {"Display notes", "Force Init Level", "Difficulty Max"};
            return item >= 0 && item < kAiDirectorItemCount ? names[item] : "";
        }
    }

    return "";
}

bool DebugMenu::animTracker() const {
    const CheatModes* cheats = modes();
    return cheats && cheats->animTracker;
}

std::string DebugMenu::value(Page page, i32 item) const {
    // 0x101221C0
    const CheatModes* cheats = modes();
    const GameFlow* flow = GameFlow::instance();
    if (!cheats) return "";
    if (page == kGeneral) {
        switch (item) {
            case kGeneralItemAllowBonus:
                return onOff(cheats->allowBonus);
            case kGeneralItemActivateRts:
                return onOff(flow && (flow->flags() & GameFlow::kFlagMultiplayer));  // GF+0x84 bit 6
            case kGeneralItemUnlockAll:
                return "Unavailable";
            case kGeneralItemSprayPaintOffline:
                return onOff(cheats->sprayPaintOffline);
            default:
                return "";
        }
    }

    if (page == kDisplay) {
        switch (item) {
            case kDisplayItemDebugHelp:
                return onOff(cheats->feedbackDisplay);
            case kDisplayItemHud:
                return onOff(cheats->hudDisplay);
            case kDisplayItemDrcViewport:
                return onOff(cheats->drcDisplay);
            case kDisplayItemLookAtHud:
                return onOff(cheats->lookAtHud);
            case kDisplayItemPadMotionInfo:
                return onOff(cheats->padMotionInfo);
            case kDisplayItemMapping:
                return cheats->displayedMapping > kDisplayedMappingLastOn ? "Off" : "On";  // (the byte's sign)
            case kDisplayItemWeaponsXp:
                return onOff(cheats->weaponsXP);
            case kDisplayItemDrcTouch:
                return onOff(cheats->drcTouch);
            case kDisplayItemScoreUpdates:
                return onOff(cheats->scoreUpdates);
            case kDisplayItemEnemyCount:
                return onOff(cheats->enemyCount);
            default:
                return "";
        }
    }

    if (page == kAiDirector) {
        // The AI manager's +0x60 (the AIDirector): +0x27C, +0x27D through 0x101220E0, and the third row's
        // 0x1029B3A0 (its tuning's +0x398 / +0x39C against its +0x264, which start() zeroes; the tuning is
        // the data's and the director isn't mirrored: [I] "Medium", docs/deviations.md T346)
        switch (item) {
            case kAiDirectorItemDisplayNotes:
                return onOff(displayNotes_);
            case kAiDirectorItemForceInitLevel:
                return levelName(forceInitLevel_);
            case kAiDirectorItemDifficultyMax:
                return levelName(kDifficultyMedium);
            default:
                return "";
        }
    }

    return "";
}

void DebugMenu::pick(Page page, i32 item) {
    // 0x10122740
    CheatModes* cheats = modes();
    GameFlow* flow = GameFlow::instance();
    if (!cheats) return;
    switch (page) {
        case kTop:
            // events 8, 9, 10, 0xB, 0xF -> the pages
            switch (item) {
                case kTopItemGeneral:
                    enter(kGeneral);
                    break;
                case kTopItemDifficulty:
                    enter(kDifficulty);
                    break;
                case kTopItemDisplay:
                    enter(kDisplay);
                    break;
                case kTopItemTracking:
                    enter(kTracking);
                    break;
                case kTopItemAiDirector:
                    enter(kAiDirector);
                    break;
            }

            break;
        case kGeneral:
            switch (item) {
                case kGeneralItemReinitMap:
                    g_AIFunctionTable->WOR_Reinit();
                    break;  // the world's reinit
                case kGeneralItemKillAllBunnies:
                    // FUN_1002FC90 (the AI manager's +0x54) and 0x102928A0: every registered enemy's object
                    // is asked to be destroyed
                    if (EnemyManager* enemies = EnemyManager::instance()) {
                        for (const EnemyManager::Enemy& enemy : enemies->alive())
                            if (enemy.object) g_AIFunctionTable->OBJ_DestroyRequest(enemy.object);
                    }

                    break;
                case kGeneralItemAllowBonus:
                    cheats->allowBonus = !cheats->allowBonus;
                    break;
                case kGeneralItemActivateRts:
                    // 0x10122A90: GF+0x84 ^= 0x40 (the versus flag), then the world's reinit
                    if (flow) flow->flagsToggle(GameFlow::kFlagMultiplayer);
                    g_AIFunctionTable->WOR_Reinit();
                    break;
                case kGeneralItemForceGameOver:
                    if (flow) flow->post(kEventGameOver);
                    break;  // 0x1019F8B0: the game flow's event 0x15 (game over)
                case kGeneralItemSprayPaintOffline:
                    cheats->sprayPaintOffline = !cheats->sprayPaintOffline;
                    break;
                default:
                    break;  // 4 (no case), 6 (AutoTest: unavailable)
            }

            break;
        case kDisplay:
            switch (item) {
                case kDisplayItemDebugHelp:
                    cheats->feedbackDisplay = !cheats->feedbackDisplay;
                    break;
                case kDisplayItemHud:
                    cheats->hudDisplay = !cheats->hudDisplay;
                    break;
                case kDisplayItemDrcViewport:
                    cheats->drcDisplay = !cheats->drcDisplay;
                    break;
                case kDisplayItemLookAtHud:
                    cheats->lookAtHud = !cheats->lookAtHud;
                    break;
                case kDisplayItemPadMotionInfo:
                    cheats->padMotionInfo = !cheats->padMotionInfo;
                    break;
                case kDisplayItemMapping:
                    cheats->displayedMapping =
                        cheats->displayedMapping > kDisplayedMappingLastOn ? 0 : CheatModes::kDisplayedMappingOff;
                    break;
                case kDisplayItemWeaponsXp:
                    cheats->weaponsXP = !cheats->weaponsXP;
                    break;
                case kDisplayItemDrcTouch:
                    cheats->drcTouch = !cheats->drcTouch;
                    break;
                case kDisplayItemScoreUpdates:
                    // (no break in the DLL: Display Score updates flips +0x108B and then falls into the next
                    // case, which flips Display Enemy Count, +0x1080, too)
                    cheats->scoreUpdates = !cheats->scoreUpdates;
                    cheats->enemyCount = !cheats->enemyCount;

                    break;
                case kDisplayItemEnemyCount:
                    cheats->enemyCount = !cheats->enemyCount;
                    break;
            }

            break;
        case kTracking:
            // Curves / Statistics post the events that open the tracking graphs (0x1028B6B0 ...: not
            // mirrored); Anim toggles +0x108A
            if (item == kTrackingItemAnim) cheats->animTracker = !cheats->animTracker;
            break;
        case kAiDirector:
            // 0x10122740's case 0xF: item 0 flips +0x27C ((v + 1) & 0x80000001: 0 or 1); item 1 steps +0x27D
            // through 1 Easy, 2 Medium, 3 Hard (v % 3 + 1: from the constructor's 100 it goes to 2); item 2 has
            // no case
            if (item == kAiDirectorItemDisplayNotes) displayNotes_ = !displayNotes_;
            if (item == kAiDirectorItemForceInitLevel)
                forceInitLevel_ = u8(forceInitLevel_ % kDifficultyLevelCycle + 1);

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
        DebugText::print(kTitleX, kHeaderY, kWhite, "Pause");
        DebugText::print(kTitleX, kTitleY, kWhite, "DEBUG");
    } else {
        DebugText::print(kTitleX, kHeaderY, kWhite, "Pause -> Debug");

        // (the last arm, "DIFFICULTY", is also what the Ai Director page prints: it has no arm of its own. The
        // ternary chain stays: an if chain compiles to other instructions, checked with cleanup_tucheck.py)
        const char* title = page_ == kGeneral      ? "GENERAL"
                            : page_ == kDifficulty ? "DIFFICULTY"
                            : page_ == kDisplay    ? "DISPLAY"
                            : page_ == kTracking   ? "TRACKING"
                                                   : "DIFFICULTY";

        DebugText::print(kTitleX, kTitleY, kWhite, title);
    }

    DebugText::print(kFooterExitX, kFooterY, kWhite, "Exit (Back & B)");
    DebugText::print(kFooterConfirmX, kFooterY, kWhite, "Confirm (A)");
    DebugText::print(kFooterBackX, kFooterY, kWhite, "Back (B)");

    f32 y = kRowsTopY;
    for (i32 item = list_.first; item < list_.count; ++item, y += kDebugRowSpacing) {
        const bool selected = item == list_.selection;
        DebugText::print(kLabelX, y, selected ? kSelected : kWhite, label(page_, item));
        DebugText::print(kValueX, y, kWhite, value(page_, item));
    }
}

}  // namespace Rabbids
