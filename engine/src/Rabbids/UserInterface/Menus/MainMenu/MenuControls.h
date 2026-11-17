#pragma once

#include <array>
#include <string>

#include "Gear/Types.h"

// What every PC menu page shares: the input reader, the row list and the HUD_MENU events.
//   - menuInputRead() reads the menu's input from the keyboard, the pads and the mouse and gives one MenuCode
//     (the DLL's 0x10009A60).
//   - MenuList is the row list a page fills and shows as displaySoloMultiEvent (0x100060C0 and 0x10006550).
//   - the menu* free functions send the small HUD_MENU events (text, cues, popups, value strips) that the pages
//     build the same way every time.
// Was: menu_input.h (no class of its own), menu_list.h (MenuList).
// Specified in docs/gameplay/flow/front_end.md (sections 2 and 3).

namespace Rabbids {

// The PC menus' input (0x10009A60), the one reader every menu page and the start screen call
// (docs/gameplay/flow/front_end.md 2). It reads, in its mask's order, the keyboard (bit 4,
// 0x10007D40), the menu's own controller (bit 2, 0x10007270), the pads (bit 8, 0x100079B0) and the
// mouse (bit 1: the popup's buttons 0x100081F0, then the rows 0x10007F70), stopping at the first
// that gives a code; then it draws the pointer and wraps or clamps the selection.
// The codes (0x10009A60's result)
enum MenuCode : i32 {
    kMenuNone = 0,
    kMenuConfirm = 1,     // Return (VK 0x0D / 0x0E), pad A, a click on a row
    kMenuStart = 2,       // pad Start; a click with no rows (the start screen)
    kMenuBack = 3,        // Esc, pad B
    kMenuDown = 4,        // Down, pad down / left stick down (the selection + 1); a row hovered
    kMenuUp = 5,          // Up, pad up / left stick up (the selection − 1)
    kMenuRight = 6,       // Right, pad right / left stick right
    kMenuLeft = 7,        // Left, pad left / left stick left
    kMenuStickDown = 8,   // the right stick down (+ 1)
    kMenuStickUp = 9,     // the right stick up (− 1)
    kMenuStickRight = 10,  // the right stick right
    kMenuStickLeft = 11,   // the right stick left
    kMenuClickValue = 0xC,  // a click right of a row's label (its value)
    kMenuClickLabel = 0xD,  // a click on a row's label
    kMenuScrollUp = 0xE,    // a click beside a list of more than eight rows, in the upper half
    kMenuScrollDown = 0xF,  // ... in the lower half
    kMenuDelete = 0x10,     // Delete, pad Y
    kMenuPadX = 0x11,       // pad X
};

// The mask bits of menuInputRead's last argument: the devices that call may read, tried in the order keyboard,
// the menu's own controller, the pads, the mouse (0x10009A60).
enum MenuInputDevice : u32 {
    kMenuInputMouse = 1,       // the popup's buttons (0x100081F0), then the rows (0x10007F70)
    kMenuInputController = 2,  // the menu's own controller (0x10007270)
    kMenuInputKeyboard = 4,    // 0x10007D40
    kMenuInputPads = 8,        // 0x100079B0
};

// 0x10009A60(selection, count, timer, zones, mask, device, pad): the code. `selection` moves with
// the arrows and the stick (+1 / −1) and to a hovered or clicked row, then wraps when `count` is
// under 9 and clamps otherwise; `timer` is the page's input timer (the menu's +0x84, which its
// update advances): nothing is read under 0.05 s, a held arrow or Delete repeats once it's past
// 0.2 s, and a move resets it. `zones` (its fourth argument) makes a click left or right of a
// row's right edge give 0xD or 0xC. The pointer is drawn (STR "/FFFFFFFF/+") once any input has
// given a code: the menu's flag +0xCC (0x101A6CE0 / 0x101AFED0), set by the first code, keeps it.
i32 menuInputRead(i32* selection, u32 count, f32* timer, bool zones, u32 mask);  // `mask`: MenuInputDevice bits

// The PC menus' row list and the HUD_MENU events built from it (docs/gameplay/flow/front_end.md 3).
// The pages fill a list on the stack (0x100060C0), one row at a time (0x100062E0, the remap's
// 0x100063B0), with up to three footer buttons (0x100068F0) and an optional description
// (0x10006910); 0x10006550 sends it as displaySoloMultiEvent's 21 strings and keeps its actions
// and row count in two DLL globals (DAT_1035C1B8, DAT_1035C1B0) that the pages' input and action
// lookups read until the next list is shown.
class MenuList {
public:
    static constexpr u32 kRows = 32;  // 0x20 entries (0x10006550 copies all of them)

    // The footer's default buttons (0x100060C0): BACK is style 4 with text rank 0x52, OK style 5 with rank 99
    static constexpr i32 kBackButtonStyle = 4;
    static constexpr i32 kBackButtonRank = 0x52;
    static constexpr i32 kOkButtonStyle = 5;
    static constexpr i32 kOkButtonRank = 99;

