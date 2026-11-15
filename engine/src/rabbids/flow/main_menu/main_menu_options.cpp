// rabbids' PC menus: the options list (menu state 0xC) and its pages (0xD..0x15), with the options
// block they edit (universe +0x10D0, the save's rabbids_save::Options: SaveManager's option fields).

#include <algorithm>
#include <array>

#include "rabbids/flow/main_menu/main_menu.h"

#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/main_menu/menu_input.h"
#include "rabbids/flow/main_menu/menu_list.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/hud/fire_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/outgame_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {

namespace {
constexpr f32 kTransition = 0.7f;

bool inSession() {
    Universe* u = Universe::instance();
    return u && (u->gameFlow().flags() & 1u);
}

SaveManager* saves() {
    Universe* u = Universe::instance();
    return u ? &u->saves() : nullptr;
}

// 0x103598A0: 0x101B0B20's nine {LyN language ID, menu rank, audio available} records, in the
// order the PC menu cycles through them
constexpr std::array<std::array<i32, 3>, 9> kLanguages{{{0, 0x5A, 1},
                                                        {2, 0x59, 1},
                                                        {3, 0x5F, 1},
                                                        {5, 0x5D, 1},
                                                        {4, 0x5E, 1},
                                                        {26, 0x60, 1},
                                                        {6, 0x5C, 0},
                                                        {11, 0x87, 0},
                                                        {7, 0x5B, 0}}};

// 0x101B0B20(step, text): the language record of the current text (+0x1100) or audio (+0x1104)
// language, moved by `step` with a wrap, the audio counting only the records with their voices
const std::array<i32, 3>& language(i32 step, bool text) {
    const SaveManager* s = saves();
    const i32 id = s ? s->optionInt(text ? "languageText" : "languageAudio", 0) : 0;
    u32 n = 0;

    for (u32 i = 0; i < kLanguages.size(); ++i)
        if (kLanguages[i][0] == id) {
            n = i;
            break;
        }
    while (step != 0) {
        const i32 d = step > 0 ? 1 : -1;
        n = (n + 9 + u32(d)) % 9;
        if (text || kLanguages[n][2]) step -= d;
    }

    return kLanguages[n];
}

// DLL 0x10359710: each remappable row's four actions (one editable key slot) and its menu rank
struct RemapRow {
    std::array<i32, 4> actions;
    i32 rank;
};

constexpr std::array<RemapRow, 20> kRemapRows{
    {{{{0x1A, -1, -1, -1}}, 0xD7},    {{{0x1B, -1, -1, -1}}, 0xD4},    {{{0x1C, -1, -1, -1}}, 0xD5},
     {{{0x1D, -1, -1, -1}}, 0xD6},    {{{0x02, -1, -1, -1}}, 0xDA},    {{{0x0A, 0x103, -1, -1}}, 0xD1},
     {{{0x08, 0x119, -1, -1}}, 0xD3}, {{{0x14, 0x101, -1, -1}}, 0xD9}, {{{0x12, 0x106, -1, -1}}, 0xD2},
     {{{0x1F, -1, -1, -1}}, 0xDD},    {{{0x19, -1, -1, -1}}, 0xCC},    {{{0x17, -1, -1, -1}}, 0xCB},
     {{{0x1E, -1, -1, -1}}, 0xCA},    {{{0x0B, 0x115, -1, -1}}, 0xCD}, {{{0x0C, 0x116, -1, -1}}, 0xCE},
     {{{0x0D, 0x117, -1, -1}}, 0xCF}, {{{0x0E, 0x118, -1, -1}}, 0xD0}, {{{0x18, -1, -1, -1}}, 0xDB},
     {{{0x20, -1, -1, -1}}, 0xDE},    {{{0x05, -1, -1, -1}}, 0x107}}};

// 0x101B0950(slot) for the row: refused for the two hard-coded slots and a slot another of the 20
// rows holds; else every action of the row bound to it (0x10001640) and the bindings kept
bool remapAssign(i32 row, i32 slot) {
    PlayerManager* pm = PlayerManager::instance();
    SaveManager* s = saves();
    if (!pm || !s || row < 0 || row >= i32(kRemapRows.size())) return false;
    if (slot == 103 || slot == 105) return false;
    for (size_t i = 0; i < kRemapRows.size(); ++i)
        if (i32(i) != row && pm->keySlot(kRemapRows[i].actions[0]) == slot) return false;
    for (i32 action : kRemapRows[size_t(row)].actions)
        if (action >= 0) pm->keyRemap(action, slot);
    s->keyBindingsSet(pm->keyBindingsSave());
    s->changed();

    return true;
}

bool increase(i32 code) { return code == kMenuRight || code == kMenuStickRight || code == kMenuClickValue; }
bool adjusting(i32 code) {
    return code == kMenuRight || code == kMenuLeft || code == kMenuStickRight || code == kMenuStickLeft ||
           code == kMenuClickValue || code == kMenuClickLabel;
}

bool moving(i32 code) { return code == kMenuDown || code == kMenuUp || code == kMenuStickDown || code == kMenuStickUp; }

void stripHide() { zd_MenuScrollbarShow(-1, 0, 0, "", "0xffffff"); }  // 0x10008740(-1, 0, 0, "", ...)
}  // namespace

// --- The options root (0xB) and list (0xC) ---

