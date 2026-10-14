// rabbids::MainMenu, GF+0xCC. The PC menu is the shipped HUD_MENU FIRe movie;
// its list and save-slot screens are fed by the DLL's menu state machine.

#include "rabbids/flow/main_menu.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>

#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/outgame_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {
namespace {
// 0x103598A0: 0x101B0B20's nine {LyN language ID, menu rank, audio
// available} records, in the order the PC menu cycles through them.
constexpr std::array<std::array<i32, 3>, 9> kLanguages{{
    {0, 0x5A, 1}, {2, 0x59, 1}, {3, 0x5F, 1}, {5, 0x5D, 1},
    {4, 0x5E, 1}, {26, 0x60, 1}, {6, 0x5C, 0}, {11, 0x87, 0}, {7, 0x5B, 0}}};

// DLL 0x10359710: each row's four actions share one editable key slot;
// the last word is the localized menu rank (0x101A8600/0x101B0950).
struct RemapRow { std::array<i32, 4> actions; i32 rank; };
constexpr std::array<RemapRow, 20> kRemapRows{{
    {{{0x1A, -1, -1, -1}}, 0xD7}, {{{0x1B, -1, -1, -1}}, 0xD4},
    {{{0x1C, -1, -1, -1}}, 0xD5}, {{{0x1D, -1, -1, -1}}, 0xD6},
    {{{0x02, -1, -1, -1}}, 0xDA}, {{{0x0A, 0x103, -1, -1}}, 0xD1},
    {{{0x08, 0x119, -1, -1}}, 0xD3}, {{{0x14, 0x101, -1, -1}}, 0xD9},
    {{{0x12, 0x106, -1, -1}}, 0xD2}, {{{0x1F, -1, -1, -1}}, 0xDD},
    {{{0x19, -1, -1, -1}}, 0xCC}, {{{0x17, -1, -1, -1}}, 0xCB},
    {{{0x1E, -1, -1, -1}}, 0xCA}, {{{0x0B, 0x115, -1, -1}}, 0xCD},
    {{{0x0C, 0x116, -1, -1}}, 0xCE}, {{{0x0D, 0x117, -1, -1}}, 0xCF},
    {{{0x0E, 0x118, -1, -1}}, 0xD0}, {{{0x18, -1, -1, -1}}, 0xDB},
    {{{0x20, -1, -1, -1}}, 0xDE}, {{{0x05, -1, -1, -1}}, 0x107}
}};

void event(u32 player, const char* name, std::initializer_list<const char*> args) {
    if (!g_FIRe_FIRe_Interface) return;
    std::vector<const char*> a(args);
    g_FIRe_FIRe_Interface->zd_EventCall(player, name, u32(a.size()), a.data());
}

bool key(u32 vk) {
    return g_AIFunctionTable && g_AIFunctionTable->IO_KeyboardKeyJustPressed(vk);
}

bool held(u32 vk) {
    return g_AIFunctionTable && g_AIFunctionTable->IO_KeyboardKeyPressed(vk);
}

void zd_MenuSound(i32 item) {
    // 0x100099F0: in-session GF+0x84 bit 0 selects GameManager+0x470;
    // otherwise OutgameManager+0xB8. Both are untracked plays.
    Universe* u = Universe::instance();
    if (u && (u->gameFlow().flags() & 1u)) {
        if (GameManager* game = GameManager::instance())
            game->ingameMenuSounds().playItem(item, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    } else if (OutgameManager* out = OutgameManager::instance()) {
        out->sound(item);
    }
}

const char* zd_MenuBackground() {
    // 0x100065B3..0x1000660E: displaySoloMultiEvent's needBackground
    // is GF+0x84 bit 0 (in session), not a constant for every PC menu.
    Universe* u = Universe::instance();
    return u && (u->gameFlow().flags() & 1u) ? "1" : "0";
}

}  // namespace

std::string MainMenu::label(i32 rank) const {
    const PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    return StringStruct::textOf(bank && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr,
                                5, rank, 0);
}

void MainMenu::listSet(const std::vector<Entry>& entries, i32 selected) {
    // 0x100060C0/0x100062E0/0x10006550: eight visible entries, selected
    // description, three button-style/label pairs, and scroll flags.
    entries_ = entries;
    index_ = std::clamp(selected, 0, i32(entries_.size()) - 1);
    windowStart_ = std::clamp(index_ - 7, 0, std::max(0, i32(entries_.size()) - 8));
    std::array<std::string, 21> a{};
    a[0] = "1";
    a[1] = std::to_string(index_ - windowStart_ + 1);
    a[2] = "0";
    a[3] = zd_MenuBackground();
    a[4] = "0";
    a[5] = entries_[index_].description;
    for (i32 j = 0; j < 8; ++j) {
        const i32 at = windowStart_ + j;
        if (at < i32(entries_.size())) a[6 + j] = entries_[at].label;
    }
    a[14] = "4"; a[15] = label(0x52);  // BACK
    a[16] = "5"; a[17] = label(0x63);  // OK
    a[18] = "10";
    // The PC page builders choose their own footer buttons before
    // 0x10006550 serialises the same 21 argument event.
    if (state_ == kController || state_ == kDisplay || state_ == kSound ||
        (state_ == kKeyboardMouse && index_ < 2)) {
        a[16] = "2"; a[17] = label(0x9E);  // 0x101A8BC0/0x101A9B00/0x101AE4B0
    } else if (state_ == kLanguage || state_ == kRemap ||
               (state_ == kKeyboardMouse && index_ == 2)) {
        a[16] = "10"; a[17].clear();  // 0x101AB140/0x101A8600/0x101AAC80
    }
    if (state_ == kRemap) {
        const PlayerManager* pm = PlayerManager::instance();
        const i32 action = kRemapRows[size_t(index_)].actions[0];
        if (pm && pm->keySlot(action) != pm->keyDefaultSlot(action)) {
            a[18] = "2"; a[19] = label(0x9E);  // 0x101A8600, DEL
        }
    }
    std::array<const char*, 21> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySoloMultiEvent", u32(argv.size()), argv.data());
    event(8, "displayScrollEvent", {windowStart_ == 0 ? "0" : "1",
                                    windowStart_ + 8 >= i32(entries_.size()) ? "0" : "1"});
    // 0x101A9BF0 case 4/5 sends 0x10008430(selected action == 2).
    // HUD_MENU owns the shipped two-zombie brightness illustration.
    if (state_ == kDisplay)
        event(8, "displaySoloMultiGammaPicEvent", {entries_[index_].action == 2 ? "1" : "0", "1"});
}

void MainMenu::topShow() {
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 1.0f);
    // 0x101ADC40: PC entries. Uplay is inserted only when both UbiServices
    // availability tests pass; this host has no UbiServices entry.
    std::vector<Entry> e;
    for (const std::array<i32, 3> row : {std::array<i32, 3>{1, 0, 2}, {0xB, 3, 0xC}, {0xB1, 6, 0xB2}})
        e.push_back({row[0], row[1], row[2], label(row[0]), label(row[2])});
    listSet(e, index_);
    event(7, "displaySoloMultiDRCEvent", {"1", "0"});
    event(8, "hideMultiplayerElementsEvent", {});
    event(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::enter() {
    // 0x101AEB30 -> 0x101AE230: the root and default top child.
    state_ = kTop;
    pauseContext_ = false;
    index_ = 0;
    inputTime_ = 0;
    repeatTime_ = 0;
    heldDirection_ = 0;
    popup_ = false;
    transitioning_ = false;
    if (Universe* u = Universe::instance()) u->saves().optionsApply();
    // 0x101AE230, SLib vt+0x88(0, 0xA9, 1.0): both volume inserts on
    // Mus_Gen_Menu_Screen_Start_Lp.set read this global parameter.
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 1.0f);
    musicSet(true);  // 0x101AEB30 -> 0x101AF840(1)
    topShow();
}

void MainMenu::pauseShow() {
    // 0x101B03E0: the single-player in-game list, omitting the UbiServices
    // row when that interface is unavailable on this host.
    std::vector<Entry> entries;
    for (const std::array<i32, 3> row : {
             std::array<i32, 3>{0x55, 5, 0x72}, {0x39, 3, 0x0C}, {0x56, 6, 0x71}})
        entries.push_back({row[0], row[1], row[2], label(row[0]), label(row[2])});
    listSet(entries, index_);
    event(7, "displaySoloMultiDRCEvent", {"1", "1"});  // 0x101B03E0, without the Uplay menu skin
    event(8, "hideMultiplayerElementsEvent", {});
    event(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::pauseEnter() {
    // 0x101A46A0 resets the menu machine and dispatches event 0x18;
    // state 0x1F enters at 0x101ACF90.
    pauseContext_ = true;
    state_ = kPause;
    index_ = 0;
    popup_ = transitioning_ = false;
    pauseCommand_ = 0;
    inputTime_ = repeatTime_ = 0;
    heldDirection_ = 0;
    event(8, "displayTitleEvent", {"1"});
    event(8, "displaySoloMultiScrollbarEvent", {""});
    event(7, "displaySoloMultiScrollbarDRCEvent", {""});
    pauseShow();
}

void MainMenu::pauseExit() {
    // 0x101ACFF0: all pause/title pages and any confirmation are hidden.
    event(8, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", "1", "0", ""});
    event(7, "displayPauseScreenEvent", {"0"});
    event(8, "displaySoloMultiEvent", {"0"});
    event(7, "displaySoloMultiDRCEvent", {"0"});
    event(8, "displayTitleEvent", {"0"});
    pauseContext_ = false;
    pauseCommand_ = 0;
}

i32 MainMenu::pauseCommandTake() {
    const i32 result = pauseCommand_;
    pauseCommand_ = 0;
    return result;
}

void MainMenu::pauseUpdate(i32 code) {
    // 0x101ACF40 -> 0x101AD0E0: actions 5 resume, 3 options and 6 quit.
    if (code == 4 || code == 5) {
        zd_MenuSound(0);
        const i32 count = i32(entries_.size());
        if (count) {
            index_ = (index_ + (code == 4 ? 1 : count - 1)) % count;
            listSet(entries_, index_);
        }
    } else if (code == 3) {
        zd_MenuSound(3);  // 0x101AD0E0 case 3, before 0x101AD5F0
        pauseCommand_ = 1;  // 0x101AD5F0 -> event 0x13
    } else if ((code == 1 || code == 2) && !entries_.empty()) {
        zd_MenuSound(2);  // 0x101AD0E0 cases 1/2
        if (code == 2) { // pad Start resumes regardless of the highlighted row
            pauseCommand_ = 1;
            return;
        }
        switch (entries_[index_].action) {
        case 5: pauseCommand_ = 1; break;
        case 3: transitionQueue(kOptions, index_, -1); break;
        case 6:
            popup_ = true;
            popupIndex_ = 1;
            {
                const std::string title = label(0x104), yes = label(0x53), no = label(0x54);
                event(8, "SetMainMenuPopupEvent", {"1", title.c_str(), yes.c_str(), no.c_str(),
                                                   "1", "0", "0", "0", ""});
            }
            break;
        }
    }
}

void MainMenu::transitionQueue(State target, i32 selection, i32 cameraTransition) {
    // 0x101ADD70 / 0x101ACD40: +0x21C holds the pending state and +0x220
    // receives 0.7 seconds. 0x101AFAD0 sends the selected row with its
    // transition flag set before the next state's entry draws its page.
    transitionTarget_ = target;
    transitionRemaining_ = 0.7f;
    transitioning_ = true;
    std::array<std::string, 21> a{};
    a[0] = "1";
    a[1] = std::to_string(selection < 0 ? 0 : selection + 1);
    a[2] = "1";
    // 0x101AFAD0: the same session flag, unless the online menu skin is
    // unlocked and selected (0x102DC9D0(0), unavailable on this host).
    a[3] = zd_MenuBackground();
    a[4] = "0";
    a[14] = a[16] = a[18] = "10";
    std::array<const char*, 21> argv{};
    for (size_t i = 0; i < a.size(); ++i) argv[i] = a[i].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySoloMultiEvent", u32(argv.size()), argv.data());
    event(7, "displaySoloMultiDRCEvent", {"1", a[3].c_str()});
    event(8, "hideMultiplayerElementsEvent", {});
    event(7, "hideMultiplayerElementsDRCEvent", {});
    if (OutgameManager* out = OutgameManager::instance())
        if (cameraTransition >= 0 && out->transition(cameraTransition)) out->sound(5);
}

void MainMenu::transitionFinish() {
    transitioning_ = false;
    state_ = transitionTarget_;
    index_ = 0;
    switch (state_) {
    case kTop: topShow(); break;
    case kPause: pauseShow(); break;
    case kSlots: slotsShow(); break;
    case kOptions: optionsShow(); break;
    default:
        if (state_ == kDisplay)
            if (Universe* u = Universe::instance()) {
                const SaveManager& s = u->saves();
                displayWidthBefore_ = s.optionInt("resolutionW", 1280);
                displayHeightBefore_ = s.optionInt("resolutionH", 720);
                displayFullscreenBefore_ = s.optionBool("fullscreen", true);
                displayVsyncBefore_ = s.optionBool("VSync", true);
            }
        optionsPageShow();
        break;
    }
}

void MainMenu::exit() {
    // 0x101AE2B0 / 0x101AF180.
    event(8, "displaySoloMultiEvent", {"0"});
    event(7, "displaySoloMultiDRCEvent", {"0"});
    musicSet(false);
}

void MainMenu::musicSet(bool on) {
    // 0x101AF840: SND_Mus_StartScreen($91D).obj in _kit_fixe has the
    // SND_Mus_StartScreen($91D).skm sound kit. The PC takes that kit from
    // the reflected object, keeps GF+0xA4's instance, starts its item 0
    // (item 1 when the UbiServices menu flag is on), and stops it on exit.
    if (!g_AIFunctionTable || !g_ai_EngineInterface) return;
    if (!on) {
        if (musicInstance_ >= 0) g_AIFunctionTable->SND_InstanceStop(musicInstance_);
        musicInstance_ = -1;
        return;
    }
    if (musicInstance_ >= 0 && g_AIFunctionTable->SND_InstanceIsPlaying(musicInstance_)) return;
    zd_OBJ* source = g_ai_EngineInterface->zd_LevelObjectGet(0x8B0108E4);
    zd_MDF* kit = source ? g_AIFunctionTable->OBJ_MDFGet(source, 0x16, 0) : nullptr;
    if (kit) musicInstance_ = g_AIFunctionTable->SND_Play(kit, 0, source, 1);
}

void MainMenu::startScreenMusic() {
    // 0x101AEB30: the initial menu page starts the same sound object before
    // the user presses Start, with the menu music's 0xA9 parameter at zero.
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 0.0f);
    musicSet(true);  // 0x101AF840(1)
}

i32 MainMenu::inputCode(f32 dt) {
    // 0x10009A60 -> 0x10007D40 / 0x100079B0. The keyboard branch is
    // first; a held arrow repeats after 0.2 s. The menu's mouse hit-test
    // (0x10007F70) follows the keyboard and precedes the pad.
    inputTime_ += dt;
    if (inputTime_ < 0.05f) return 0;
    if (key(0x0D) || key(0x0E)) return 1;
    if (key(0x1B)) return 3;
    // 0x10007D40: the first arrow edge moves once; a held arrow repeats
    // after its 0.2 s delay instead of waiting for the host's key repeat.
    const i32 direction = held(0x26) ? 5 : held(0x28) ? 4 : 0;
    if (direction != heldDirection_) {
        heldDirection_ = direction;
        repeatTime_ = 0;
        if (direction) return direction;
    } else if (direction) {
        repeatTime_ += dt;
        if (repeatTime_ >= 0.2f) {
            repeatTime_ = 0;
            return direction;
        }
    }
    if (key(0x27)) return 6;
    if (key(0x25)) return 7;
    if (key(0x2E)) return 0x10;
    if (const i32 mouse = mouseCode()) return mouse;
    if (g_io_Interface) {
        for (i32 pad = 0; pad < 4; ++pad) {
            if (!g_io_Interface->zd_PadExists(pad) || !g_io_Interface->zd_PadInUse(pad)) continue;
            if (g_io_Interface->zd_PadJustPressed(pad, 0x200)) return 2;
            if (g_io_Interface->zd_PadJustPressed(pad, 1)) return 1;
            if (g_io_Interface->zd_PadJustPressed(pad, 2)) return 3;
        }
    }
    return 0;
}

i32 MainMenu::mouseCode() {
    if (!g_io_Interface || !g_FIRe_FIRe_Interface || !g_AIFunctionTable) return 0;
    core::Vec3 pointer{}, move{};
    g_io_Interface->zd_MousePosition(&pointer);  // 0x10009A60, io vt+0xB8
    g_AIFunctionTable->IO_MouseMove(&move);
    const bool moved = move.x != 0 || move.y != 0;
    const bool click = g_AIFunctionTable->IO_MouseButtonJustPressed(1);
    if (popup_) {
        if (state_ == kDisplay && click) return 1;
        // 0x100081F0: popup's two buttons use these normalized rectangles.
        const i32 left = g_FIRe_FIRe_Interface->zd_MovieElementCreate(8, "dps_mainmenu_popup_left");
        if (left >= 0 && g_FIRe_FIRe_Interface->isMovieElementValid(8, left) &&
            pointer.x > .35f && pointer.x < .65f && pointer.y > .52f && pointer.y < .59f) {
            const i32 choice = pointer.x >= .5f ? 1 : 0;
            if (choice != popupIndex_) {
                popupIndex_ = choice;
                if (state_ == kPause) zd_MenuSound(0);  // 0x101AD0E0 cases 6/7
                const bool quit = state_ == kTop || state_ == kPause;
                const std::string title = label(state_ == kPause ? 0x104 : (quit ? 0x105 : 0xAE));
                const std::string first = label(quit ? 0x53 : 0xAB);
                const std::string second = label(quit ? 0x54 : 0xAC);
                const std::string selected = std::to_string(popupIndex_);
                event(8, "SetMainMenuPopupEvent", {"1", title.c_str(), first.c_str(), second.c_str(),
                                                   selected.c_str(), "0", "0", "0", ""});
            }
            if (click) return 1;
        }
        return 0;
    }
    if (state_ != kTop && state_ != kPause && state_ != kOptions && state_ != kSlots && state_ != kRemap &&
        state_ != kController && state_ != kControls && state_ != kKeyboardMouse &&
        state_ != kDisplay && state_ != kSound && state_ != kLanguage && state_ != kCredits)
        return 0;
    const i32 count = state_ == kSlots ? 2 : i32(entries_.size());
    f32 previousY = 0.0f;
    for (i32 row = 0; row < count && row < 8; ++row) {
        char name[40];
        std::snprintf(name, sizeof name, "dps_mainmenu_item%d", row);
        const i32 element = g_FIRe_FIRe_Interface->zd_MovieElementCreate(8, name);
        if (element < 0 || !g_FIRe_FIRe_Interface->isMovieElementValid(8, element)) continue;
        f32 x = 0, y = 0, w = 0, h = 0;
        if (!g_FIRe_FIRe_Interface->zd_MovieElementPosGet(8, element, &x, &y) ||
            !g_FIRe_FIRe_Interface->zd_MovieElementSizeGet(8, element, &w, &h)) continue;
        // 0x10006CC0: FIRe's PC menu rect is translated by a fixed stage
        // origin before division by its 1280x720 viewport.
        x = (x + 2475.65f) / 1280.f;
        y = (y + 354.85f) / 720.f;
        w /= 1280.f;
        h /= 720.f;
        if (row == 0 && std::getenv("ZD_FRONT_TRACE")) {
            static i32 lastState = -1;
            if (lastState != i32(state_)) {
                std::fprintf(stderr, "front menu rect state %#x: %.4f %.4f %.4f %.4f\n",
                             i32(state_), x, y, w, h);
                lastState = i32(state_);
            }
        }
        // 0x10007F70 tests the row's vertical band, extending an overlapping
        // band only as far as the preceding row. Its horizontal click regions
        // are based on the row's right edge and extend across the menu, not
        // just across the width of the label returned by FIRe.
        if (previousY != 0.0f && y - previousY < h) h = y - previousY;
        previousY = y;
        if (pointer.y < y || pointer.y >= y + h) continue;
        const i32 selected = state_ == kSlots ? row : windowStart_ + row;
        if (selected != index_ && (moved || click)) {
            index_ = selected;
            if (state_ == kSlots) slotsShow();
            else listSet(entries_, index_);
            zd_MenuSound(0);
        }
        if (!click) return 0;
        const f32 right = x + w;
        const bool adjusts = state_ == kController || (state_ == kKeyboardMouse && selected != 2) ||
                             state_ == kDisplay || state_ == kSound || state_ == kLanguage;
        if (adjusts && pointer.x >= right - 1.045f && pointer.x < right + 0.03f) return 7;
        if (adjusts && pointer.x >= right + 0.03f && pointer.x < right + 1.105f) return 6;
        return 1;
    }
    return 0;
}

void MainMenu::topUpdate(i32 code) {
    // 0x101ADD70: confirm dispatches the selected entry's stored action.
    if (code == 4 || code == 5) {
        zd_MenuSound(0);
        const i32 count = i32(entries_.size());
        index_ = (index_ + (code == 4 ? 1 : count - 1)) % count;
        listSet(entries_, index_);
    } else if (code == 1 || code == 2) {
        zd_MenuSound(2);
        switch (entries_[index_].action) {
        case 0:
            transitionQueue(kSlots, index_, 0); break;
        case 3:
            // 0x101ADD70 requests transition 2 even though the PC field is
            // empty; the selection animation still lasts 0.7 seconds.
            transitionQueue(kOptions, index_, 2); break;
        case 6:
            popup_ = true;
            popupIndex_ = 1;
            {
                const std::string title = label(0x105), yes = label(0x53), no = label(0x54);
                event(8, "SetMainMenuPopupEvent", {"1", title.c_str(), yes.c_str(), no.c_str(),
                                                   "1", "0", "0", "0", ""});
            }
            break;
        }
    }
}

void MainMenu::optionsShow() {
    // 0x101ACC50: the PC options category page. The eighth category is
    // present only when the game player's mode bit 0 is clear.
    // 0x101A9BF0 returns from the display page through 0x10008740(-1),
    // which sends the empty scrollbar event to both menu movies. Without
    // this, the prior brightness percentage remains on the category list.
    event(8, "displaySoloMultiScrollbarEvent", {""});
    event(7, "displaySoloMultiScrollbarDRCEvent", {""});
    event(8, "displaySoloMultiGammaPicEvent", {"0", "1"});
    std::vector<Entry> e;
    for (const std::array<i32, 3> row : {
             std::array<i32, 3>{0x3A, 0, 0x3B}, {0x135, 1, 0x136},
             {0xB3, 2, 0xB4}, {0xF4, 3, 0xFD}, {0xF5, 4, 0xFE},
             {0x3E, 6, 0x3F}, {0x6D, 5, 0x6E}, {0x40, 7, 0x41}})
        e.push_back({row[0], row[1], row[2], label(row[0]), label(row[2])});
    listSet(e, index_);
}

void MainMenu::optionsPageShow() {
    // Each list is built by the PC page's entry builder before 0x10006550
    // sends displaySoloMultiEvent. Keep the data's order and action numbers.
    std::vector<Entry> e;
    auto add = [&](i32 rank, i32 action, i32 description) {
        e.push_back({rank, action, description, label(rank), label(description)});
    };
    switch (state_) {
    case kRemap:
        remapShow();
        return;
    case kControls:
        controlsShow();
        return;
    case kCredits:
        creditsShow();
        return;
    case kController: // 0x101A8BC0
        for (auto row : {std::array<i32, 3>{0x2D, 0, 0x2E}, {0x31, 1, 0x32},
                         {0x33, 2, 0x34}, {0x114, 3, 0x36}, {0x37, 4, 0x38},
                         {0xFF, 5, 0x100}}) add(row[0], row[1], row[2]);
        break;
    case kKeyboardMouse: // 0x101AAC80
        for (auto row : {std::array<i32, 3>{0xC7, 0, 0xC8}, {0xC5, 1, 0xC6},
                         {0xC1, 2, 0xC2}}) add(row[0], row[1], row[2]);
        break;
    case kDisplay: // 0x101A9B00
        for (auto row : {std::array<i32, 3>{0x43, 0, 0x44}, {0xB7, 1, 0xB8},
                         {0x45, 2, 0x46}, {0xBB, 3, 0xBC}, {0xF9, 4, 0xFA},
                         {0xBD, 6, 0xBE}, {0x47, 7, 0x48}}) add(row[0], row[1], row[2]);
        break;
    case kSound: // 0x101AE4B0
        add(0x49, 0, 0x4A); add(0xF6, 1, 0xFC);
        break;
    case kLanguage: // 0x101AB140
        add(0x50, 1, 0x51); add(0x4E, 0, 0x4F);
        break;
    default: break;
    }
    if (!e.empty()) {
        listSet(e, index_);
        optionsValueShow();
    }
}

void MainMenu::remapShow() {
    // 0x101A8600 appends the 20 rows at 0x10359710 and displays the
    // selected action's current key in the movie's value strip.
    std::vector<Entry> rows;
    rows.reserve(kRemapRows.size());
    for (size_t i = 0; i < kRemapRows.size(); ++i)
        rows.push_back({kRemapRows[i].rank, i32(i), 0, label(kRemapRows[i].rank), {}});
    listSet(rows, index_);
    optionsValueShow();
}

void MainMenu::remapUpdate(i32 code) {
    PlayerManager* pm = PlayerManager::instance();
    Universe* universe = Universe::instance();
    if (!pm || !universe) return;
    auto assign = [&](i32 row, i32 slot) {
        // 0x101A3870 refuses the two hard-coded slots and any slot already
        // held by another of the 20 selectable rows.
        if (slot == 103 || slot == 105) return false;
        for (size_t i = 0; i < kRemapRows.size(); ++i)
            if (i32(i) != row && pm->keySlot(kRemapRows[i].actions[0]) == slot) return false;
        for (i32 action : kRemapRows[size_t(row)].actions)
            if (action >= 0) pm->keyRemap(action, slot);  // 0x101B0950
        universe->saves().keyBindingsSet(pm->keyBindingsSave());
        universe->saves().changed();
        return true;
    };
    if (remapAwait_ >= 0) {
        if (code == 3) { remapAwait_ = -1; remapShow(); return; }
        const i32 slot = pm->keySlotJustPressed();
        if (slot < 1) return;
        zd_MenuSound(assign(remapAwait_, slot) ? 2 : 3);
        remapAwait_ = -1;
        remapShow();
        return;
    }
    if (code == 4 || code == 5) {
        zd_MenuSound(4);
        index_ = (index_ + (code == 4 ? 1 : i32(kRemapRows.size()) - 1)) % i32(kRemapRows.size());
        remapShow();
    } else if (code == 1 || code == 2) {
        // 0x101A8850's selected row waits for the first keyboard or mouse
        // edge from 0x100013D0. Esc cancels this wait.
        zd_MenuSound(4);
        remapAwait_ = index_;
    } else if (code == 0x10) {
        // 0x101A8850 asks 0x100014C0 for the unmodified default binding.
        const i32 slot = pm->keyDefaultSlot(kRemapRows[size_t(index_)].actions[0]);
        zd_MenuSound(assign(index_, slot) ? 2 : 3);
        remapShow();
    } else if (code == 3) {
        zd_MenuSound(3);  // 0x101A8850 case 3
        state_ = kKeyboardMouse; index_ = 2; optionsPageShow();
    }
}

void MainMenu::controlsShow() {
    // 0x101A9140: the PC's 24-row layout is the shipped HUD_MENU movie,
    // populated with current key names and the menu bank's control strings.
    entries_.clear();
    std::array<std::string, 21> a{};
    a[0] = "1"; a[1] = "1"; a[2] = "0"; a[3] = zd_MenuBackground(); a[4] = "0";
    a[5] = label(0x13A);
    a[14] = "4"; a[15] = label(0x52);
    a[16] = "10"; a[18] = "10";
    std::array<const char*, 21> argv{};
    for (size_t i = 0; i < a.size(); ++i) argv[i] = a[i].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySoloMultiEvent", u32(argv.size()), argv.data());
    PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    zd_OBJ* owner = bank && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr;
    auto description = [&](i32 rank) { return StringStruct::textOf(owner, 7, rank, 0); };
    auto send = [&](i32 row, i32 action, const std::string& keys, i32 rank,
                    const char* extra6 = "", const char* extra7 = "", const char* extra8 = "") {
        const std::string nr = std::to_string(row), id = std::to_string(action), desc = description(rank);
        event(8, "displayControlsLayoutEvent", {"1", "0", nr.c_str(), id.c_str(), keys.c_str(),
                                                 desc.c_str(), extra6, extra7, extra8});
    };
    if (!pm) return;
    std::string move = pm->keyName(2);
    for (i32 action : {0x1C, 0x1D, 0x1A, 0x1B}) move += std::string("+") + pm->keyName(action);
    send(1, 0x21, move, 0x39);
    constexpr std::array<std::array<i32, 3>, 18> rows{{
        {2,0x11,0x46}, {3,0x1F,0x3B}, {4,0x104,0x4B}, {5,0x105,0x4C},
        {6,0x18,0x38}, {7,0x20,0x45}, {8,7,0x37}, {9,9,0x43},
        {10,10,0x47}, {11,8,0x48}, {12,0x14,0x49}, {13,0x12,0x4E},
        {14,0x17,0x3D}, {15,0x1E,0x42}, {16,0x0B,0x3E},
        {17,0x0C,0x3F}, {18,0x0D,0x40}, {19,0x0E,0x41}}};
    for (const auto& row : rows) send(row[0], row[1], pm->keyName(row[1]), row[2]);
    send(20, 5, pm->keyName(5), 0x4D, "8", "7", pm->keyName(7));
    send(21, 6, pm->keyName(6), 0x44, "8", "7", pm->keyName(7));
    send(22, 0, "Esc", 0x4A);
    send(23, 0x19, pm->keyName(0x19), 0x3C);
}

void MainMenu::creditsShow() {
    // 0x101A9960: PC credits are rendered by the same two shipped movies.
    const std::string title = label(0x52);
    event(7, "displayCreditsEvent", {"1", "0", "0"});
    event(8, "displayCreditsEvent", {"1", "4", title.c_str(), "0", "7500"});
}

void MainMenu::optionsValueShow() {
    // 0x10008740 sends the currently selected row's value to both menu
    // movies. 0x10009190 supplies the localized binary choice; 0x100087F0
    // supplies the percentage text. The scrollbar's position is fixed at 2
    // for those two-choice calls in the PC menu.
    if (entries_.empty()) return;
    Universe* u = Universe::instance();
    if (!u) return;
    const SaveManager& saves = u->saves();
    const i32 action = entries_[index_].action;
    std::string value;
    switch (state_) {
    case kController:
        if (action == 0) value = label(saves.optionBool("isLeftHanded", false) ? 0x30 : 0x2F);
        if (action == 1) value = label(saves.optionBool("isInvertedYaxis", false) ? 0x53 : 0x54);
        if (action == 2) value = std::to_string(saves.optionInt("padSensitivity", 50)) + " %";
        if (action == 3) value = label(saves.optionBool("noVibration", false) ? 0x54 : 0x53);
        if (action == 4) value = label(saves.optionBool("noAimingAssist", false) ? 0x54 : 0x53);
        if (action == 5) value = label(saves.optionInt("PCControllerIconsHelp", 0) ? 0x102 : 0x101);
        break;
    case kKeyboardMouse:
        if (action == 0) value = label(saves.optionBool("invertMouse", false) ? 0x53 : 0x54);
        if (action == 1) value = std::to_string(saves.optionInt("mouseSensitivity", 50)) + " %";
        break;
    case kDisplay:
        if (action == 0) value = label(saves.optionBool("noCrosshair", false) ? 0x54 : 0x53);
        if (action == 1) value = std::to_string(saves.optionInt("FOV", 60) - 50) + " %";
        if (action == 2) value = std::to_string(saves.optionInt("brightness", 60)) + " %";
        if (action == 3) value = std::to_string(saves.optionInt("resolutionW", 1280)) + "x" +
                                  std::to_string(saves.optionInt("resolutionH", 720));
        if (action == 4) value = label(saves.optionBool("fullscreen", true) ? 0x53 : 0x54);
        if (action == 6) value = label(saves.optionBool("VSync", true) ? 0x53 : 0x54);
        if (action == 7) value = label(saves.optionBool("noSubtitles", true) ? 0x54 : 0x53);
        break;
    case kSound:
        if (action == 0) value = label(saves.optionInt("soundOutput", 0) ? 0x80 : 0x7F);
        if (action == 1) value = std::to_string(saves.optionInt("volume", 100)) + " %";
        break;
    case kLanguage:
        // 0x101B0B20's nine entries: language ID, menu-text rank, audio
        // availability. The current text/audio language IDs index this table.
        if (action == 0 || action == 1) {
            const i32 id = saves.optionInt(action == 0 ? "languageAudio" : "languageText", 0);
            for (const auto& language : kLanguages)
                if (language[0] == id) { value = label(language[1]); break; }
        }
        break;
    case kRemap:
        if (const PlayerManager* pm = PlayerManager::instance())
            value = pm->keySlotName(pm->keySlot(kRemapRows[size_t(index_)].actions[0]));
        break;
    default: break;
    }
    if (state_ == kKeyboardMouse && action == 2) {
        event(8, "displaySoloMultiScrollbarEvent", {""});
        event(7, "displaySoloMultiScrollbarDRCEvent", {""});
        return;
    }
    const std::string row = std::to_string(index_ + 1);
    event(8, "displaySoloMultiScrollbarEvent", {row.c_str(), "2", value.c_str(), "0xffffff"});
    event(7, "displaySoloMultiScrollbarDRCEvent", {row.c_str(), "2", value.c_str(), "0xffffff"});
}

void MainMenu::optionsReset() {
    // 0x1018E490's category defaults. Keep unrelated reflected options and
    // key bindings untouched, as the original's per-category reset does.
    Universe* u = Universe::instance();
    if (!u) return;
    SaveManager& s = u->saves();
    switch (state_) {
    case kController:
        for (const char* name : {"isLeftHanded", "isInvertedYaxis", "noVibration",
                                 "noAimingAssist"}) s.optionBoolSet(name, false);
        s.optionIntSet("PCControllerIconsHelp", 0);
        s.optionIntSet("padSensitivity", 50);
        break;
    case kKeyboardMouse:
        s.optionBoolSet("invertMouse", false);
        s.optionIntSet("mouseSensitivity", 50);
        break;
    case kDisplay:
        s.optionBoolSet("noCrosshair", false);
        s.optionBoolSet("noSubtitles", true);
        s.optionBoolSet("fullscreen", true);
        s.optionBoolSet("VSync", true);
        s.optionIntSet("FOV", 60);
        s.optionIntSet("brightness", 60);
        s.optionIntSet("antialiasing", 0);
        if (g_lynutils_DisplayInterface) {
            const auto modes = g_lynutils_DisplayInterface->zd_DisplayModesGet();
            if (!modes.empty()) {
                s.optionIntSet("resolutionW", i32(modes.front().first));
                s.optionIntSet("resolutionH", i32(modes.front().second));
            }
        }
        break;
    case kSound:
        s.optionIntSet("soundOutput", 0);
        s.optionIntSet("volume", 100);
        break;
    default: return;
    }
    s.optionsApply();
    optionsValueShow();
}

void MainMenu::optionsAdjust(i32 code) {
    // PC handlers 0x101A8CD0, 0x101AAD60, 0x101A9BF0 and 0x101AE530:
    // right/left step by five, binary entries toggle, and the reset key
    // calls 0x1018E490 with this page's category.
    if (code == 0x10) { optionsReset(); return; }
    if (code != 6 && code != 7 && code != 1 && code != 2) return;
    Universe* u = Universe::instance();
    if (!u || entries_.empty()) return;
    SaveManager& s = u->saves();
    const i32 action = entries_[index_].action;
    const i32 step = code == 7 ? -5 : 5;
    const auto toggle = [&](const char* name, bool fallback) {
        s.optionBoolSet(name, !s.optionBool(name, fallback));
    };
    const auto move = [&](const char* name, i32 fallback, i32 low, i32 high) {
        s.optionIntSet(name, std::clamp(s.optionInt(name, fallback) + step, low, high));
    };
    zd_MenuSound(4);
    switch (state_) {
    case kController:
        switch (action) {
        case 0: toggle("isLeftHanded", false); break;
        case 1: toggle("isInvertedYaxis", false); break;
        case 2: move("padSensitivity", 50, 0, 100); break;
        case 3: toggle("noVibration", false); break;
        case 4: toggle("noAimingAssist", false); break;
        case 5: s.optionIntSet("PCControllerIconsHelp", 1 - s.optionInt("PCControllerIconsHelp", 0)); break;
        }
        break;
    case kKeyboardMouse:
        switch (action) {
        case 0: toggle("invertMouse", false); break;
        case 1: move("mouseSensitivity", 50, 5, 100); break;
        case 2: return;  // confirm enters the separate remap state 0x12.
        }
        break;
    case kDisplay:
        switch (action) {
        case 0: toggle("noCrosshair", false); break;
        case 1: move("FOV", 60, 40, 60); break;
        case 2:
            move("brightness", 60, 0, 100);
            if (g_lynutils_DisplayInterface) {
                const f32 min = g_lynutils_DisplayInterface->zd_GammaMinGet();
                const f32 max = g_lynutils_DisplayInterface->zd_GammaMaxGet();
                g_lynutils_DisplayInterface->zd_GammaSet(
                    min + (max - min) * s.optionInt("brightness", 60) * 0.01f);
            }
            break;
        case 3:
            // 0x101A9BF0: enumerate adapter modes, find the current width/height,
            // then wrap by one. 0x1018E980 writes the chosen pair.
            if (g_lynutils_DisplayInterface) {
                const auto modes = g_lynutils_DisplayInterface->zd_DisplayModesGet();
                if (!modes.empty()) {
                    size_t n = 0;
                    for (size_t i = 0; i < modes.size(); ++i)
                        if (i32(modes[i].first) == s.optionInt("resolutionW", 1280) &&
                            i32(modes[i].second) == s.optionInt("resolutionH", 720)) { n = i; break; }
                    n = (n + modes.size() + (code == 7 ? -1 : 1)) % modes.size();
                    s.optionIntSet("resolutionW", i32(modes[n].first));
                    s.optionIntSet("resolutionH", i32(modes[n].second));
                }
            }
            break;
        case 4: toggle("fullscreen", true); break;
        case 6: toggle("VSync", true); break;
        case 7: toggle("noSubtitles", true); break;
        }
        break;
    case kSound:
        if (action == 0) s.optionIntSet("soundOutput", 1 - s.optionInt("soundOutput", 0));
        if (action == 1) move("volume", 100, 0, 100);
        break;
    case kLanguage:
        if (action == 0 || action == 1) {
            const char* field = action == 0 ? "languageAudio" : "languageText";
            const i32 id = s.optionInt(field, 0);
            size_t n = 0;
            for (size_t i = 0; i < kLanguages.size(); ++i)
                if (kLanguages[i][0] == id) { n = i; break; }
            const i32 direction = code == 7 ? -1 : 1;
            do {
                n = (n + kLanguages.size() + direction) % kLanguages.size();
            } while (action == 0 && !kLanguages[n][2]);
            s.optionIntSet(field, kLanguages[n][0]);
        }
        break;
    default: return;
    }
    s.optionsApply();
    optionsValueShow();
}

void MainMenu::optionsUpdate(i32 code) {
    // 0x101ACD40: the selected entry's action (0x100063E0) dispatches through
    // 0x101ACEE4; the resulting state is written at GF+0x21C.
    if (code == 4 || code == 5) {
        zd_MenuSound(0);
        const i32 count = i32(entries_.size());
        index_ = (index_ + (code == 4 ? 1 : count - 1)) % count;
        listSet(entries_, index_);
    } else if (code == 1 || code == 2) {
        zd_MenuSound(2);
        static constexpr State pages[] = {kController, kControls, kKeyboardMouse,
                                          kDisplay, kSound, kTop, kLanguage, kCredits};
        const i32 action = entries_[index_].action;
        if (action >= 0 && action < i32(std::size(pages)))
            transitionQueue(pages[action], index_, -1);
    } else if (code == 3) {
        zd_MenuSound(3);
        transitionQueue(pauseContext_ ? kPause : kTop, -1, -1);
        // 0x101ACE80..0x101ACE9C: the return camera and item 6 only
        // outside a session. Do not start it twice or play forward item 5.
        if (!pauseContext_)
            if (OutgameManager* out = OutgameManager::instance())
                if (out->transition(7)) zd_MenuSound(6);
    }
}

void MainMenu::optionsPageUpdate(i32 code) {
    if (state_ == kRemap) { remapUpdate(code); return; }
    if (state_ == kControls || state_ == kCredits) {
        if (code != 3 && !(state_ == kCredits && (code == 1 || code == 2))) return;
        if (code == 3) zd_MenuSound(3);  // 0x101A93E0 / 0x101A98CD
        if (state_ == kControls)
            event(8, "displayControlsLayoutEvent", {"0", "0", "0", "0", "", "", "", "", ""});
        else {  // 0x101A9AA0
            event(7, "displayCreditsEvent", {"0"});
            event(8, "displayCreditsEvent", {"0"});
        }
        state_ = kOptions; index_ = 0; optionsShow();
        return;
    }
    if (code == 4 || code == 5) {
        if (entries_.empty()) return;
        zd_MenuSound(0);
        const i32 count = i32(entries_.size());
        index_ = (index_ + (code == 4 ? 1 : count - 1)) % count;
        listSet(entries_, index_);
        optionsValueShow();
    } else if (code == 3) {
        zd_MenuSound(3);
        if (Universe* u = Universe::instance()) u->saves().changed(); // 0x101AAAB0
        if (state_ == kDisplay) {
            // 0x101A9BF0 compares the four pending presentation fields to
            // its entry snapshot and shows the shipped display-change notice.
            if (Universe* u = Universe::instance()) {
                const SaveManager& s = u->saves();
                if (displayWidthBefore_ != s.optionInt("resolutionW", 1280) ||
                    displayHeightBefore_ != s.optionInt("resolutionH", 720) ||
                    displayFullscreenBefore_ != s.optionBool("fullscreen", true) ||
                    displayVsyncBefore_ != s.optionBool("VSync", true)) {
                    popup_ = true;
                    const std::string title = label(0x99), body = label(0xFB);
                    event(8, "SetMainMenuPopupEvent", {"1", title.c_str(), body.c_str(), "", "0", "0", "0", "0", ""});
                    return;
                }
            }
        }
        transitionQueue(kOptions, -1, -1);
    } else if (state_ == kKeyboardMouse && index_ == 2 && (code == 1 || code == 2)) {
        // 0x101AAD60 moves to remap state 0x12 on this row's confirm.
        state_ = kRemap;
        index_ = 0;
        remapAwait_ = -1;
        remapShow();
    } else optionsAdjust(code);
}

void MainMenu::slotsShow() {
    // 0x101A8580 -> 0x101ACAD0 / 0x10008830 / 0x10009D50. The two
    // ProfileInfo records are read directly from ZombiU_info_0/1; this is
    // the movie's 20-field save screen, in the PC function's argument order.
    Universe* u = Universe::instance();
    if (!u) return;
    // 0x101A8580 selects the save-screen layer of the menu music.
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 2.0f);
    const auto s0 = u->saves().slotInfo(0);
    const auto s1 = u->saves().slotInfo(1);
    auto mode = [](const SaveManager::SlotInfo& s) {
        if (!s.present) return 1;
        if (!s.gameover) return s.easyMode ? 4 : 2;
        if (s.survivorMode) return s.dead ? 3 : 4;
        return s.easyMode ? 5 : 3;
    };
    auto playtime = [&](const SaveManager::SlotInfo& s) {
        if (!s.present) return label(0x14);
        const i32 t = i32(s.playTime);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s %02d:%02d:%02d", label(0x25).c_str(),
                      t / 3600, (t / 60) % 60, t % 60);
        return std::string(buf);
    };
    auto date = [&](const SaveManager::SlotInfo& s) {
        if (!s.present) return std::string{};
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s %04d-%02d-%02d %02d:%02d:%02d",
                      label(0x12).c_str(), s.year % 10000, s.month % 100, s.day % 100,
                      s.hour % 100, s.minute % 100, s.second % 100);
        return std::string(buf);
    };
    auto survivors = [&](const SaveManager::SlotInfo& s) {
        if (!s.present) return std::string{};
        const u32 count = s.deaths + (s.dead ? 0 : 1);
        return label(count < 2 ? 0xA8 : 0xA7) + " " + std::to_string(count);
    };
    auto score = [&](const SaveManager::SlotInfo& s) {
        if (!s.present) return std::string("NOPE");  // 0x10008830, slot 1
        return label(0x28) + " " + std::to_string(s.score);
    };
    const auto modeText = [&](const SaveManager::SlotInfo& s, bool second) {
        const i32 m = mode(s);
        if (second) return label(m == 3 ? 0xA5 : m == 4 ? 0xA4 : 0x10);
        return label(m == 3 ? 0xA3 : m == 4 ? 0xAF : m == 5 ? 0xB0 : 0xF);
    };
    std::array<std::string, 20> a{};
    a[0] = "1";
    a[1] = "0";
    a[2] = std::to_string(index_ + 1);  // currentSelection
    a[3] = "";  // description (0x10008830: zero at +8)
    a[4] = std::to_string(mode(s0));
    a[5] = std::to_string(mode(s1));
    a[6] = playtime(s0);
    a[7] = date(s0);
    a[8] = survivors(s0);
    a[9] = playtime(s1);
    a[10] = date(s1);
    a[11] = score(s1);
    a[12] = "4"; a[13] = label(0x52);
    a[14] = "5"; a[15] = label(0x63);
    a[16] = s0.present || s1.present ? "2" : "10";
    a[17] = s0.present || s1.present ? label(0x19) : "";
    a[18] = modeText(s0, false);
    a[19] = modeText(s1, true);
    std::array<const char*, 20> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySaveScreenEvent", u32(argv.size()), argv.data());
    event(7, "displaySoloMultiDRCEvent", {"1", "0"});
}

