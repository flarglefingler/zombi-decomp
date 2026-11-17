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
#include "Rabbids/UserInterface/DialogManager.h"

// The PC menus' shared input reader and row list (header: MenuControls.h; the DLL's menu code, in DLL order).
//   - menuInputRead (0x10009A60) reads the keyboard, the pads and the mouse for the page that calls it and returns
//     one MenuCode, moving the page's selection with it. The device readers are the file-local read* functions:
//     readKeyboard (0x10007D40), readController (0x10007270), readPads (0x100079B0), readPopupMouse (0x100081F0)
//     and rows (0x10007F70: the mouse over the list's rows).
//   - MenuList (0x100060C0...) is the page's row list: the rows are added, then shown as displaySoloMultiEvent
//     (0x10006550) with the actions kept in two globals for the page's input.
//   - the menu* functions send the small HUD_MENU events every page uses: the text, the cues, the popup, the value
//     strips and the transition frame.
// Was: menu_input.cpp (no class of its own), menu_list.cpp (no class of its own).
// Specified in docs/gameplay/flow/front_end.md (sections 2 and 3).

namespace Rabbids {

namespace {

// ---- The input reader's numbers --------------------------------------------------------------------------------

// The HUD_MENU movie's FIRe player (the menu events' first argument)
constexpr u32 kHudMenuPlayer = 8;

// The HUD_MENU_COMMANDER movie's FIRe player: the DRC (GamePad) twin of every list event
constexpr u32 kHudMenuCommanderPlayer = 7;

// 0x10001BB0 and the readers: nothing is read while the page's input timer is under 0.05 s; a held arrow or Delete
// repeats once it is past 0.2 s (the pads' sticks are only read then); a stick counts when it is past 0.5
constexpr f32 kMinInputInterval = 0.05f;
constexpr f32 kRepeatDelay = 0.2f;
constexpr f32 kStickThreshold = 0.5f;

// The rows the HUD_MENU list shows at a time: a list of more says its selection clamps and a click beside it scrolls
constexpr u32 kVisibleRows = 8;

// Windows virtual keys (0x10007D40)
constexpr u32 kKeyReturn = 0x0D;
constexpr u32 kKeyReturnAlternate = 0x0E;  // [V] the DLL tests this one too (VK 0x0E is unassigned)
constexpr u32 kKeyEscape = 0x1B;
constexpr u32 kKeyLeft = 0x25;
constexpr u32 kKeyUp = 0x26;
constexpr u32 kKeyRight = 0x27;
constexpr u32 kKeyDown = 0x28;
constexpr u32 kKeyDelete = 0x2E;

// The pad's button masks (0x100079B0; the same LyN masks as PlayerManager's)
constexpr u32 kPadButtonA = 0x1;
constexpr u32 kPadButtonB = 0x2;
constexpr u32 kPadButtonX = 0x4;
constexpr u32 kPadButtonY = 0x8;
constexpr u32 kPadButtonStart = 0x200;
constexpr u32 kPadDpadUp = 0x1000;
constexpr u32 kPadDpadRight = 0x2000;
constexpr u32 kPadDpadDown = 0x4000;
constexpr u32 kPadDpadLeft = 0x8000;

// The pads the reader tries (io vt+0xC counts 0xB84580: 7) and their sticks (io vt+0x30's third argument)
constexpr i32 kPadCount = 7;
constexpr i32 kLeftStick = 0;
constexpr i32 kRightStick = 1;

// Record::device: the device that gave the code (1, the menu's own controller, is never made here)
constexpr i32 kDeviceKeyboard = 3;
constexpr i32 kDevicePad = 2;
constexpr i32 kDeviceMouse = 4;

// The mouse: the viewport is 1280 x 720 and the HUD_MENU movie's stage origin is (2475.65, 354.85) (0x10006CC0)
constexpr f32 kStageOriginX = 2475.65f;
constexpr f32 kStageOriginY = 354.85f;
constexpr f32 kViewportWidthInverse = 0.00078125f;     // 1 / 1280
constexpr f32 kViewportHeightInverse = 0.0013888889f;  // 1 / 720

// Half of the viewport: the popup's two halves in x, the list's two halves in y
constexpr f32 kViewportMiddle = 0.5f;

// The popup's buttons' hit box (0x100081F0), as fractions of the viewport
constexpr f32 kPopupLeft = 0.35f;
constexpr f32 kPopupRight = 0.65f;
constexpr f32 kPopupTop = 0.52f;
constexpr f32 kPopupBottom = 0.59f;

// The row elements' names (0x10007F70): "dps_mainmenu_item" and the row's digit at this index
constexpr size_t kRowNameDigitIndex = 17;

// The rows' click zones from a row's right edge (0x10007F70): the label's from kLabelZoneStart left of it to
// kValueZoneStart left of it, the value's from there to kValueZoneEnd right of it, all shifted by kZoneShift
constexpr f32 kLabelZoneStart = 1.125f;
constexpr f32 kValueZoneStart = 0.05f;
constexpr f32 kValueZoneEnd = 1.025f;
constexpr f32 kZoneShift = 0.08f;

// The pointer (0x10009A60): drawn at the mouse less this offset, with this display option
constexpr f32 kPointerOffsetX = 0.01f;
constexpr f32 kPointerOffsetY = 0.04f;
constexpr i64 kPointerOption = 0x3727C5AC;  // [I] the STR option the DLL passes (a float's bits, as the AI table says)

// The game flow's flag bit 0, "in session" (GF+0x84): the menus' cues and background differ in it
constexpr u32 kInSessionFlag = 1u;

// ---- The menu text and the cues ---------------------------------------------------------------------------------

// The menu bank's text file (0x10006230: TextGet on the localization menu bank, file 5)
constexpr i32 kMenuTextFile = 5;

// The flags the menu's cues pass to SND_Play (0x100099F0: 0xFFFFFFFF)
constexpr i64 kCueFlags = i64(0xFFFFFFFFu);

// ---- The row list's strings (0x10006550) ------------------------------------------------------------------------

// displaySoloMultiEvent's 21 strings: 0 shown, 1 the highlighted row, 2 the transition, 3 the background, 4 the
// online skin, 5 the description, 6..13 the eight rows' labels, then three buttons of 2 strings (style, label)
constexpr size_t kListStrings = 21;
constexpr i32 kListFirstRowString = 6;
constexpr size_t kListFirstButtonString = 14;

// displayKeymappingEvent's 9 strings: 0 shown, 1..8 the keys of the eight rows
constexpr size_t kKeymappingStrings = 9;

// The slider's strip (0x10008740): its position runs from 2 in steps of 100 / (count - 1)
constexpr i32 kSliderRange = 100;
constexpr i32 kSliderOrigin = 2;

// 0x10009A60's record on its stack, which each device's reader fills
struct Record {
    i32 code = 0;  // +0x00
    i32 selection = 0;  // +0x04
    u32 count = 0;  // +0x08
    f32 timer = 0;  // +0x0C
    bool cursor = false;  // +0x10: the menu's +0xCC; a key or pad code clears it
    i32 device = 0;  // +0x14: 3 the keyboard, 1 the controller, 2 a pad, 4 the mouse
    i32 pad = 0;  // +0x18
    f32 mouseX = 0;  // +0x1C: io::Interface vt+0xB8
    f32 mouseY = 0;  // +0x20
    bool moved = false;  // +0x24: IO_MouseMove not zero
    bool zones = false;  // +0x25: the fourth argument
};

bool keyJustPressed(u32 virtualKey) { return g_AIFunctionTable->IO_KeyboardKeyJustPressed(virtualKey) != 0; }
bool keyDown(u32 virtualKey) { return g_AIFunctionTable->IO_KeyboardKeyPressed(virtualKey) != 0; }

bool readKeyboard(Record& record) {
    // 0x10007D40: Return (and VK 0x0E) confirms and Esc goes back without touching the timer; each
    // arrow and Delete acts on its press, or held while the timer is past 0.2 s, and resets it
    if (keyJustPressed(kKeyReturn) || keyJustPressed(kKeyReturnAlternate)) {
        record.code = kMenuConfirm;
    } else if (keyJustPressed(kKeyEscape)) {
        record.code = kMenuBack;
    } else {
        const auto repeats = [&](u32 virtualKey) {
            return keyJustPressed(virtualKey) || (keyDown(virtualKey) && record.timer > kRepeatDelay);
        };

        if (repeats(kKeyUp)) {
            --record.selection;
            record.code = kMenuUp;
            record.timer = 0;
        } else if (repeats(kKeyDown)) {
            ++record.selection;
            record.code = kMenuDown;
            record.timer = 0;
        } else if (repeats(kKeyRight)) {
            record.code = kMenuRight;
            record.timer = 0;
        } else if (repeats(kKeyLeft)) {
            record.code = kMenuLeft;
            record.timer = 0;
        } else if (repeats(kKeyDelete)) {
            record.code = kMenuDelete;
            record.timer = 0;
        } else if (record.code == 0) {
            return false;
        }
    }

    record.cursor = false;
    record.device = kDeviceKeyboard;
    record.pad = 0;

    return true;
}

bool readController(Record&) {
    // 0x10007270: the menu's own player controller (+0xBC, made by 0x101AFF50 through 0x102D90A0
    // with action set 2): its actions 0x200 (confirm, or back when the pad's buttons are swapped),
    // 0x201, 0x202 / 0x203 (up / down, repeated past 0.2 s), 0x204 / 0x207 (right / left), through
    // its input map. [I] That controller isn't made here (docs/deviations.md T122): nothing reads
    return false;
}

bool readPads(Record& record) {
    // 0x100079B0: the first pad that exists and is in use (io vt+0x2C / +0x64) and gives a code; the
    // sticks are only read past 0.2 s. io vt+0xC (0xB84580) counts 7 pads
    if (!g_io_Interface) return false;

    constexpr bool kSwapped = false;  // ai::EngineInterface vt+0x88 (0x6DB370: false on PC)
    for (i32 pad = 0; pad < kPadCount; ++pad) {
        if (!g_io_Interface->padExists(pad) || !g_io_Interface->padInUse(pad)) continue;

        Gear::Vec3 left{};
        Gear::Vec3 right{};
        if (record.timer > kRepeatDelay) {
            g_io_Interface->padStick(&left, pad, kLeftStick);
            g_io_Interface->padStick(&right, pad, kRightStick);
        }

        const auto pressed = [&](u32 mask) { return g_io_Interface->padJustPressed(pad, mask); };
        if (pressed(kPadButtonStart)) {
            record.code = kMenuStart;
        } else if (pressed(kPadButtonA)) {
            record.code = kSwapped ? kMenuBack : kMenuConfirm;
        } else if (pressed(kPadButtonB)) {
            record.code = kSwapped ? kMenuConfirm : kMenuBack;
        } else if (pressed(kPadDpadUp) || left.y > kStickThreshold) {
            --record.selection;
            record.timer = 0;
            record.code = kMenuUp;
        } else if (right.y > kStickThreshold) {
            --record.selection;
            record.timer = 0;
            record.code = kMenuStickUp;
        } else if (pressed(kPadDpadDown) || left.y < -kStickThreshold) {
            ++record.selection;
            record.timer = 0;
            record.code = kMenuDown;
        } else if (right.y < -kStickThreshold) {
            ++record.selection;
            record.timer = 0;
            record.code = kMenuStickDown;
        } else if (pressed(kPadDpadRight) || left.x > kStickThreshold) {
            record.timer = 0;
            record.code = kMenuRight;
        } else if (right.x > kStickThreshold) {
            record.timer = 0;
            record.code = kMenuStickRight;
        } else if (pressed(kPadDpadLeft) || left.x < -kStickThreshold) {
            record.timer = 0;
            record.code = kMenuLeft;
        } else if (right.x < -kStickThreshold) {
            record.timer = 0;
            record.code = kMenuStickLeft;
        } else if (pressed(kPadButtonY)) {
            record.code = kMenuDelete;
        } else if (pressed(kPadButtonX)) {
            record.code = kMenuPadX;
        }

        if (record.code == 0) continue;
        record.pad = pad;
        record.cursor = false;
        record.device = kDevicePad;

        return true;
    }

    return false;
}

// io::Interface vt+0xB0 (0xBA0B20 -> 0x45EF90): the mouse button just pressed, the AI table's
// IO_MouseButtonJustPressed (0x6BDE40 -> 0x45EF90) here
bool mouseClicked() { return g_AIFunctionTable->IO_MouseButtonJustPressed(1) != 0; }

bool readPopupMouse(Record& record, MainMenu& menu) {
    // 0x100081F0: over the popup's buttons (dps_mainmenu_popup_left a valid element, the pointer in
    // 0.35..0.65 x 0.52..0.59) a click picks the half under the pointer (+0x226) and confirms; a move
    // across the middle gives Right or Left, as the arrows toggle it
    const i32 element = g_FIRe_FIRe_Interface->movieElementCreate(kHudMenuPlayer, "dps_mainmenu_popup_left");
    if (element >= 0 && g_FIRe_FIRe_Interface->isMovieElementValid(kHudMenuPlayer, element) &&
        record.mouseY > kPopupTop && record.mouseY < kPopupBottom && record.mouseX > kPopupLeft &&
        record.mouseX < kPopupRight) {
        const bool rightHalf = record.mouseX >= kViewportMiddle;
        if (mouseClicked()) {
            menu.popupChoiceSet(rightHalf);
            record.code = kMenuConfirm;
        } else if (record.moved && rightHalf && !menu.popupChoice()) {
            record.code = kMenuRight;
        } else if (record.moved && !rightHalf && menu.popupChoice()) {
            record.code = kMenuLeft;
        }
    }

    if (record.code == 0) return false;
    record.device = kDeviceMouse;
    record.pad = 0;

    return true;
}

// 0x10006CC0: a HUD_MENU element's rectangle, the stage origin (2475.65, 354.85) added and divided by
// the 1280 x 720 viewport; false when the element isn't valid
bool elementRect(const char* name, f32& x, f32& y, f32& width, f32& height) {
    x = y = width = height = 0;
    const i32 element = g_FIRe_FIRe_Interface->movieElementCreate(kHudMenuPlayer, name);
    if (element < 0 || !g_FIRe_FIRe_Interface->isMovieElementValid(kHudMenuPlayer, element)) return false;

    g_FIRe_FIRe_Interface->movieElementPosGet(kHudMenuPlayer, element, &x, &y);
    g_FIRe_FIRe_Interface->movieElementSizeGet(kHudMenuPlayer, element, &width, &height);
    x = (x + kStageOriginX) * kViewportWidthInverse;
    y = (y + kStageOriginY) * kViewportHeightInverse;
    width *= kViewportWidthInverse;
    height *= kViewportHeightInverse;

    return true;
}

// The name `rows` stays: the compiler names the function's `name[]` constant after it, and a rename would show in the
// object comparison of the rewrite.
void rows(Record& record, const MainMenu& menu) {
    // 0x10007F70: every row's element (dps_mainmenu_item and the character '0' + the row: rows from
    // 10 on name ':', ';'... which the movie hasn't), its band from its top down its height, cut to
    // the distance from the previous row's top; the last band under the pointer is the row hovered,
    // counted from the list's first row shown (+0x244)
    const i32 start = menu.scrollStart();
    u32 hit = record.count;
    i32 zone = -1;
    f32 previousY = 0;

    for (u32 row = 0; row < record.count; ++row) {
        char name[] = "dps_mainmenu_itemX";
        name[kRowNameDigitIndex] = char('0' + row);

        f32 x, y, width, height;
        const bool valid = elementRect(name, x, y, width, height);
        if (previousY != 0.0f && (y - previousY) - height < 0.0f) height = y - previousY;
        previousY = y;
        if (!valid || record.mouseY < y || record.mouseY >= y + height) continue;

        hit = u32(start) + row;
        if (!record.zones) continue;

        // The zones from the row's right edge: its label (0) from 1.045 left of it to 0.03 right
        // of it, its value (1) from there to 1.105 right
        const f32 right = x + width;
        if (record.mouseX >= right - kLabelZoneStart + kZoneShift &&
            record.mouseX < right - kValueZoneStart + kZoneShift)
            zone = 0;
        else if (record.mouseX >= right - kValueZoneStart + kZoneShift &&
                 record.mouseX < right + kValueZoneEnd + kZoneShift)
            zone = 1;
    }

    if (hit < record.count) {
        if (mouseClicked()) {
            record.selection = i32(hit);

            // The click's zone: 0 the label, 1 the value, else the row itself (a nested ?: as the DLL has it)
            record.code = zone == 0 ? kMenuClickLabel : zone == 1 ? kMenuClickValue : kMenuConfirm;
        } else if (record.moved && i32(hit) != record.selection) {
            record.selection = i32(hit);
            record.code = kMenuDown;
        }
    } else if (record.count == 0) {
        if (mouseClicked()) record.code = kMenuStart;
    } else if (record.count > kVisibleRows && mouseClicked()) {
        record.code = record.mouseY >= kViewportMiddle ? kMenuScrollDown : kMenuScrollUp;
    }

    if (record.code == 0) return;
    record.device = kDeviceMouse;
    record.pad = 0;
}

}  // namespace

i32 menuInputRead(i32* selection, u32 count, f32* timer, bool zones, u32 mask) {
    // 0x10009A60
    GameFlow* flow = GameFlow::instance();
    if (!flow || !g_AIFunctionTable) return 0;

    MainMenu& menu = flow->mainMenu();
    Record record;
    record.selection = *selection;
    record.count = count;
    record.timer = *timer;
    record.cursor = menu.cursorShown();  // 0x101A6CE0
    if (g_io_Interface) {
        Gear::Vec3 pointer{};
        g_io_Interface->mousePosition(&pointer);  // io::Interface vt+0xB8
        record.mouseX = pointer.x;
        record.mouseY = pointer.y;
    }

    Gear::Vec3 mouseMove{};
    g_AIFunctionTable->IO_MouseMove(&mouseMove);
    record.moved = mouseMove.x != 0 || mouseMove.y != 0;
    record.zones = zones;

    // 0x10001BB0: the game's display the active window (GetActiveWindow), and the timer past 0.05 s
    const bool windowActive = !g_io_Interface || g_io_Interface->windowActive();
    if (windowActive && record.timer >= kMinInputInterval) {
        // The devices in the mask, in this order, until one gives a code (the mouse's popup first, then its rows)
        if (!((mask & kMenuInputKeyboard) && readKeyboard(record)) &&
            !((mask & kMenuInputController) && readController(record)) &&
            !((mask & kMenuInputPads) && readPads(record)) && (mask & kMenuInputMouse) && g_FIRe_FIRe_Interface &&
            !readPopupMouse(record, menu))
            rows(record, menu);
    } else {
        record.code = 0;
    }

    const bool cursor = record.cursor || record.code != 0;
    menu.cursorShownSet(cursor);  // 0x101AFED0
    if (cursor) {
        // The pointer: STR's "/FFFFFFFF/+" (the AI table's STR_DisplayViewport_W) at the mouse less
        // (0.01, 0.04), option 0x3727C5AC, viewport 0 (docs/deviations.md T118)
        Gear::Vec3 at{record.mouseX - kPointerOffsetX, record.mouseY - kPointerOffsetY, 0};
        g_AIFunctionTable->STR_DisplayViewport_W(u"/FFFFFFFF/+", &at, kPointerOption, 0);
    }

    // A list of up to eight rows wraps round, a longer one (it scrolls) clamps
    if (count == 0)
        *selection = 0;
    else if (count <= kVisibleRows)
        *selection = i32((u32(record.selection) + count) % count);
    else
        *selection = std::min(std::max(record.selection, 0), i32(count) - 1);
    *timer = record.timer;

    return record.code;
}

namespace {
// DAT_1035C1B8 / DAT_1035C1B0: the shown list's actions and row count
std::array<i32, MenuList::kRows> g_actions = [] {
    std::array<i32, MenuList::kRows> actions{};
    actions.fill(-1);
    return actions;
}();
u32 g_count = 0;

// 0x10356270: the footer's style strings (0 "10", n "n")
std::string styleString(i32 style) { return style == 0 ? "10" : std::to_string(style); }

// ai::EngineInterface vt+0x88 (0x6DB370 returns 0 on PC): the pad's confirm and back swapped.
// 0x10006550 swaps the footer styles 4 and 5 and 0x100079B0 the A and B codes when it's set.
constexpr bool kButtonsSwapped = false;
}  // namespace

std::string menuText(i32 rank) {
    const PlayerManager* players = PlayerManager::instance();
    const u32 bank = players ? players->localizationMenuBank() : 0;
    OBJ* bankObject = bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr;

    return StringStruct::textOf(bankObject, kMenuTextFile, rank, 0);
}

const char* menuBackground() {
    Universe* universe = Universe::instance();
    return universe && (universe->gameFlow().flags() & kInSessionFlag) ? "1" : "0";
}

void menuSound(i32 item) {
    // 0x100099F0: the in-session flag selects the game manager (nothing without one), else the
    // outgame manager; each plays the item untracked through its sound helper (0x1003A180)
    Universe* universe = Universe::instance();
    if (universe && (universe->gameFlow().flags() & kInSessionFlag)) {
        if (GameManager* game = GameManager::instance())
            game->ingameMenuSounds().playItem(item, false, nullptr, 0, false, kCueFlags);
    } else if (OutgameManager* outgame = OutgameManager::instance()) {
        outgame->sound(item);
    }
}

void menuEvent(u32 player, const char* name, std::initializer_list<const char*> args) {
    if (!g_FIRe_FIRe_Interface) return;

    std::vector<const char*> strings(args);
    g_FIRe_FIRe_Interface->eventCall(player, name, u16(strings.size()), strings.data());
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
    std::array<std::string, kListStrings> strings{};
    strings[0] = "1";
    strings[1] = std::to_string(highlight ? selection - start + 1 : 0);
    strings[2] = transition_ ? "1" : "0";
    strings[3] = menuBackground();
    strings[4] = "0";  // 0x102DC9D0(0): the online (Uplay) menu skin, never unlocked on this host

    // The list's description, else the selected row's (the row's slot read as it is, [I] empty past
    // the count where the DLL reads its stack list's leftovers)
    if (!description_.empty())
        strings[5] = description_;
    else if (selection >= 0 && u32(selection) < count_)
        strings[5] = descriptions_[size_t(selection)];

    // The eight rows from `start`
    for (i32 j = 0; j < i32(kVisibleRows); ++j) {
        const i32 row = start + j;
        if (row >= 0 && u32(row) < count_) strings[size_t(kListFirstRowString + j)] = labels_[size_t(row)];
    }

    // The footer's three buttons: a style and a label each
    for (size_t j = 0; j < 3; ++j) {
        i32 style = buttonStyles_[j];
        if (kButtonsSwapped) {
            if (style == kOkButtonStyle)
                style = kBackButtonStyle;
            else if (style == kBackButtonStyle)
                style = kOkButtonStyle;
        }

        strings[kListFirstButtonString + 2 * j] = styleString(style);
        strings[kListFirstButtonString + 1 + 2 * j] = buttonRanks_[j] ? menuText(buttonRanks_[j]) : std::string();
    }

    std::array<const char*, kListStrings> argv{};
    for (size_t j = 0; j < strings.size(); ++j) argv[j] = strings[j].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->eventCall(kHudMenuPlayer, "displaySoloMultiEvent", u16(kListStrings), argv.data());

    g_actions = actions_;
    g_count = count_;
    if (keymapping) {
        // 0x10006410: "1" and the keys of the eight rows shown
        std::array<std::string, kKeymappingStrings> keyStrings{};
        keyStrings[0] = "1";
        for (i32 j = 0; j < i32(kVisibleRows); ++j) {
            const i32 row = start + j;
            if (row >= 0 && u32(row) < count_) keyStrings[size_t(1 + j)] = keys_[size_t(row)];
        }

        std::array<const char*, kKeymappingStrings> keyArgv{};
        for (size_t j = 0; j < keyStrings.size(); ++j) keyArgv[j] = keyStrings[j].c_str();
        if (g_FIRe_FIRe_Interface)
            g_FIRe_FIRe_Interface->eventCall(kHudMenuPlayer, "displayKeymappingEvent", u16(kKeymappingStrings),
                                             keyArgv.data());
    }

    // The scroll arrows: more rows above `start`, more below the eight shown
    const bool more = u32(start) < count_ - kVisibleRows && count_ > kVisibleRows;
    menuEvent(kHudMenuPlayer, "displayScrollEvent", {start != 0 ? "1" : "0", more ? "1" : "0"});
}

i32 menuListAction(i32 row) { return row >= 0 && u32(row) < g_actions.size() ? g_actions[size_t(row)] : -1; }
u32 menuListCount() { return g_count; }

void menuTransitionShow(i32 selection) {
    // 0x101AFAD0: the background flag in session unless the online skin is selected (0x102DC9D0(0)
    // and the menu's +0xE0: never on this host)
    const std::string row = std::to_string(selection == -1 ? 0 : selection + 1);
    const char* background = menuBackground();

    // displaySoloMultiEvent's 21 strings (see MenuList::show): shown, the chosen row, the transition flag, the
    // background, the online skin, then no description, no labels and the three footer buttons' styles ("10": none)
    std::array<const char*, kListStrings> strings{"1", row.c_str(), "1", background, "0", "",   "", "",   "", "", "",
                                                  "",  "",          "",  "10",       "",  "10", "", "10", "", ""};

    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->eventCall(kHudMenuPlayer, "displaySoloMultiEvent", u16(kListStrings), strings.data());

    menuEvent(kHudMenuCommanderPlayer, "displaySoloMultiDRCEvent", {"1", background});
    menuEvent(kHudMenuPlayer, "hideMultiplayerElementsEvent", {});
    menuEvent(kHudMenuCommanderPlayer, "hideMultiplayerElementsDRCEvent", {});
}

void menuScrollbarShow(i32 row, i32 value, i32 count, const std::string& text, const char* colour) {
    // 0x10008740
    const std::string rowString = std::to_string(row + 1);
    const std::string position =
        std::to_string(row == -1 ? 1 : (value - 1) * (kSliderRange / (count - 1)) + kSliderOrigin);

    menuEvent(kHudMenuPlayer, "displaySoloMultiScrollbarEvent",
              {rowString.c_str(), position.c_str(), text.c_str(), colour});
    menuEvent(kHudMenuCommanderPlayer, "displaySoloMultiScrollbarDRCEvent",
              {rowString.c_str(), position.c_str(), text.c_str(), colour});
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
    menuEvent(kHudMenuPlayer, "displaySoloMultiEvent", {"0"});
    menuEvent(kHudMenuCommanderPlayer, "displaySoloMultiDRCEvent", {"0"});
    menuEvent(kHudMenuPlayer, "hideMultiplayerElementsEvent", {});
    menuEvent(kHudMenuCommanderPlayer, "hideMultiplayerElementsDRCEvent", {});
}

void menuGammaShow(bool on) {
    // 0x10008430
    menuEvent(kHudMenuPlayer, "displaySoloMultiGammaPicEvent", {on ? "1" : "0", "1"});
}

void menuPopupShow(const std::string& title, const std::string& first, const std::string& second, i32 choice,
                   bool flag) {
    const std::string choiceString = std::to_string(choice);
    menuEvent(
        kHudMenuPlayer, "SetMainMenuPopupEvent",
        {"1", title.c_str(), first.c_str(), second.c_str(), choiceString.c_str(), "0", flag ? "1" : "0", "0", ""});
}

void menuPopupHide(bool flag) {
    menuEvent(kHudMenuPlayer, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", flag ? "1" : "0", "0", ""});
}

}  // namespace Rabbids