void MainMenu::optionsRootEnter() {
    // 0x101AAA30: the options snapshot (+0, 0x68 bytes of universe +0x10D0) made once; parameter
    // 0xA9 at 0
    if (SaveManager* s = saves()) optionsSnapshot_ = s->optionsSnapshot();
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 0.0f);
}

void MainMenu::optionsEnter() {
    // 0x101ACF10: the list's saved selection, the timer
    selection_ = optionsSelection_;
    timer_ = 0;
    optionsShow();
}

void MainMenu::optionsShow() {
    // 0x101ACC50: the eight categories, CREDITS only outside a session (GF+0x84 bit 0 clear: not in
    // the pause's options)
    zd_MenuList list;
    list.add(0x3A, 0, 0x3B);   // CONTROLLER OPTIONS
    list.add(0x135, 1, 0x136); // CONTROLS
    list.add(0xB3, 2, 0xB4);   // KEYBOARD / MOUSE OPTIONS
    list.add(0xF4, 3, 0xFD);   // DISPLAY OPTIONS
    list.add(0xF5, 4, 0xFE);   // SOUND OPTIONS
    list.add(0x3E, 6, 0x3F);   // LANGUAGE OPTIONS
    list.add(0x6D, 5, 0x6E);   // UPLAY REWARDS
    if (!inSession()) list.add(0x40, 7, 0x41);  // CREDITS
    list.show(selection_, 0, false, true);
}

void MainMenu::optionsUpdate() {
    // 0x101ACD40
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, false, 0xFFFF);
    switch (code) {
        case kMenuStart:
            if (inSession()) {
                zd_MenuSound(2);
                resume();
                return;
            }

            [[fallthrough]];
        case kMenuConfirm: {
            zd_MenuSound(2);
            optionsSelection_ = selection_;

            // The action's event (0x101ACEE4's table)
            static constexpr i32 kEvents[] = {0xF, 0x10, 0x11, 0x13, 0x14, 0x17, 0x15, 0x16};
            const i32 action = zd_MenuListAction(selection_);
            if (action < 0 || action > 7) return;
            transitionQueue(kEvents[action], kTransition, selection_);

            return;
        }
        case kMenuBack:
            transitionQueue(7, kTransition, -1);
            zd_MenuSound(3);
            optionsSelection_ = 0;

            // Outside a session the outgame camera's transition 7 and cue 6
            if (!inSession())
                if (OutgameManager* out = OutgameManager::instance())
                    if (out->transition(7)) zd_MenuSound(6);

            return;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            zd_MenuSound(0);
            optionsShow();
            return;
        default:
            return;
    }
}

// --- What the pages share ---

void MainMenu::pageReset() {
    // The pages' entries: the selection, +0xA0 and the timer cleared, the options snapshot taken
    // again (0x1A dwords of universe +0x10D0), the online rewards' flags (0x102DC9D0: none here)
    selection_ = 0;
    timer_ = 0;
    if (SaveManager* s = saves()) optionsSnapshot_ = s->optionsSnapshot();
}

void MainMenu::optionsSave() {
    // 0x101AAAB0: the global saved (0x101BCDE0) when the options differ from the snapshot
    // (0x1018E1A0); else the save record's options taken back (0x101BE0A0: nothing changed here)
    SaveManager* s = saves();
    if (s && s->optionsSnapshot() != optionsSnapshot_) s->changed();
}

void MainMenu::pageBack() {
    // A page's Back: cue 3, the save, the empty value strip, event 7 after the transition
    zd_MenuSound(3);
    optionsSave();
    stripHide();
    transitionQueue(7, kTransition, -1);
}

void MainMenu::pageResume() {
    // Pad Start in session: the save, cue 2, the resume (0x101AD5F0)
    optionsSave();
    zd_MenuSound(2);
    resume();
}

void MainMenu::optionsReset(i32 category) {
    // 0x1018E490's categories as the pages ask them (0 the controller, 1 the keyboard and mouse, 2 the
    // display, 3 the sound)
    SaveManager* s = saves();
    if (!s) return;
    switch (category) {
        case 0:  // +0..+3, +0x38 = 50, +8
            for (const char* name : {"isInvertedYaxis", "isLeftHanded", "noVibration", "noAimingAssist"})
                s->optionBoolSet(name, false);
            s->optionIntSet("padSensitivity", 50);
            s->optionIntSet("PCControllerIconsHelp", 0);

            break;
        case 1:  // +0x10 = 50 (and +0x14, its 1.5 · 1.235^.. factor), +0xC
            s->optionIntSet("mouseSensitivity", 50);
            s->optionBoolSet("invertMouse", false);
            break;
        case 2:  // +4 0, the brightness 60 (0x1018E860), +0x1C / +0x1D 0 (a u16), +0x18 60, +0x28 1, +5 1,
             // 1280x720 then the display's first mode (lynutils::DisplayInterface vt+0x34), if any
            s->optionBoolSet("noCrosshair", false);
            s->optionIntSet("brightness", 60);
            s->optionBoolSet("antialiasing", false);
            s->optionBoolSet("VSync", false);
            s->optionIntSet("FOV", 60);
            s->optionBoolSet("fullscreen", true);
            s->optionBoolSet("noSubtitles", true);
            s->optionIntSet("resolutionW", 1280);
            s->optionIntSet("resolutionH", 720);
            if (g_lynutils_DisplayInterface) {
                const auto modes = g_lynutils_DisplayInterface->zd_DisplayModesGet();
                if (!modes.empty()) {
                    s->optionIntSet("resolutionW", i32(modes.front().first));
                    s->optionIntSet("resolutionH", i32(modes.front().second));
                }
            }

            break;
        case 3:  // the output (+0x40) 0 (slib::ai vt+0x28(0)), the volume (+0x2C) 100 (vt+0x2C(0)), +7 1; (the
             // output test's restart, +0x44 / +0x48: not mirrored)
            s->optionIntSet("soundOutput", 0);
            s->optionIntSet("volume", 100);
            s->optionBoolSet("PS4PrepperOnController", true);

            break;
        default:
            return;
    }

    s->optionsApply();
}

