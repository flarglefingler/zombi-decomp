#include "Rabbids/UserInterface/Menus/DeveloperRows.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"

// DeveloperRows (source): the rows of the DLL's Cheat page and Debug pages by name (DeveloperRows.h). Ours: the retail
// game's pages are driven by a pad's buttons and the host's keys (DeveloperMenus.cpp); the host's console asks for a
// row by its word and the same confirm runs. Nothing here is a game rule: each row's effect is the page's own
// (0x101250B0, 0x10122740) and the readers of the flags are traced in docs/debug_features.md section 3.
// Specified by docs/after-finishing/dev-console.md.

namespace Rabbids {

namespace {

// What pressing a row does, which says what a requested value means
enum class Kind {
    Toggle,  // a flag the page shows as On or Off
    Level,   // Weapon XP Level and DRC Upgrade Level: each confirm steps through the levels
    Cycle,   // Force Init Level: Easy, Medium, Hard
    Action,  // an action the page runs (the pages' value, if any, is a flag the action also flips)
    None     // a row with no case in the DLL's action function: Fullfill Fever meter, Unlock all, Curves ...
};

struct Entry {
    const char* group;
    const char* word;
    bool cheat;  // the Cheat page (item is a CheatItem), else a Debug page (page, item)
    DebugMenu::Page page;
    i32 item;
    Kind kind;
};

// The rows, in the pages' order (0x10124FE0, 0x10122500). The words are ZD_CHEATS' and ZD_DEBUG_DISPLAYS' where the
// row has one (docs/debug_features.md section 0); the others are the label's own first words. The Difficulty page's
// three rows have no value and no action in the DLL (0x10122740) and are not listed.
const Entry kEntries[] = {
    {"cheat", "god", true, DebugMenu::kTop, kCheatItemGodMode, Kind::Toggle},
    {"cheat", "buddha", true, DebugMenu::kTop, kCheatItemBuddhaMode, Kind::Toggle},
    {"cheat", "invisible", true, DebugMenu::kTop, kCheatItemInvisible, Kind::Toggle},
    {"cheat", "fly", true, DebugMenu::kTop, kCheatItemFlyMode, Kind::Toggle},
    {"cheat", "speed", true, DebugMenu::kTop, kCheatItemSpeedMode, Kind::Toggle},
    {"cheat", "ammo", true, DebugMenu::kTop, kCheatItemUnlimitedAmmo, Kind::Toggle},
    {"cheat", "adrenalin", true, DebugMenu::kTop, kCheatItemUnlimitedAdrenalin, Kind::Toggle},
    {"cheat", "switchweapon", true, DebugMenu::kTop, kCheatItemSwitchWeapons, Kind::Toggle},
    {"cheat", "fever", true, DebugMenu::kTop, kCheatItemFullfillFeverMeter, Kind::None},
    {"cheat", "stamina", true, DebugMenu::kTop, kCheatItemUnlimitedStamina, Kind::Toggle},
    {"cheat", "xp", true, DebugMenu::kTop, kCheatItemWeaponXpLevel, Kind::Level},
    {"cheat", "drc", true, DebugMenu::kTop, kCheatItemDrcUpgradeLevel, Kind::Level},
    {"cheat", "perk", true, DebugMenu::kTop, kCheatItemForcePerkWeapon, Kind::Toggle},

    {"debug", "reinit", false, DebugMenu::kGeneral, kGeneralItemReinitMap, Kind::Action},
    {"debug", "killbunnies", false, DebugMenu::kGeneral, kGeneralItemKillAllBunnies, Kind::Action},
    {"debug", "bonus", false, DebugMenu::kGeneral, kGeneralItemAllowBonus, Kind::Toggle},
    {"debug", "rts", false, DebugMenu::kGeneral, kGeneralItemActivateRts, Kind::Toggle},
    {"debug", "unlockall", false, DebugMenu::kGeneral, kGeneralItemUnlockAll, Kind::None},
    {"debug", "gameover", false, DebugMenu::kGeneral, kGeneralItemForceGameOver, Kind::Action},
    {"debug", "autotest", false, DebugMenu::kGeneral, kGeneralItemStartAutoTest, Kind::None},
    {"debug", "spray", false, DebugMenu::kGeneral, kGeneralItemSprayPaintOffline, Kind::Toggle},
    {"debug", "curves", false, DebugMenu::kTracking, kTrackingItemCurves, Kind::None},
    {"debug", "statistics", false, DebugMenu::kTracking, kTrackingItemStatistics, Kind::None},
    {"debug", "anim", false, DebugMenu::kTracking, kTrackingItemAnim, Kind::Toggle},
    {"debug", "notes", false, DebugMenu::kAiDirector, kAiDirectorItemDisplayNotes, Kind::Toggle},
    {"debug", "initlevel", false, DebugMenu::kAiDirector, kAiDirectorItemForceInitLevel, Kind::Cycle},
    {"debug", "difficultymax", false, DebugMenu::kAiDirector, kAiDirectorItemDifficultyMax, Kind::None},

    {"display", "feedback", false, DebugMenu::kDisplay, kDisplayItemDebugHelp, Kind::Toggle},
    {"display", "hud", false, DebugMenu::kDisplay, kDisplayItemHud, Kind::Toggle},
    {"display", "drc", false, DebugMenu::kDisplay, kDisplayItemDrcViewport, Kind::Toggle},
    {"display", "lookat", false, DebugMenu::kDisplay, kDisplayItemLookAtHud, Kind::Toggle},
    {"display", "padmotion", false, DebugMenu::kDisplay, kDisplayItemPadMotionInfo, Kind::Toggle},
    {"display", "mapping", false, DebugMenu::kDisplay, kDisplayItemMapping, Kind::Toggle},
    {"display", "weaponsxp", false, DebugMenu::kDisplay, kDisplayItemWeaponsXp, Kind::Toggle},
    {"display", "drctouch", false, DebugMenu::kDisplay, kDisplayItemDrcTouch, Kind::Toggle},
    {"display", "score", false, DebugMenu::kDisplay, kDisplayItemScoreUpdates, Kind::Toggle},
    {"display", "enemycount", false, DebugMenu::kDisplay, kDisplayItemEnemyCount, Kind::Toggle},
};

// The most confirms a row is pressed to reach a value: the DRC level's seven states, the Cheat page's God Mode (the
// DLL's toggle sets !protected, which a puppet ignoring pafs turns into off) and the difficulty's three
constexpr int kMostPresses = 8;

// How many Easy, Medium, Hard names there are (0x101220E0)
constexpr int kDifficultyNames = 3;

const char* const kOn = "On";
const char* const kOff = "Off";

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

DeveloperMenus* menus() {
    BasicGlobal* global = BasicGlobal::instance();
    return global && Universe::instance() ? &global->menus() : nullptr;
}

std::string labelOf(DeveloperMenus& owner, const Entry& entry) {
    return entry.cheat ? owner.cheat().label(entry.item) : owner.debug().label(entry.page, entry.item);
}

// The value the page shows. The Tracking page's Anim row shows its state in its label ("Anim [X]"), not as a value
std::string valueOf(DeveloperMenus& owner, const Entry& entry) {
    if (entry.cheat) return owner.cheat().value(entry.item);
    if (entry.page == DebugMenu::kTracking && entry.item == kTrackingItemAnim)
        return labelOf(owner, entry).find("[X]") != std::string::npos ? kOn : kOff;

    return owner.debug().value(entry.page, entry.item);
}

void press(DeveloperMenus& owner, const Entry& entry) {
    if (entry.cheat)
        owner.cheat().change(entry.item);
    else
        owner.debug().pick(entry.page, entry.item);
}

std::string described(DeveloperMenus& owner, const Entry& entry) {
    const std::string value = valueOf(owner, entry);
    return labelOf(owner, entry) + (value.empty() ? "" : ": " + value);
}

// The level a Level row's value text asks for: a whole number, or off (-1); false when it is neither
bool levelWanted(const std::string& text, i32& level) {
    if (text == "off") {
        level = -1;
        return true;
    }

    char* end = nullptr;
    const long number = std::strtol(text.c_str(), &end, 10);
    if (text.empty() || *end) return false;
    level = i32(number);
    return true;
}

}  // namespace

std::vector<DeveloperRow> developerRows() {
    std::vector<DeveloperRow> rows;
    DeveloperMenus* owner = menus();
    if (!owner) return rows;

    for (const Entry& entry : kEntries)
        rows.push_back({entry.group, entry.word, labelOf(*owner, entry), valueOf(*owner, entry)});

    return rows;
}

bool developerRowPress(const std::string& group, const std::string& word, const char* value, std::string& answer) {
    DeveloperMenus* owner = menus();
    if (!owner) {
        answer = "the game's universe isn't there (not in play)";
        return false;
    }

    const Entry* found = nullptr;
    for (const Entry& entry : kEntries)
        if (group == entry.group && word == entry.word) found = &entry;
    if (!found) {
        answer = "no row '" + word + "' in " + group;
        return false;
    }

    const Entry& entry = *found;
    const std::string wanted = value ? lower(value) : "";
    if (entry.kind == Kind::None) {
        answer = described(*owner, entry) + " (the DLL's page has no action for this row)";
        return false;
    }

    if (!value) {
        press(*owner, entry);
        answer = described(*owner, entry);
        return true;
    }

    switch (entry.kind) {
        case Kind::Toggle:
        case Kind::Action: {
            // A value of On or Off: pressed until the row reads it
            const bool wantOn = wanted == "on" || wanted == "1";
            if (!wantOn && wanted != "off" && wanted != "0") {
                answer = described(*owner, entry) + ": '" + wanted + "' isn't on or off";
                return false;
            }

            const std::string target = wantOn ? kOn : kOff;
            if (valueOf(*owner, entry) != kOn && valueOf(*owner, entry) != kOff) {
                answer = described(*owner, entry) + ": the row has no on or off value (press it with no value)";
                return false;
            }

            for (int presses = 0; presses < kMostPresses && valueOf(*owner, entry) != target; ++presses)
                press(*owner, entry);
            answer = described(*owner, entry);
            return valueOf(*owner, entry) == target;
        }
        case Kind::Level: {
            i32 level = 0;
            if (!levelWanted(wanted, level)) {
                answer = described(*owner, entry) + ": '" + wanted + "' isn't a level";
                return false;
            }

            const bool xp = entry.item == kCheatItemWeaponXpLevel;
            const i32 highest = xp ? 4 : 5;
            if (level < -1 || level > highest) {
                answer = described(*owner, entry) + ": the levels are -1 (inactive) to " + std::to_string(highest);
                return false;
            }

            Universe* universe = Universe::instance();
            const auto current = [&] {
                return xp ? universe->cheats().weaponXPLevel : universe->cheats().drcUpgradeLevel;
            };
            for (int presses = 0; presses < kMostPresses && current() != level; ++presses) press(*owner, entry);
            answer = described(*owner, entry);
            return current() == level;
        }
        case Kind::Cycle: {
            // Force Init Level: Easy, Medium, Hard, in the order the confirm steps through them (0x101220E0)
            for (int presses = 0; presses < kDifficultyNames + 1 && lower(valueOf(*owner, entry)) != wanted; ++presses)
                press(*owner, entry);
            answer = described(*owner, entry);
            return lower(valueOf(*owner, entry)) == wanted;
        }
        case Kind::None:
            break;
    }

    return false;
}

}  // namespace Rabbids
