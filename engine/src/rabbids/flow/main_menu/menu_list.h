#pragma once

#include <array>
#include <string>

#include "gear/types.h"

// The PC menus' row list and the HUD_MENU events built from it (docs/gameplay/flow/front_end.md 3).
// The pages fill a list on the stack (0x100060C0), one row at a time (0x100062E0, the remap's
// 0x100063B0), with up to three footer buttons (0x100068F0) and an optional description
// (0x10006910); 0x10006550 sends it as displaySoloMultiEvent's 21 strings and keeps its actions
// and row count in two DLL globals (DAT_1035C1B8, DAT_1035C1B0) that the pages' input and action
// lookups read until the next list is shown.
namespace rabbids {

class zd_MenuList {
public:
    static constexpr u32 kRows = 32;  // 0x20 entries (0x10006550 copies all of them)

    // 0x100060C0: empty, the footer BACK (style 4, rank 0x52) and OK (style 5, rank 99)
    zd_MenuList();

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
    std::array<i32, 3> buttonStyles_{4, 5, 0};      // +0x210
    std::array<i32, 3> buttonRanks_{0x52, 99, 0};   // +0x21C
};

// 0x100063E0: the action of the shown list's row (DAT_1035C1B8). [I] The DLL's list is a stack
// object whose actions past its count are left over from earlier calls; here they're -1 (known
// bugs #131).
i32 zd_MenuListAction(i32 row);

// DAT_1035C1B0: the shown list's row count
u32 zd_MenuListCount();

// The menu bank's text (0x10006230: TextGet on the player manager's m_LocalizationMenuBank, file 5)
std::string zd_MenuText(i32 rank);

// The background flag the menu events carry (0x100065B3..0x1000660E: GF+0x84 bit 0, in session)
const char* zd_MenuBackground();

// 0x100099F0: a menu cue: in session (GF+0x84 bit 0) the game manager's in-game menu bank (+0x470),
// else the outgame manager's kit (+0xB8)
void zd_MenuSound(i32 item);

// FIRe::FIRe_Interface vt+0xC with the arguments as strings
void zd_MenuEvent(u32 player, const char* name, std::initializer_list<const char*> args);

// 0x101AFAD0: the list's transition frame: the chosen row (−1: none, else its index + 1) with the
// transition flag, the background and the online skin's flags, no rows, then the DRC skin and the
// multiplayer elements hidden
void zd_MenuTransitionShow(i32 selection);

// 0x10008740(row, value, count, text, colour): the value strip of a row (displaySoloMultiScrollbar-
// Event and its DRC twin): the row + 1, the slider's position (1 for row −1, else
// (value − 1) · (100 / (count − 1)) + 2), the text and its colour
void zd_MenuScrollbarShow(i32 row, i32 value, i32 count, const std::string& text, const char* colour);

// 0x10009190: a two-choice value (`second` selects the second rank's text)
void zd_MenuChoiceShow(i32 row, bool first, i32 firstRank, i32 secondRank);

// 0x100087F0: a percentage ("%d %%")
void zd_MenuPercentShow(i32 row, i32 percent);

// 0x10009920: the list, its DRC twin and the multiplayer elements hidden
void zd_MenuListsHide();

// 0x10008430: the brightness illustration (displaySoloMultiGammaPicEvent)
void zd_MenuGammaShow(bool on);

// SetMainMenuPopupEvent's nine strings, as every page builds them: shown, the title and the two
// buttons, the selected button (+0x226), "0", a flag, "0" and "". The flag (the seventh string) is
// "1" in the pause list's popup and in the top menu's, the pause list's and the save slots' hides,
// "0" elsewhere (0x101ADD70, 0x101AD0E0, 0x101A79A0, 0x101A9BF0, 0x101AB1D0, 0x101AE920, 0x101ACFF0)
void zd_MenuPopupShow(const std::string& title, const std::string& first, const std::string& second, i32 choice,
                      bool flag);
void zd_MenuPopupHide(bool flag);

}  // namespace rabbids