// --- The controller page (0xD) ---

void MainMenu::controllerEnter() {
    // 0x101A8F90
    pageReset();
    controllerShow();
    controllerValueShow();
}

void MainMenu::controllerShow() {
    // 0x101A8BC0: the footer BACK and DEFAULT (style 2, rank 0x9E)
    zd_MenuList list;
    list.add(0x2D, 0, 0x2E);
    list.add(0x31, 1, 0x32);
    list.add(0x33, 2, 0x34);
    list.add(0x114, 3, 0x36);
    list.add(0x37, 4, 0x38);
    list.add(0xFF, 5, 0x100);
    list.button(0, 4, 0x52);
    list.button(1, 2, 0x9E);
    list.show(selection_, 0, false, true);
}

void MainMenu::controllerValueShow() {
    // 0x101A9030
    const SaveManager* s = saves();
    if (!s) return;

    switch (zd_MenuListAction(selection_)) {
        case 0:
            zd_MenuChoiceShow(selection_, !s->optionBool("isLeftHanded", false), 0x2F, 0x30);
            break;
        case 1:
            zd_MenuChoiceShow(selection_, s->optionBool("isInvertedYaxis", false), 0x53, 0x54);
            break;
        case 2:
            zd_MenuPercentShow(selection_, s->optionInt("padSensitivity", 50));
            break;
        case 3:
            zd_MenuChoiceShow(selection_, !s->optionBool("noVibration", false), 0x53, 0x54);
            break;
        case 4:
            zd_MenuChoiceShow(selection_, !s->optionBool("noAimingAssist", false), 0x53, 0x54);
            break;
        case 5:  // 0x10336138: XB, PS
            zd_MenuScrollbarShow(selection_, 1, 2,
                                 zd_MenuText(s->optionInt("PCControllerIconsHelp", 0) ? 0x102 : 0x101), "0xffffff");
            break;
        default:
            break;
    }
}

void MainMenu::controllerUpdate() {
    // 0x101A8CD0 (a confirm does nothing on this page)
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    SaveManager* s = saves();
    if (code == kMenuStart) {
        if (inSession()) pageResume();
        return;
    }

    if (code == kMenuBack) {
        pageBack();
        return;
    }

    if (moving(code)) {
        zd_MenuSound(0);
        controllerValueShow();
        controllerShow();
        return;
    }

    if (code == kMenuDelete) {
        zd_MenuSound(3);
        optionsReset(0);
        controllerValueShow();
        return;
    }

    if (!adjusting(code) || !s) return;
    zd_MenuSound(4);
    switch (zd_MenuListAction(selection_)) {
        case 0:
            s->optionBoolSet("isLeftHanded", !s->optionBool("isLeftHanded", false));
            break;
        case 1:
            s->optionBoolSet("isInvertedYaxis", !s->optionBool("isInvertedYaxis", false));
            break;
        case 2:
            s->optionIntSet("padSensitivity",
                            std::clamp(s->optionInt("padSensitivity", 50) + (increase(code) ? 5 : -5), 0, 100));
            break;
        case 3:
            s->optionBoolSet("noVibration", !s->optionBool("noVibration", false));
            break;
        case 4:
            s->optionBoolSet("noAimingAssist", !s->optionBool("noAimingAssist", false));
            break;
        case 5:
            s->optionIntSet("PCControllerIconsHelp", (s->optionInt("PCControllerIconsHelp", 0) - 1) & 1);
            break;
        default:
            break;
    }

    s->optionsApply();
    controllerValueShow();
}

// --- The controls layout (0xE) ---