    // 0x100060C0: empty, the footer BACK (style 4, rank 0x52) and OK (style 5, rank 99)
    MenuList();

    // 0x100062E0: a row: its label rank, its action and its description rank (0: none)
    void add(i32 rank, i32 action, i32 descriptionRank);

    // 0x100063B0: a row with its label, its action and its key text (the remap's)
    void addKey(const std::string& label, i32 action, const std::string& key);

    // 0x10006290: a row without a label, its action and description rank (the controls layout's)
    void addDescribed(i32 action, i32 descriptionRank);

    // 0x10006380: a row of its label's and description's texts
    void addText(const std::string& label, i32 action, const std::string& description);

    // 0x100068F0: footer button `slot` (0..2): its style (0x10356270's strings: 0 "10", n "n") and
    // its label rank (0: none)
    void button(i32 slot, i32 style, i32 rank) {
        buttonStyles_[size_t(slot)] = style;
        buttonRanks_[size_t(slot)] = rank;
    }

    // 0x10006910: the list's own description (+8), in place of the selected row's
    void describe(i32 rank);

    // +4: the transition flag (displaySoloMultiEvent's third string)
    void transitionSet(bool on) { transition_ = on; }
    u32 count() const { return count_; }

    // 0x10006550(selection, start, keymapping, highlight): displaySoloMultiEvent with the eight rows
    // from `start`, the actions and count kept (DAT_1035C1B8 / DAT_1035C1B0), the keys of those rows
    // (0x10006410, displayKeymappingEvent) when `keymapping`, then displayScrollEvent
    void show(i32 selection, i32 start, bool keymapping, bool highlight) const;

private:
    u32 count_ = 0;                                 // +0x00
    bool transition_ = false;                       // +0x04
    std::string description_;                       // +0x08
    std::array<std::string, kRows> labels_{};       // +0x10
    std::array<std::string, kRows> keys_{};         // +0x90
    std::array<std::string, kRows> descriptions_{}; // +0x110
    std::array<i32, kRows> actions_{};              // +0x190
    std::array<i32, 3> buttonStyles_{kBackButtonStyle, kOkButtonStyle, 0};  // +0x210
    std::array<i32, 3> buttonRanks_{kBackButtonRank, kOkButtonRank, 0};     // +0x21C
};

// 0x100063E0: the action of the shown list's row (DAT_1035C1B8). [I] The DLL's list is a stack
// object whose actions past its count are left over from earlier calls; here they're -1 (known
// bugs #131).
i32 menuListAction(i32 row);

// DAT_1035C1B0: the shown list's row count
u32 menuListCount();

// The menu bank's text (0x10006230: TextGet on the player manager's m_LocalizationMenuBank, file 5)
std::string menuText(i32 rank);

// The background flag the menu events carry (0x100065B3..0x1000660E: GF+0x84 bit 0, in session)
const char* menuBackground();

// 0x100099F0: a menu cue: in session (GF+0x84 bit 0) the game manager's in-game menu bank (+0x470),
// else the outgame manager's kit (+0xB8)
void menuSound(i32 item);

// FIRe::FIRe_Interface vt+0xC with the arguments as strings
void menuEvent(u32 player, const char* name, std::initializer_list<const char*> args);

// 0x101AFAD0: the list's transition frame: the chosen row (−1: none, else its index + 1) with the
// transition flag, the background and the online skin's flags, no rows, then the DRC skin and the
// multiplayer elements hidden
void menuTransitionShow(i32 selection);

// 0x10008740(row, value, count, text, colour): the value strip of a row (displaySoloMultiScrollbar-
// Event and its DRC twin): the row + 1, the slider's position (1 for row −1, else
// (value − 1) · (100 / (count − 1)) + 2), the text and its colour
void menuScrollbarShow(i32 row, i32 value, i32 count, const std::string& text, const char* colour);

// 0x10009190: a two-choice value (`second` selects the second rank's text)
void menuChoiceShow(i32 row, bool first, i32 firstRank, i32 secondRank);

// 0x100087F0: a percentage ("%d %%")
void menuPercentShow(i32 row, i32 percent);

// 0x10009920: the list, its DRC twin and the multiplayer elements hidden
void menuListsHide();

// 0x10008430: the brightness illustration (displaySoloMultiGammaPicEvent)
void menuGammaShow(bool on);

// SetMainMenuPopupEvent's nine strings, as every page builds them: shown, the title and the two
// buttons, the selected button (+0x226), "0", a flag, "0" and "". The flag (the seventh string) is
// "1" in the pause list's popup and in the top menu's, the pause list's and the save slots' hides,
// "0" elsewhere (0x101ADD70, 0x101AD0E0, 0x101A79A0, 0x101A9BF0, 0x101AB1D0, 0x101AE920, 0x101ACFF0)
void menuPopupShow(const std::string& title, const std::string& first, const std::string& second, i32 choice,
                   bool flag);
void menuPopupHide(bool flag);

}  // namespace Rabbids
