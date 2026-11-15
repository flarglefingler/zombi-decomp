#include "rabbids/flow/main_menu/menu_list.h"

#include <vector>

#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/outgame_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {

namespace {
// DAT_1035C1B8 / DAT_1035C1B0: the shown list's actions and row count
std::array<i32, zd_MenuList::kRows> g_actions = [] {
    std::array<i32, zd_MenuList::kRows> a{};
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

std::string zd_MenuText(i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    return StringStruct::textOf(bank && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr, 5,
                                rank, 0);
}

const char* zd_MenuBackground() {
    Universe* u = Universe::instance();
    return u && (u->gameFlow().flags() & 1u) ? "1" : "0";
}

void zd_MenuSound(i32 item) {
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

void zd_MenuEvent(u32 player, const char* name, std::initializer_list<const char*> args) {
    if (!g_FIRe_FIRe_Interface) return;
    std::vector<const char*> a(args);
    g_FIRe_FIRe_Interface->zd_EventCall(player, name, u16(a.size()), a.data());
}

zd_MenuList::zd_MenuList() { actions_.fill(-1); }

void zd_MenuList::add(i32 rank, i32 action, i32 descriptionRank) {
    // 0x100062E0: the description's text (none for rank 0), the label's; the row appended
    if (count_ >= kRows) return;
    labels_[count_] = zd_MenuText(rank);
    actions_[count_] = action;
    descriptions_[count_] = descriptionRank ? zd_MenuText(descriptionRank) : std::string();
    ++count_;
}

void zd_MenuList::addKey(const std::string& label, i32 action, const std::string& key) {
    // 0x100063B0
    if (count_ >= kRows) return;
    labels_[count_] = label;
    actions_[count_] = action;
    keys_[count_] = key;
    ++count_;
}

void zd_MenuList::addDescribed(i32 action, i32 descriptionRank) {
    // 0x10006290
    if (count_ >= kRows) return;
    labels_[count_].clear();
    actions_[count_] = action;
    descriptions_[count_] = descriptionRank ? zd_MenuText(descriptionRank) : std::string();
    ++count_;
}

void zd_MenuList::addText(const std::string& label, i32 action, const std::string& description) {
    // 0x10006380
    if (count_ >= kRows) return;
    labels_[count_] = label;
    actions_[count_] = action;
    descriptions_[count_] = description;
    ++count_;
}

void zd_MenuList::describe(i32 rank) { description_ = zd_MenuText(rank); }

void zd_MenuList::show(i32 selection, i32 start, bool keymapping, bool highlight) const {
    // 0x10006550
    std::array<std::string, 21> a{};
    a[0] = "1";
    a[1] = std::to_string(highlight ? selection - start + 1 : 0);
    a[2] = transition_ ? "1" : "0";
    a[3] = zd_MenuBackground();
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
        a[15 + 2 * j] = buttonRanks_[j] ? zd_MenuText(buttonRanks_[j]) : std::string();
    }

    std::array<const char*, 21> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySoloMultiEvent", 21, argv.data());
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
        if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->zd_EventCall(8, "displayKeymappingEvent", 9, kv.data());
    }

    const bool more = u32(start) < count_ - 8 && count_ > 8;
    zd_MenuEvent(8, "displayScrollEvent", {start != 0 ? "1" : "0", more ? "1" : "0"});
}

i32 zd_MenuListAction(i32 row) { return row >= 0 && u32(row) < g_actions.size() ? g_actions[size_t(row)] : -1; }
u32 zd_MenuListCount() { return g_count; }

void zd_MenuTransitionShow(i32 selection) {
    // 0x101AFAD0: the background flag in session unless the online skin is selected (0x102DC9D0(0)
    // and the menu's +0xE0: never on this host)
    const std::string row = std::to_string(selection == -1 ? 0 : selection + 1);
    const char* background = zd_MenuBackground();
    std::array<const char*, 21> a{"1", row.c_str(), "1", background, "0", "",   "", "",   "", "", "",
                                  "",  "",          "",  "10",       "",  "10", "", "10", "", ""};

    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySoloMultiEvent", 21, a.data());
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"1", background});
    zd_MenuEvent(8, "hideMultiplayerElementsEvent", {});
    zd_MenuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void zd_MenuScrollbarShow(i32 row, i32 value, i32 count, const std::string& text, const char* colour) {
    // 0x10008740
    const std::string r = std::to_string(row + 1);
    const std::string position = std::to_string(row == -1 ? 1 : (value - 1) * (100 / (count - 1)) + 2);
    zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {r.c_str(), position.c_str(), text.c_str(), colour});
    zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {r.c_str(), position.c_str(), text.c_str(), colour});
}

void zd_MenuChoiceShow(i32 row, bool first, i32 firstRank, i32 secondRank) {
    // 0x10009190(row, first, firstRank, secondRank, colour): the rank's text in the strip
    zd_MenuScrollbarShow(row, 1, 2, zd_MenuText(first ? firstRank : secondRank), "0xffffff");
}

void zd_MenuPercentShow(i32 row, i32 percent) {
    // 0x100087F0
    zd_MenuScrollbarShow(row, 1, 2, std::to_string(percent) + " %", "0xffffff");
}

void zd_MenuListsHide() {
    zd_MenuEvent(8, "displaySoloMultiEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"0"});
    zd_MenuEvent(8, "hideMultiplayerElementsEvent", {});
    zd_MenuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void zd_MenuGammaShow(bool on) {
    // 0x10008430
    zd_MenuEvent(8, "displaySoloMultiGammaPicEvent", {on ? "1" : "0", "1"});
}

void zd_MenuPopupShow(const std::string& title, const std::string& first, const std::string& second, i32 choice,
                      bool flag) {
    const std::string c = std::to_string(choice);
    zd_MenuEvent(8, "SetMainMenuPopupEvent",
                 {"1", title.c_str(), first.c_str(), second.c_str(), c.c_str(), "0", flag ? "1" : "0", "0", ""});
}

void zd_MenuPopupHide(bool flag) {
    zd_MenuEvent(8, "SetMainMenuPopupEvent", {"0", "", "", "", "0", "0", flag ? "1" : "0", "0", ""});
}

}  // namespace rabbids