void MainMenu::controlsEnter() {
    // 0x101A94C0 -> 0x101A9140: one empty row with the description 0x13A, the footer BACK, no
    // highlight; then the 24 rows of the layout (displayControlsLayoutEvent)
    selection_ = 0;
    timer_ = 0;
    zd_MenuList list;
    list.addDescribed(0, 0x13A);  // 0x10006290
    list.button(0, 4, 0x52);
    list.button(1, 0, 0);
    list.button(2, 0, 0);
    list.show(selection_, 0, false, false);
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return;
    const u32 bank = pm->localizationMenuBank();
    zd_OBJ* owner = bank && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr;

    // The second string: the game flow's pause flag (GF+0x84 bit 4)
    Universe* u = Universe::instance();
    const char* paused = u && (u->gameFlow().flags() & 0x10u) ? "1" : "0";
    const auto row = [&](i32 nr, const std::string& action, const std::string& keys, i32 rank,
                         const std::string& a6 = {}, const std::string& a7 = {}, const std::string& a8 = {}) {
        const std::string r = std::to_string(nr), d = StringStruct::textOf(owner, 7, rank, 0);
        zd_MenuEvent(
            8, "displayControlsLayoutEvent",
            {"1", paused, r.c_str(), action.c_str(), keys.c_str(), d.c_str(), a6.c_str(), a7.c_str(), a8.c_str()});
    };

    // 0x101A9660 (its own text, action "0"), 0x101A9770 (an action's key), 0x101A94F0 (two)
    const std::string move = std::string(pm->keyName(2)) + "+" + pm->keyName(0x1C) + "+" + pm->keyName(0x1D) + "+" +
                             pm->keyName(0x1A) + "+" + pm->keyName(0x1B);
    row(1, "0", move, 0x39);
    constexpr std::array<std::array<i32, 3>, 18> kRows{{{0x11, 2, 0x46},
                                                        {0x1F, 3, 0x3B},
                                                        {0x104, 4, 0x4B},
                                                        {0x105, 5, 0x4C},
                                                        {0x18, 6, 0x38},
                                                        {0x20, 7, 0x45},
                                                        {7, 8, 0x37},
                                                        {9, 9, 0x43},
                                                        {10, 10, 0x47},
                                                        {8, 0xB, 0x48},
                                                        {0x14, 0xC, 0x49},
                                                        {0x12, 0xD, 0x4E},
                                                        {0x17, 0xE, 0x3D},
                                                        {0x1E, 0xF, 0x42},
                                                        {0xB, 0x10, 0x3E},
                                                        {0xC, 0x11, 0x3F},
                                                        {0xD, 0x12, 0x40},
                                                        {0xE, 0x13, 0x41}}};

    for (const auto& r : kRows) row(r[1], std::to_string(r[0]), pm->keyName(r[0]), r[2]);
    row(0x14, "5", pm->keyName(5), 0x4D, "8", "7", pm->keyName(7));
    row(0x15, "6", pm->keyName(6), 0x44, "8", "7", pm->keyName(7));
    row(0x16, "0", "Esc", 0x4A);
    row(0x17, "25", pm->keyName(0x19), 0x3C);
}

void MainMenu::controlsExit() {
    // 0x101A9010 (also the controller page's exit)
    stripHide();
}

void MainMenu::controlsUpdate() {
    // 0x101A93E0: Back hides the layout, cue 3, the strip, event 7 after the transition
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    if (code != kMenuBack) return;
    zd_MenuEvent(8, "displayControlsLayoutEvent", {"0", "0", "0", "0", "0", "", "", "", ""});
    zd_MenuSound(3);
    stripHide();
    transitionQueue(7, kTransition, -1);
}

// --- The keyboard and mouse page (0xF) ---

void MainMenu::keyboardMouseEnter() {
    // 0x101AB010: the list shown twice (its footer reads the shown list's action)
    pageReset();
    keyboardMouseShow();
    keyboardMouseShow();
    keyboardMouseValueShow();
}

void MainMenu::keyboardMouseShow() {
    // 0x101AAC80: on the first two rows the footer BACK, DEFAULT and none
    zd_MenuList list;
    list.add(0xC7, 0, 0xC8);
    list.add(0xC5, 1, 0xC6);
    list.add(0xC1, 2, 0xC2);
    const i32 action = zd_MenuListAction(selection_);
    if (action == 0 || action == 1) {
        list.button(0, 4, 0x52);
        list.button(1, 2, 0x9E);
        list.button(2, 0, 0);
    }

    list.show(selection_, 0, false, true);
}

void MainMenu::keyboardMouseValueShow() {
    // 0x101AB090
    const SaveManager* s = saves();
    if (!s) return;
    switch (zd_MenuListAction(selection_)) {
        case 0:
            zd_MenuChoiceShow(selection_, s->optionBool("invertMouse", false), 0x53, 0x54);
            break;
        case 1:
            zd_MenuPercentShow(selection_, s->optionInt("mouseSensitivity", 50));
            break;
        case 2:
            zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
            zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
            break;
        default:
            break;
    }
}

void MainMenu::keyboardMouseUpdate() {
    // 0x101AAD60
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    const i32 action = zd_MenuListAction(selection_);
    SaveManager* s = saves();

    switch (code) {
        case kMenuStart:
            if (inSession()) {
                pageResume();
                return;
            }

            [[fallthrough]];
        case kMenuConfirm:
            if (action == 2) {  // REMAP CONTROLS: event 0x12
                zd_MenuSound(2);
                transitionQueue(0x12, kTransition, selection_);
            }

            return;
        case kMenuBack:
            pageBack();
            return;
        case kMenuDelete:
            zd_MenuSound(3);
            optionsReset(1);
            keyboardMouseValueShow();
            return;
        default:
            break;
    }

    if (moving(code)) {
        zd_MenuSound(0);
        keyboardMouseValueShow();
        keyboardMouseShow();
        return;
    }

    if (!adjusting(code) || !s) return;
    zd_MenuSound(4);
    if (action == 0) {
        s->optionBoolSet("invertMouse", !s->optionBool("invertMouse", false));
    } else if (action == 1) {
        s->optionIntSet("mouseSensitivity",
                        std::clamp(s->optionInt("mouseSensitivity", 50) + (increase(code) ? 5 : -5), 5, 100));
    } else if (action == 2 && (code == kMenuClickValue || code == kMenuClickLabel)) {
        zd_MenuSound(2);
        transitionQueue(0x12, kTransition, selection_);
    }

    s->optionsApply();
    keyboardMouseValueShow();
}

// --- The remap page (0x10) ---

void MainMenu::remapEnter() {
    // 0x101A8B60: shown twice (its footer reads the shown list's action)
    selection_ = 0;
    timer_ = 0;
    remapShow();
    remapShow();
}

