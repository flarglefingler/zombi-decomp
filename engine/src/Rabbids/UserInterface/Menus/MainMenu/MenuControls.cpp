#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"

#include <algorithm>
#include <vector>

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/StringStruct.h"

// MenuControls (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   menu_input.cpp                 (no class of its own)
//   menu_list.cpp                  (no class of its own)

namespace Rabbids {

namespace {

// 0x10009A60's record on its stack, which each device's reader fills
struct Record {
    i32 code = 0;           // +0x00
    i32 selection = 0;      // +0x04
    u32 count = 0;          // +0x08
    f32 timer = 0;          // +0x0C
    bool cursor = false;    // +0x10: the menu's +0xCC; a key or pad code clears it
    i32 device = 0;         // +0x14: 3 the keyboard, 1 the controller, 2 a pad, 4 the mouse
    i32 pad = 0;            // +0x18
    f32 mouseX = 0, mouseY = 0;  // +0x1C, +0x20: io::Interface vt+0xB8
    bool moved = false;     // +0x24: IO_MouseMove not zero
    bool zones = false;     // +0x25: the fourth argument
};

bool keyEdge(u32 vk) { return g_AIFunctionTable->IO_KeyboardKeyJustPressed(vk) != 0; }
bool keyHeld(u32 vk) { return g_AIFunctionTable->IO_KeyboardKeyPressed(vk) != 0; }

bool keyboard(Record& r) {
    // 0x10007D40: Return (and VK 0x0E) confirms and Esc goes back without touching the timer; each
    // arrow and Delete acts on its press, or held while the timer is past 0.2 s, and resets it
    if (keyEdge(0x0D) || keyEdge(0x0E))
        r.code = kMenuConfirm;
    else if (keyEdge(0x1B))
        r.code = kMenuBack;
    else {
        const auto repeat = [&](u32 vk) { return keyEdge(vk) || (keyHeld(vk) && r.timer > 0.2f); };
        if (repeat(0x26)) {
            --r.selection;
            r.code = kMenuUp;
            r.timer = 0;
        } else if (repeat(0x28)) {
            ++r.selection;
            r.code = kMenuDown;
            r.timer = 0;
        } else if (repeat(0x27)) {
            r.code = kMenuRight;
            r.timer = 0;
        } else if (repeat(0x25)) {
            r.code = kMenuLeft;
            r.timer = 0;
        } else if (repeat(0x2E)) {
            r.code = kMenuDelete;
            r.timer = 0;
        } else if (r.code == 0)
            return false;
    }

    r.cursor = false;
    r.device = 3;
    r.pad = 0;
    return true;
}

bool controller(Record&) {
    // 0x10007270: the menu's own player controller (+0xBC, made by 0x101AFF50 through 0x102D90A0
    // with action set 2): its actions 0x200 (confirm, or back when the pad's buttons are swapped),
    // 0x201, 0x202 / 0x203 (up / down, repeated past 0.2 s), 0x204 / 0x207 (right / left), through
    // its input map. [I] That controller isn't made here (docs/deviations.md T122): nothing reads
    return false;
}

bool pads(Record& r) {
    // 0x100079B0: the first pad that exists and is in use (io vt+0x2C / +0x64) and gives a code; the
    // sticks are only read past 0.2 s. io vt+0xC (0xB84580) counts 7 pads
    if (!g_io_Interface) return false;
    constexpr bool kSwapped = false;  // ai::EngineInterface vt+0x88 (0x6DB370: false on PC)
    for (i32 pad = 0; pad < 7; ++pad) {
        if (!g_io_Interface->padExists(pad) || !g_io_Interface->padInUse(pad)) continue;
        Gear::Vec3 left{}, right{};
        if (r.timer > 0.2f) {
            g_io_Interface->padStick(&left, pad, 0);
            g_io_Interface->padStick(&right, pad, 1);
        }

        const auto pressed = [&](u32 mask) { return g_io_Interface->padJustPressed(pad, mask); };
        if (pressed(0x200))
            r.code = kMenuStart;
        else if (pressed(1))
            r.code = kSwapped ? kMenuBack : kMenuConfirm;
        else if (pressed(2))
            r.code = kSwapped ? kMenuConfirm : kMenuBack;
        else if (pressed(0x1000) || left.y > 0.5f) {
            --r.selection;
            r.timer = 0;
            r.code = kMenuUp;
        } else if (right.y > 0.5f) {
            --r.selection;
            r.timer = 0;
            r.code = kMenuStickUp;
        } else if (pressed(0x4000) || left.y < -0.5f) {
            ++r.selection;
            r.timer = 0;
            r.code = kMenuDown;
        } else if (right.y < -0.5f) {
            ++r.selection;
            r.timer = 0;
            r.code = kMenuStickDown;
        } else if (pressed(0x2000) || left.x > 0.5f) {
            r.timer = 0;
            r.code = kMenuRight;
        } else if (right.x > 0.5f) {
            r.timer = 0;
            r.code = kMenuStickRight;
        } else if (pressed(0x8000) || left.x < -0.5f) {
            r.timer = 0;
            r.code = kMenuLeft;
        } else if (right.x < -0.5f) {
            r.timer = 0;
            r.code = kMenuStickLeft;
        } else if (pressed(8))
            r.code = kMenuDelete;
        else if (pressed(4))
            r.code = kMenuPadX;

        if (r.code == 0) continue;
        r.pad = pad;
        r.cursor = false;
        r.device = 2;

        return true;
    }

    return false;
}

// io::Interface vt+0xB0 (0xBA0B20 -> 0x45EF90): the mouse button just pressed, the AI table's
// IO_MouseButtonJustPressed (0x6BDE40 -> 0x45EF90) here
bool click() { return g_AIFunctionTable->IO_MouseButtonJustPressed(1) != 0; }

bool popupMouse(Record& r, MainMenu& menu) {
    // 0x100081F0: over the popup's buttons (dps_mainmenu_popup_left a valid element, the pointer in
    // 0.35..0.65 x 0.52..0.59) a click picks the half under the pointer (+0x226) and confirms; a move
    // across the middle gives Right or Left, as the arrows toggle it
    const i32 element = g_FIRe_FIRe_Interface->movieElementCreate(8, "dps_mainmenu_popup_left");
    if (element >= 0 && g_FIRe_FIRe_Interface->isMovieElementValid(8, element) && r.mouseY > 0.52f &&
        r.mouseY < 0.59f && r.mouseX > 0.35f && r.mouseX < 0.65f) {
        const bool rightHalf = r.mouseX >= 0.5f;
        if (click()) {
            menu.popupChoiceSet(rightHalf);
            r.code = kMenuConfirm;
        } else if (r.moved && rightHalf && !menu.popupChoice()) {
            r.code = kMenuRight;
        } else if (r.moved && !rightHalf && menu.popupChoice()) {
            r.code = kMenuLeft;
        }
    }

    if (r.code == 0) return false;
    r.device = 4;
    r.pad = 0;
    return true;
}

// 0x10006CC0: a HUD_MENU element's rectangle, the stage origin (2475.65, 354.85) added and divided by
// the 1280 x 720 viewport; false when the element isn't valid
bool rect(const char* name, f32& x, f32& y, f32& w, f32& h) {
    x = y = w = h = 0;
    const i32 element = g_FIRe_FIRe_Interface->movieElementCreate(8, name);
    if (element < 0 || !g_FIRe_FIRe_Interface->isMovieElementValid(8, element)) return false;
    g_FIRe_FIRe_Interface->movieElementPosGet(8, element, &x, &y);
    g_FIRe_FIRe_Interface->movieElementSizeGet(8, element, &w, &h);
    x = (x + 2475.65f) * 0.00078125f;
    y = (y + 354.85f) * 0.0013888889f;
    w *= 0.00078125f;
    h *= 0.0013888889f;

    return true;
}

void rows(Record& r, const MainMenu& menu) {
    // 0x10007F70: every row's element (dps_mainmenu_item and the character '0' + the row: rows from
    // 10 on name ':', ';'... which the movie hasn't), its band from its top down its height, cut to
    // the distance from the previous row's top; the last band under the pointer is the row hovered,
    // counted from the list's first row shown (+0x244)
    const i32 start = menu.scrollStart();
    u32 hit = r.count;
    i32 zone = -1;
    f32 previousY = 0;

    for (u32 row = 0; row < r.count; ++row) {
        char name[] = "dps_mainmenu_itemX";
        name[17] = char('0' + row);
        f32 x, y, w, h;
        const bool valid = rect(name, x, y, w, h);
        if (previousY != 0.0f && (y - previousY) - h < 0.0f) h = y - previousY;
        previousY = y;
        if (!valid || r.mouseY < y || r.mouseY >= y + h) continue;
        hit = u32(start) + row;
        if (!r.zones) continue;

        // The zones from the row's right edge: its label (0) from 1.045 left of it to 0.03 right
        // of it, its value (1) from there to 1.105 right
        const f32 right = x + w;
        if (r.mouseX >= right - 1.125f + 0.08f && r.mouseX < right - 0.05f + 0.08f)
            zone = 0;
        else if (r.mouseX >= right - 0.05f + 0.08f && r.mouseX < right + 1.025f + 0.08f)
            zone = 1;
    }

    if (hit < r.count) {
        if (click()) {
            r.selection = i32(hit);
            r.code = zone == 0 ? kMenuClickLabel : zone == 1 ? kMenuClickValue : kMenuConfirm;
        } else if (r.moved && i32(hit) != r.selection) {
            r.selection = i32(hit);
            r.code = kMenuDown;
        }
    } else if (r.count == 0) {
        if (click()) r.code = kMenuStart;
    } else if (r.count > 8 && click()) {
        r.code = r.mouseY >= 0.5f ? kMenuScrollDown : kMenuScrollUp;
    }

    if (r.code == 0) return;
    r.device = 4;
    r.pad = 0;
}

}  // namespace

i32 menuInputRead(i32* selection, u32 count, f32* timer, bool zones, u32 mask) {
    // 0x10009A60
    GameFlow* flow = GameFlow::instance();
    if (!flow || !g_AIFunctionTable) return 0;
    MainMenu& menu = flow->mainMenu();
    Record r;
    r.selection = *selection;
    r.count = count;
    r.timer = *timer;
    r.cursor = menu.cursorShown();  // 0x101A6CE0
    if (g_io_Interface) {
        Gear::Vec3 pointer{};
        g_io_Interface->mousePosition(&pointer);  // io::Interface vt+0xB8
        r.mouseX = pointer.x;
        r.mouseY = pointer.y;
    }

    Gear::Vec3 move{};
    g_AIFunctionTable->IO_MouseMove(&move);
    r.moved = move.x != 0 || move.y != 0;
    r.zones = zones;

    // 0x10001BB0: the game's display the active window (GetActiveWindow), and the timer past 0.05 s
    const bool active = !g_io_Interface || g_io_Interface->windowActive();
    if (active && r.timer >= 0.05f) {
        if (!((mask & 4) && keyboard(r)) && !((mask & 2) && controller(r)) && !((mask & 8) && pads(r)) && (mask & 1) &&
            g_FIRe_FIRe_Interface && !popupMouse(r, menu))
            rows(r, menu);
    } else {
        r.code = 0;
    }

    const bool cursor = r.cursor || r.code != 0;
    menu.cursorShownSet(cursor);  // 0x101AFED0
    if (cursor) {
        // The pointer: STR's "/FFFFFFFF/+" (the AI table's STR_DisplayViewport_W) at the mouse less
        // (0.01, 0.04), option 0x3727C5AC, viewport 0 (docs/deviations.md T118)
        Gear::Vec3 at{r.mouseX - 0.01f, r.mouseY - 0.04f, 0};
        g_AIFunctionTable->STR_DisplayViewport_W(u"/FFFFFFFF/+", &at, 0x3727C5AC, 0);
    }

    if (count == 0)
        *selection = 0;
    else if (count < 9)
        *selection = i32((u32(r.selection) + count) % count);
    else
        *selection = std::min(std::max(r.selection, 0), i32(count) - 1);
    *timer = r.timer;

    return r.code;
}

namespace {
// DAT_1035C1B8 / DAT_1035C1B0: the shown list's actions and row count
std::array<i32, MenuList::kRows> g_actions = [] {
    std::array<i32, MenuList::kRows> a{};
    a.fill(-1);
    return a;
}();
u32 g_count = 0;

// 0x10356270: the footer's style strings (0 "10", n "n")
std::string styleString(i32 style) { return style == 0 ? "10" : std::to_string(style); }

// ai::EngineInterface vt+0x88 (0x6DB370 returns 0 on PC): the pad's confirm and back swapped.
// 0x10006550 swaps the footer styles 4 and 5 and 0x100079B0 the A and B codes when it's set.
constexpr bool kButtonsSwapped = false;
}  // namespace

std::string menuText(i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    return StringStruct::textOf(bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr, 5, rank,
                                0);
}

const char* menuBackground() {
    Universe* u = Universe::instance();
    return u && (u->gameFlow().flags() & 1u) ? "1" : "0";
}

void menuSound(i32 item) {
    // 0x100099F0: the in-session flag selects the game manager (nothing without one), else the
    // outgame manager; each plays the item untracked through its sound helper (0x1003A180)
    Universe* u = Universe::instance();
    if (u && (u->gameFlow().flags() & 1u)) {
        if (GameManager* game = GameManager::instance())
            game->ingameMenuSounds().playItem(item, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    } else if (OutgameManager* out = OutgameManager::instance()) {
        out->sound(item);
    }
}

void menuEvent(u32 player, const char* name, std::initializer_list<const char*> args) {
    if (!g_FIRe_FIRe_Interface) return;
    std::vector<const char*> a(args);
    g_FIRe_FIRe_Interface->eventCall(player, name, u16(a.size()), a.data());
}

MenuList::MenuList() { actions_.fill(-1); }

void MenuList::add(i32 rank, i32 action, i32 descriptionRank) {
    // 0x100062E0: the description's text (none for rank 0), the label's; the row appended
    if (count_ >= kRows) return;
    labels_[count_] = menuText(rank);
    actions_[count_] = action;
    descriptions_[count_] = descriptionRank ? menuText(descriptionRank) : std::string();
    ++count_;
}

void MenuList::addKey(const std::string& label, i32 action, const std::string& key) {
    // 0x100063B0
    if (count_ >= kRows) return;
    labels_[count_] = label;
    actions_[count_] = action;
    keys_[count_] = key;
    ++count_;
}

void MenuList::addDescribed(i32 action, i32 descriptionRank) {
    // 0x10006290
    if (count_ >= kRows) return;
    labels_[count_].clear();
    actions_[count_] = action;
    descriptions_[count_] = descriptionRank ? menuText(descriptionRank) : std::string();
    ++count_;
}

void MenuList::addText(const std::string& label, i32 action, const std::string& description) {
    // 0x10006380
    if (count_ >= kRows) return;
    labels_[count_] = label;
    actions_[count_] = action;
    descriptions_[count_] = description;
    ++count_;
}

void MenuList::describe(i32 rank) { description_ = menuText(rank); }

void MenuList::show(i32 selection, i32 start, bool keymapping, bool highlight) const {
    // 0x10006550
    std::array<std::string, 21> a{};
    a[0] = "1";
    a[1] = std::to_string(highlight ? selection - start + 1 : 0);
    a[2] = transition_ ? "1" : "0";
    a[3] = menuBackground();
    a[4] = "0";  // 0x102DC9D0(0): the online (Uplay) menu skin, never unlocked on this host

    // The list's description, else the selected row's (the row's slot read as it is, [I] empty past
    // the count where the DLL reads its stack list's leftovers)
    if (!description_.empty())
        a[5] = description_;
    else if (selection >= 0 && u32(selection) < count_)
        a[5] = descriptions_[size_t(selection)];
    for (i32 j = 0; j < 8; ++j) {
        const i32 row = start + j;
        if (row >= 0 && u32(row) < count_) a[size_t(6 + j)] = labels_[size_t(row)];
    }

    for (size_t j = 0; j < 3; ++j) {
        i32 style = buttonStyles_[j];
        if (kButtonsSwapped) style = style == 5 ? 4 : style == 4 ? 5 : style;
        a[14 + 2 * j] = styleString(style);
        a[15 + 2 * j] = buttonRanks_[j] ? menuText(buttonRanks_[j]) : std::string();
    }

    std::array<const char*, 21> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->eventCall(8, "displaySoloMultiEvent", 21, argv.data());
    g_actions = actions_;
    g_count = count_;
    if (keymapping) {
        // 0x10006410: "1" and the keys of the eight rows shown
        std::array<std::string, 9> k{};
        k[0] = "1";
        for (i32 j = 0; j < 8; ++j) {
            const i32 row = start + j;
            if (row >= 0 && u32(row) < count_) k[size_t(1 + j)] = keys_[size_t(row)];
        }

        std::array<const char*, 9> kv{};
        for (size_t j = 0; j < k.size(); ++j) kv[j] = k[j].c_str();
        if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->eventCall(8, "displayKeymappingEvent", 9, kv.data());
    }

    const bool more = u32(start) < count_ - 8 && count_ > 8;
    menuEvent(8, "displayScrollEvent", {start != 0 ? "1" : "0", more ? "1" : "0"});
}

i32 menuListAction(i32 row) { return row >= 0 && u32(row) < g_actions.size() ? g_actions[size_t(row)] : -1; }
u32 menuListCount() { return g_count; }

void menuTransitionShow(i32 selection) {
    // 0x101AFAD0: the background flag in session unless the online skin is selected (0x102DC9D0(0)
    // and the menu's +0xE0: never on this host)
    const std::string row = std::to_string(selection == -1 ? 0 : selection + 1);
    const char* background = menuBackground();
    std::array<const char*, 21> a{"1", row.c_str(), "1", background, "0", "",   "", "",   "", "", "",
                                  "",  "",          "",  "10",       "",  "10", "", "10", "", ""};

    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->eventCall(8, "displaySoloMultiEvent", 21, a.data());
    menuEvent(7, "displaySoloMultiDRCEvent", {"1", background});
    menuEvent(8, "hideMultiplayerElementsEvent", {});
    menuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void menuScrollbarShow(i32 row, i32 value, i32 count, const std::string& text, const char* colour) {
    // 0x10008740
    const std::string r = std::to_string(row + 1);
    const std::string position = std::to_string(row == -1 ? 1 : (value - 1) * (100 / (count - 1)) + 2);
    menuEvent(8, "displaySoloMultiScrollbarEvent", {r.c_str(), position.c_str(), text.c_str(), colour});
    menuEvent(7, "displaySoloMultiScrollbarDRCEvent", {r.c_str(), position.c_str(), text.c_str(), colour});
}

void menuChoiceShow(i32 row, bool first, i32 firstRank, i32 secondRank) {
    // 0x10009190(row, first, firstRank, secondRank, colour): the rank's text in the strip
    menuScrollbarShow(row, 1, 2, menuText(first ? firstRank : secondRank), "0xffffff");
}

void menuPercentShow(i32 row, i32 percent) {
    // 0x100087F0
    menuScrollbarShow(row, 1, 2, std::to_string(percent) + " %", "0xffffff");
}

void menuListsHide() {
    menuEvent(8, "displaySoloMultiEvent", {"0"});
    menuEvent(7, "displaySoloMultiDRCEvent", {"0"});
    menuEvent(8, "hideMultiplayerElementsEvent", {});
    menuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void menuGammaShow(bool on) {
    // 0x10008430
    menuEvent(8, "displaySoloMultiGammaPicEvent", {on ? "1" : "0", "1"});
}

void menuPopupShow(const std::string& title, const std::string& first, const std::string& second, i32 choice,
                   bool flag) {
    const std::string c = std::to_string(choice);
    menuEvent(8, "SetMainMenuPopupEvent",
              {"1", title.c_str(), first.c_str(), second.c_str(), c.c_str(), "0", flag ? "1" : "0", "0", ""});
}

void menuPopupHide(bool flag) {
    menuEvent(8, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", flag ? "1" : "0", "0", ""});
}

}  // namespace Rabbids