void MainMenu::select(i32 slot, bool newGame) {
    Universe* u = Universe::instance();
    if (!u) return;
    if (newGame) {
        // 0x101A79A0 -> 0x101BB750, and slot 1 -> 0x101BE8F0.
        u->saves().newGame(u32(slot));
        if (slot == 1) u->saves().zd_TestSurvivalSet(true);
        stateToLoad_ = 0xADD199BF;  // 0x101AFEE0, M00_Nightmare
    } else {
        if (!u->saves().continueLoad(u32(slot))) return;
        stateToLoad_ = u->saves().resumeWog();
    }
    newGame_ = newGame;
    selectedSlot_ = slot;
    // 0x101A79A0 calls 0x10191F50(10) for both a new profile and a
    // continued one. That wrapper plays item 10 of the player's loading
    // sound bank, Menu_Butt_Start_Campain.set.
    if (PlayerManager* players = PlayerManager::instance())
        players->loadingSounds().playItem(10, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    state_ = kReady;  // 0x101A79A0 -> state 0x1E, 0x1019E0E0
}

void MainMenu::slotsUpdate(i32 code) {
    if (code == 4 || code == 5) {
        zd_MenuSound(0);
        index_ = 1 - index_;
        slotsShow();
    } else if (code == 3) {
        zd_MenuSound(3);
        if (OutgameManager* out = OutgameManager::instance())
            if (out->transition(4)) out->sound(5);
        state_ = kTop;
        index_ = 0;
        topShow();
    } else if (code == 1 || code == 2) {
        zd_MenuSound(2);
        Universe* u = Universe::instance();
        if (!u) return;
        const auto info = u->saves().slotInfo(u32(index_));
        if (info.present) select(index_, false);
        else if (index_ == 1) select(1, true);
        else {
            // 0x101A79A0: empty normal slot opens the shipped Chicken /
            // Standard difficulty popup before a profile is created.
            popup_ = true;
            popupIndex_ = 1;
            const std::string title = label(0xAE), chicken = label(0xAB), standard = label(0xAC);
            event(8, "SetMainMenuPopupEvent", {"1", title.c_str(), chicken.c_str(), standard.c_str(),
                                               "1", "0", "0", "0", ""});
        }
    }
}

void MainMenu::update(f32 dt) {
    if (state_ == kReady) return;
    // 0x10009A60 displays the menu pointer as STR's "/FFFFFFFF/+" glyph,
    // offset from io::Interface vt+0xB8's normalized mouse position.
    if (g_io_Interface && g_AIFunctionTable) {
        core::Vec3 pointer{};
        g_io_Interface->zd_MousePosition(&pointer);
        pointer.x -= 0.01f;
        pointer.y -= 0.04f;
        g_AIFunctionTable->STR_DisplayViewport_W(u"/FFFFFFFF/+", &pointer, 0x3727C5AC, 0);
    }
    if (transitioning_) {
        transitionRemaining_ -= dt;
        if (transitionRemaining_ <= 0.0f) transitionFinish();
        return;
    }
    const i32 code = inputCode(dt);
    if (popup_) {
        if (state_ == kDisplay) {
            // 0x101A9BF0: the notice dismisses on confirm, back or the
            // movie's two click codes, then leaves the display page.
            if (code == 1 || code == 2 || code == 3 || code == 0xC || code == 0xD) {
                zd_MenuSound(3);  // 0x101A9BF0, display-change notice dismissal
                popup_ = false;
                event(8, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", "1", "0", ""});
                if (Universe* u = Universe::instance()) {
                    const SaveManager& s = u->saves();
                    if (g_lynutils_DisplayInterface)
                        g_lynutils_DisplayInterface->zd_PresentationSet(
                            u32(s.optionInt("resolutionW", 1280)), u32(s.optionInt("resolutionH", 720)),
                            s.optionBool("fullscreen", true), s.optionBool("VSync", true));
                }
                state_ = kOptions;
                index_ = 0;
                optionsShow();
            }
            return;
        }
        // 0x101A79A0: the normal slot's two-choice difficulty popup.
        if (code == 6 || code == 7 || code == 4 || code == 5) {
            popupIndex_ = 1 - popupIndex_;
            if (state_ == kPause) zd_MenuSound(0);  // 0x101AD0E0 cases 6/7
            const bool quit = state_ == kTop || state_ == kPause;
            const std::string title = label(state_ == kPause ? 0x104 : (quit ? 0x105 : 0xAE));
            const std::string first = label(quit ? 0x53 : 0xAB);
            const std::string second = label(quit ? 0x54 : 0xAC);
            const std::string choice = std::to_string(popupIndex_);
            event(8, "SetMainMenuPopupEvent", {"1", title.c_str(), first.c_str(), second.c_str(),
                                               choice.c_str(), "0", "0", "0", ""});
        } else if (code == 1 || code == 2) {
            if (state_ == kPause) zd_MenuSound(2);  // 0x101AD0E0
            popup_ = false;
            event(8, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", "1", "0", ""});
            if (state_ == kSlots) {
                select(0, true);
                if (popupIndex_ == 0)
                    if (Universe* u = Universe::instance()) u->saves().easyModeSet(true);
            } else if (state_ == kPause && popupIndex_ == 0) {
                pauseCommand_ = 2; // 0x101A0760 -> flow event 0x14
            } else if (state_ == kTop && popupIndex_ == 0 && g_lynutils_DisplayInterface) {
                // 0x101ADD70 -> DisplayInterface vt+0x48 (0x6D8DD0).
                g_lynutils_DisplayInterface->zd_Quit();
            }
        } else if (code == 3) {
            popup_ = false;
            event(8, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", "1", "0", ""});
        }
        return;
    }
    if (state_ == kTop) topUpdate(code);
    else if (state_ == kPause) pauseUpdate(code);
    else if (state_ == kSlots) slotsUpdate(code);
    else if (state_ == kOptions) optionsUpdate(code);
    else if (state_ == kController || state_ == kControls || state_ == kKeyboardMouse ||
             state_ == kRemap ||
             state_ == kDisplay || state_ == kSound || state_ == kLanguage ||
             state_ == kCredits) optionsPageUpdate(code);
}

}  // namespace rabbids