void MainMenu::remapExit() {
    // 0x101A8BA0: the keys' names to the movies (0x10001E90), the first row shown back to 0
    if (const PlayerManager* pm = PlayerManager::instance()) pm->keyMappingSend();
    scroll_ = 0;
}

void MainMenu::remapShow() {
    // 0x101A8600: the description 0xC3, each row's label and its key's name ("-" unbound; the
    // awaited row's "PRESS ANY KEY TO SET", 0xC4); the footer DEFAULT while the selected row isn't
    // on its default key, BACK alone while a key is awaited; the rows from +0x244 with their keys
    // (displayKeymappingEvent)
    const PlayerManager* pm = PlayerManager::instance();
    zd_MenuList list;
    list.describe(0xC3);
    for (size_t i = 0; i < kRemapRows.size(); ++i) {
        const i32 action = kRemapRows[i].actions[0];
        std::string key;
        if (remapAwait_ == i32(i))
            key = zd_MenuText(0xC4);
        else if (const i32 slot = pm ? pm->keySlot(action) : -1; slot < 0)
            key = "-";
        else
            key = pm->keySlotName(slot);
        list.addKey(zd_MenuText(kRemapRows[i].rank), action, key);
    }

    if (remapAwait_ == -1) {
        const i32 action = zd_MenuListAction(selection_);
        if (pm && pm->keySlot(action) != pm->keyDefaultSlot(action))
            list.button(2, 2, 0x9E);
        else
            list.button(2, 0, 0);
    } else {
        list.button(0, 4, 0x52);
        list.button(1, 0, 0);
        list.button(2, 0, 0);
    }

    list.show(selection_, scroll_, true, true);
}

bool MainMenu::scrollBy(i32 step) {
    // 0x101AFA80: +0x244 moved and clamped to [0, count - 8]; true when it changed
    const i32 before = scroll_;
    scroll_ = std::max(std::min(scroll_ + step, i32(zd_MenuListCount()) - 8), 0);
    return scroll_ != before;
}

void MainMenu::remapUpdate() {
    // 0x101A8850
    if (remapAwait_ == -1) {
        const i32 before = selection_;
        const i32 code = zd_MenuInputRead(&selection_, 0x14, &timer_, false, 0xFFFF);
        switch (code) {
            case kMenuConfirm:
                remapAwait_ = selection_;
                timer_ = 0;
                zd_MenuSound(4);
                remapShow();

                return;
            case kMenuStart:
                if (inSession()) pageResume();
                return;
            case kMenuBack:
                pageBack();
                return;
            case kMenuDown:
            case kMenuStickDown:
                zd_MenuSound(4);
                if (selection_ != before) {
                    if (selection_ - scroll_ > 7) scrollBy(1);
                    remapShow();
                }

                return;
            case kMenuUp:
            case kMenuStickUp:
                zd_MenuSound(4);
                if (selection_ != before) {
                    if (selection_ - scroll_ < 0) scrollBy(-1);
                    remapShow();
                }

                return;
            case kMenuScrollUp:
                if (scrollBy(-1)) {
                    selection_ = scroll_;
                    remapShow();
                    zd_MenuSound(4);
                }

                return;
            case kMenuScrollDown:
                if (scrollBy(1)) {
                    selection_ = scroll_ + 7;
                    remapShow();
                    zd_MenuSound(4);
                }

                return;
            case kMenuDelete: {
                // The row's default key (0x100014C0)
                const PlayerManager* pm = PlayerManager::instance();
                const i32 slot = pm ? pm->keyDefaultSlot(kRemapRows[size_t(selection_)].actions[0]) : -1;
                if (remapAssign(selection_, slot)) {
                    zd_MenuSound(2);
                    remapShow();
                } else {
                    zd_MenuSound(3);
                }

                return;
            }
            default:
                return;
        }
    }

    // A key awaited: back cancels; the first key or button pressed (0x100013D0) is bound
    i32 none = 0;
    if (zd_MenuInputRead(&none, 1, &timer_, false, 0xFFFF) == kMenuBack) {
        remapAwait_ = -1;
        remapShow();
        return;
    }

    const PlayerManager* pm = PlayerManager::instance();
    const i32 slot = pm ? pm->keySlotJustPressed() : -1;
    if (slot == -1 || slot == 0) return;
    if (remapAssign(remapAwait_, slot)) {
        remapAwait_ = -1;
        zd_MenuSound(2);
        remapShow();
    } else {
        zd_MenuSound(3);
    }
}

// --- The display page (0x11) ---

void MainMenu::displayEnter() {
    // 0x101AA1E0
    pageReset();
    displayShow();
    displayValueShow();
}

void MainMenu::displayExit() {
    // 0x101AA260: the strip, the lists hidden (0x10009920), the brightness picture, the first row
    stripHide();
    zd_MenuListsHide();
    zd_MenuGammaShow(false);
    scroll_ = 0;
}

void MainMenu::displayShow() {
    // 0x101A9B00
    zd_MenuList list;
    list.button(0, 4, 0x52);
    list.button(1, 2, 0x9E);
    list.add(0x43, 0, 0x44);  // CROSSHAIR DISPLAY
    list.add(0xB7, 1, 0xB8);  // FOV
    list.add(0x45, 2, 0x46);  // BRIGHTNESS
    list.add(0xBB, 3, 0xBC);  // RESOLUTION
    list.add(0xF9, 4, 0xFA);  // FULLSCREEN
    list.add(0xBD, 6, 0xBE);  // VSYNC
    list.add(0x47, 7, 0x48);  // SUBTITLES DISPLAY
    list.show(selection_, 0, false, true);
}

void MainMenu::displayValueShow() {
    // 0x101AA2A0 ([I] its clamp of the resolution to vt+0x38 / +0x3C's: T115)
    const SaveManager* s = saves();
    if (!s) return;
    switch (zd_MenuListAction(selection_)) {
        case 0:
            zd_MenuChoiceShow(selection_, !s->optionBool("noCrosshair", false), 0x53, 0x54);
            break;
        case 1:
            zd_MenuPercentShow(selection_, s->optionInt("FOV", 60) - 50);
            break;
        case 2:
            zd_MenuPercentShow(selection_, s->optionInt("brightness", 60));
            break;
        case 3:
            zd_MenuScrollbarShow(selection_, 1, 2,
                                 std::to_string(s->optionInt("resolutionW", 1280)) + "x" +
                                     std::to_string(s->optionInt("resolutionH", 720)),
                                 "0xffffff");

            break;
        case 4:
            zd_MenuChoiceShow(selection_, s->optionBool("fullscreen", true), 0x53, 0x54);
            break;
        case 5:
            zd_MenuChoiceShow(selection_, s->optionBool("antialiasing", false), 0x53, 0x54);
            break;
        case 6:
            zd_MenuChoiceShow(selection_, s->optionBool("VSync", false), 0x53, 0x54);
            break;
        case 7:
            zd_MenuChoiceShow(selection_, !s->optionBool("noSubtitles", true), 0x53, 0x54);
            break;
        default:
            break;
    }
}

void MainMenu::displayUpdate() {
    // 0x101A9BF0
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    const i32 action = zd_MenuListAction(selection_);
    SaveManager* s = saves();

    if (popup_) {
        // The display-change notice: a confirm, back or a click closes it and leaves the page
        if (code != kMenuConfirm && code != kMenuBack && code != kMenuClickValue && code != kMenuClickLabel) return;
        zd_MenuPopupHide(false);
        popupShown_ = false;
        zd_MenuSound(3);
        transitionQueue(7, kTransition, -1);
        popup_ = false;

        // [I] The host applies the chosen presentation now (docs/deviations.md T115); the PC's takes
        // effect at the next launch, as the notice says
        if (s && g_lynutils_DisplayInterface)
            g_lynutils_DisplayInterface->zd_PresentationSet(
                u32(s->optionInt("resolutionW", 1280)), u32(s->optionInt("resolutionH", 720)),
                s->optionBool("fullscreen", true), s->optionBool("VSync", false));

        return;
    }

    switch (code) {
        case kMenuStart:
            if (inSession()) {
                zd_MenuGammaShow(false);
                pageResume();
            }

            return;
        case kMenuBack: {
            zd_MenuSound(3);
            zd_MenuGammaShow(false);
            optionsSave();
            stripHide();

            // The display the game runs with (universe +0x1124 / +0x1128 / +0x112C / +0x1123, the save's
            // command-line block at the launch) against the options: the same, back; else the notice
            // (0xFB) with its OK (99)
            const SaveManager::Running& running = s ? s->running() : SaveManager::Running{};
            if (s && running.width == s->optionInt("resolutionW", 1280) &&
                running.height == s->optionInt("resolutionH", 720) &&
                running.fullscreen == s->optionBool("fullscreen", true) &&
                running.vsync == s->optionBool("VSync", false)) {
                transitionQueue(7, kTransition, -1);
            } else {
                zd_MenuPopupShow(zd_MenuText(0xFB), zd_MenuText(99), "", 0, false);
                popupShown_ = true;
                popup_ = true;
            }

            // (the subtitles' change told to UbiServices: T128)
            return;
        }
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            zd_MenuSound(0);
            zd_MenuGammaShow(action == 2);
            displayValueShow();
            displayShow();

            return;
        case kMenuScrollUp:
            if (scrollBy(-1)) {
                selection_ = scroll_;
                displayShow();
                zd_MenuSound(4);
            }

            return;
        case kMenuScrollDown:
            if (scrollBy(1)) {
                selection_ = scroll_ + 7;
                displayShow();
                zd_MenuSound(4);
            }

            return;
        case kMenuDelete:
            zd_MenuSound(3);
            optionsReset(2);
            displayValueShow();
            return;
        default:
            break;
    }

    if (!adjusting(code) || !s) return;
    const bool up = increase(code);
    zd_MenuSound(4);
    switch (action) {
        case 0:
            s->optionBoolSet("noCrosshair", !s->optionBool("noCrosshair", false));
            break;
        case 1:
            s->optionIntSet("FOV", std::clamp(s->optionInt("FOV", 60) + (up ? 5 : -5), 40, 60));
            break;  // 0x1018E8E0

    // 0x1018E860
        case 2:
            s->optionIntSet("brightness", std::clamp(s->optionInt("brightness", 60) + (up ? 5 : -5), 0, 100));
            break;
        case 3:
            // The adapter's modes (vt+0x34): the current one's neighbour, the first when it isn't listed
            if (g_lynutils_DisplayInterface) {
                const auto modes = g_lynutils_DisplayInterface->zd_DisplayModesGet();
                if (!modes.empty()) {
                    i32 next = 0;
                    for (size_t i = 0; i < modes.size(); ++i)
                        if (i32(modes[i].first) == s->optionInt("resolutionW", 1280) &&
                            i32(modes[i].second) == s->optionInt("resolutionH", 720)) {
                            next = i32(i) + (up ? 1 : -1);
                            break;
                        }
                    const size_t n = size_t((next + i32(modes.size())) % i32(modes.size()));
                    s->optionIntSet("resolutionW", i32(modes[n].first));  // 0x1018E980
                    s->optionIntSet("resolutionH", i32(modes[n].second));
                }
            }

            break;
        case 4:
            s->optionBoolSet("fullscreen", !s->optionBool("fullscreen", true));
            break;
        case 5:
            s->optionBoolSet("antialiasing", !s->optionBool("antialiasing", false));
            break;  // 0x1018E2A0
        case 6:
            s->optionBoolSet("VSync", !s->optionBool("VSync", false));
            break;                // 0x1018E2B0
        case 7:
            s->optionBoolSet("noSubtitles", !s->optionBool("noSubtitles", true));
            break;
        default:
            break;
    }

    s->optionsApply();
    displayValueShow();
}

// --- The sound page (0x12) ---

void MainMenu::soundEnter() {
    // 0x101AE7D0
    pageReset();
    soundShow();
    soundValueShow();
}

void MainMenu::soundExit() {
    // 0x101AE850
    stripHide();
    scroll_ = 0;
}

void MainMenu::soundShow() {
    // 0x101AE4B0
    zd_MenuList list;
    list.button(0, 4, 0x52);
    list.button(1, 2, 0x9E);
    list.add(0x49, 0, 0x4A);  // SOUND OUTPUT
    list.add(0xF6, 1, 0xFC);  // VOLUME
    list.show(selection_, 0, false, true);
}

void MainMenu::soundValueShow() {
    // 0x101AE880 (0x1033612C: STEREO 0x7F, MONO 0x80)
    const SaveManager* s = saves();
    if (!s) return;
    switch (zd_MenuListAction(selection_)) {
        case 0:
            zd_MenuScrollbarShow(selection_, 1, 2, zd_MenuText(s->optionInt("soundOutput", 0) ? 0x80 : 0x7F),
                                 "0xffffff");
            break;
        case 1:
            zd_MenuPercentShow(selection_, s->optionInt("volume", 100));
            break;
        default:
            break;
    }
}

void MainMenu::soundUpdate() {
    // 0x101AE530
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    const i32 action = zd_MenuListAction(selection_);
    SaveManager* s = saves();

    switch (code) {
        case kMenuStart:
            if (inSession()) {
                zd_MenuGammaShow(false);
                pageResume();
            }

            return;
        case kMenuBack:
            zd_MenuSound(3);
            zd_MenuGammaShow(false);
            optionsSave();
            stripHide();
            transitionQueue(7, kTransition, -1);

            return;
        case kMenuScrollUp:
            if (scrollBy(-1)) {
                selection_ = scroll_;
                soundShow();
                zd_MenuSound(4);
            }

            return;
        case kMenuScrollDown:
            if (scrollBy(1)) {
                selection_ = scroll_ + 7;
                soundShow();
                zd_MenuSound(4);
            }

            return;
        case kMenuDelete:
            zd_MenuSound(3);
            optionsReset(3);
            soundValueShow();
            return;
        default:
            break;
    }

    if (moving(code)) {
        zd_MenuSound(0);
        soundValueShow();
        soundShow();
        return;
    }

    if (!adjusting(code) || !s) return;
    zd_MenuSound(4);
    if (action == 0)
        s->optionIntSet("soundOutput", (s->optionInt("soundOutput", 0) - 1) & 1);  // 0x1018E9A0
    else if (action == 1)
        s->optionIntSet("volume",
                        std::clamp(s->optionInt("volume", 100) + (increase(code) ? 5 : -5), 0, 100));  // 0x1018EAE0
    s->optionsApply();
    soundValueShow();
}

// --- The language page (0x13) ---

void MainMenu::languageEnter() {
    // 0x101AB4E0
    pageReset();
    languageShow();
    languageValueShow();
}

void MainMenu::languageShow() {
    // 0x101AB140: the footer BACK alone
    zd_MenuList list;
    list.button(0, 4, 0x52);
    list.button(1, 0, 0);
    list.button(2, 0, 0);
    list.add(0x50, 1, 0x51);  // MENUS & SUBTITLES
    list.add(0x4E, 0, 0x4F);  // VOICES
    list.show(selection_, 0, false, true);
}

void MainMenu::languageValueShow() {
    // 0x101AB5A0
    const i32 action = zd_MenuListAction(selection_);
    if (action == 0 || action == 1)
        zd_MenuScrollbarShow(selection_, 1, 2, zd_MenuText(language(0, action == 1)[1]), "0xffffff");
}

void MainMenu::languageUpdate() {
    // 0x101AB1D0
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    SaveManager* s = saves();
    if (popup_) {
        if (code != kMenuConfirm && code != kMenuBack) return;
        zd_MenuPopupHide(false);
        popupShown_ = false;
        zd_MenuSound(3);
        transitionQueue(7, kTransition, -1);
        popup_ = false;

        return;
    }

    if (code == kMenuBack) {
        // The languages against those the game runs with (+0x1130 / +0x1134): changed, the notice
        zd_MenuSound(3);
        const bool changed = s && (s->running().languageText != s->optionInt("languageText", 0) ||
                                   s->running().languageAudio != s->optionInt("languageAudio", 0));
        optionsSave();

        // (a change told to UbiServices: T128)
        stripHide();
        if (!changed) {
            transitionQueue(7, kTransition, -1);
            return;
        }

        zd_MenuPopupShow(zd_MenuText(0xFB), zd_MenuText(99), "", 0, false);
        popupShown_ = true;
        popup_ = true;
        return;
    }

    if (moving(code)) {
        zd_MenuSound(0);
    } else if (adjusting(code)) {
        const i32 action = zd_MenuListAction(selection_);
        zd_MenuSound(4);
        if ((action == 0 || action == 1) && s) {
            const bool text = action == 1;
            const bool back = code == kMenuLeft || code == kMenuStickLeft || code == kMenuClickLabel;
            s->optionIntSet(text ? "languageText" : "languageAudio", language(back ? -1 : 1, text)[0]);
            s->optionsApply();
        }
    } else {
        return;
    }

    languageValueShow();
    languageShow();
}

// --- The credits (0x14) ---

void MainMenu::creditsEnter() {
    // 0x101A9960: the movies' credits (the running text language 0x1A or 7 flagged), the credits
    // music (0x101AB600(1): the menu music off, the kit's item 2 on)
    selection_ = 0;
    timer_ = 0;
    const SaveManager* s = saves();
    const i32 language = s ? s->running().languageText : 0;
    const char* flag = language == 0x1A || language == 7 ? "1" : "0";

    creditsEnding_ = false;
    creditsTime_ = 0;
    creditsFinished_ = 0;
    zd_MenuEvent(7, "displayCreditsEvent", {"1", flag, "0"});
    const std::string title = zd_MenuText(0x52);
    zd_MenuEvent(8, "displayCreditsEvent", {"1", "4", title.c_str(), flag, "7500"});
    creditsMusicSet(true);
}

void MainMenu::creditsExit() {
    // 0x101A9AA0
    zd_MenuListsHide();
    zd_MenuEvent(8, "displayCreditsEvent", {"0"});
    zd_MenuEvent(7, "displayCreditsEvent", {"0"});
    creditsMusicSet(false);
}

void MainMenu::creditsMusicSet(bool on) {
    // 0x101AB600: the menu music off (its instance, +0xA4, is the credits' after an on); on: the
    // kit's item 2 played unless the instance plays; off: item 2's instances that follow the object
    // stopped (SND_Stop), the menu music on again
    musicSet(false);
    if (!g_AIFunctionTable || !g_ai_EngineInterface) return;
    zd_OBJ* source = g_ai_EngineInterface->zd_LevelObjectGet(0x8B0108E4);
    zd_MDF* kit = source ? g_AIFunctionTable->OBJ_MDFGet(source, 0x16, 0) : nullptr;
    if (!kit) return;
    if (on) {
        if (musicInstance_ != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(musicInstance_)) return;
        musicInstance_ = g_AIFunctionTable->SND_Play(kit, 2, source, 0);
        return;
    }

    g_AIFunctionTable->SND_Stop(kit, 2, source, 0);
    musicSet(true);
}

void MainMenu::creditsUpdate() {
    // 0x101A98A0: Back (cue 3, event 7 at once); the movie's "CreditsFinished" (the FIRe manager's
    // 0x102F33F0) counted, the first one starting a 500 countdown that the input timer is taken from
    // each update, then event 7
    if (zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF) == kMenuBack) {
        zd_MenuSound(3);
        machine_.post(7);
    }

    if (FireManager* fire = FireManager::instance())
        if (fire->commandGet("CreditsFinished") != 0) ++creditsFinished_;
    if (creditsFinished_ == 1) {
        creditsEnding_ = true;
        creditsFinished_ = 0;
        timer_ = 0;
        creditsTime_ = 500.0f;
    }

    if (!creditsEnding_) return;
    if (creditsTime_ > 0.0f)
        creditsTime_ -= timer_;
    else
        machine_.post(7);
}

// --- The Uplay rewards (0x15) ---

void MainMenu::rewardsEnter() {
    // 0x101AF670
    pageReset();
    rewardsShow();
}

void MainMenu::rewardsShow() {
    // 0x101AF340 -> 0x101B0850: each reward's row, locked ([I] no UbiServices, T128: vt+0x30 false):
    // "LABEL (LOCKED)" in capitals with the description 0x121; the footer's DEFAULT only on an
    // unlocked one; then its value (0x101AF6E0: none while locked)
    zd_MenuList list;
    const auto row = [&](i32 action, i32 rank) {
        std::string label = zd_MenuText(rank) + " (" + zd_MenuText(0x120) + ")";
        std::transform(label.begin(), label.end(), label.begin(),
                       [](unsigned char c) { return char(std::toupper(c)); });
        list.addText(label, action, zd_MenuText(0x121));  // 0x10006380
    };

    row(0, 100);   // ZOMBI Logo
    row(1, 0x68);  // Cricket bat sticker
    list.button(1, 0, 0);
    list.show(selection_, 0, false, true);
    stripHide();
}

void MainMenu::rewardsUpdate() {
    // 0x101AF3F0 (the locked rewards' confirm and clicks open UbiServices' overlay: none here)
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, true, 0xFFFF);
    if (code == kMenuStart) {
        if (inSession()) pageResume();
        return;
    }

    if (code == kMenuBack) {
        zd_MenuSound(3);
        optionsSave();
        stripHide();
        transitionQueue(7, kTransition, -1);

        return;
    }

    if (moving(code)) {
        zd_MenuSound(0);
        rewardsShow();
    }
}

}  // namespace rabbids
