#include "Gear/Logging/DebugSwitches.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

// DebugSwitches: the parsing behind the declared ZD_* switches. It reads ZD_DEBUG (the developer features and their
// words), ZD_DEBUG_MENU, ZD_MAP_LAUNCHER, ZD_CHEATS and ZD_DEBUG_DISPLAYS once, at the first ask, and answers the
// feature and word questions of DebugSwitches.h; it also looks a name up in the table (DebugSwitchTable.cpp), prints it
// for `ZOMBI --list-switches` and builds the window's startup line. The exe's own options (ZD_REGION, ZD_EXE_FLAGS and
// the command line's /Region:, /maxdtframes:...) are Host/App/ExeOptions.h's.
// Was: debug_switches.cpp (its table is DebugSwitchTable.cpp now). Specified by docs/debug_features.md.

namespace Gear {

namespace {

// How many developer features ZD_DEBUG knows (menu, launcher, cheats, displays: DebugFeature)
constexpr size_t kFeatureCount = 4;

std::string lower(std::string text) {
    for (char& letter : text) {
        letter = char(std::tolower(static_cast<unsigned char>(letter)));
    }

    return text;
}

// The lower-case words of a list, split at any of the separator characters
std::vector<std::string> split(const char* text, const char* separators) {
    std::vector<std::string> words;
    if (!text) return words;

    std::string word;
    for (const char* cursor = text;; ++cursor) {
        if (!*cursor || std::strchr(separators, *cursor)) {
            if (!word.empty()) words.push_back(lower(word));
            word.clear();
            if (!*cursor) break;
        } else {
            word += *cursor;
        }
    }

    return words;
}

bool truthy(const char* value) {
    if (!value || !*value) return false;

    return std::strcmp(value, "0") != 0 && lower(value) != "off" && lower(value) != "false" && lower(value) != "no";
}

// ZD_DEBUG's words: a word turns a feature on, "-word" takes it out again, "all" is every feature
struct Switches {
    bool on[kFeatureCount] = {};
    std::vector<std::string> cheats, displays;
};

const char* const kNames[] = {"menu", "launcher", "cheats", "displays"};

const Switches& switches() {
    static const Switches parsed = [] {
        Switches result;
        bool cheatsOn = false, displaysOn = false;

        for (const std::string& word : split(switchGet("ZD_DEBUG"), ", ;")) {
            const bool removing = word[0] == '-';
            const std::string name = removing ? word.substr(1) : word;

            for (size_t feature = 0; feature < kFeatureCount; ++feature) {
                if (name == "all" || name == kNames[feature]) result.on[feature] = !removing;
            }

            // `cheatson` / `displayson`: the flags themselves on from the start (never part of `all`)
            if (name == "cheatson") {
                cheatsOn = !removing;
                if (!removing) result.on[size_t(DebugFeature::Cheats)] = true;
            }

            if (name == "displayson") {
                displaysOn = !removing;
                if (!removing) result.on[size_t(DebugFeature::Displays)] = true;
            }
        }

        if (truthy(switchGet("ZD_DEBUG_MENU"))) result.on[size_t(DebugFeature::Menu)] = true;
        if (truthy(switchGet("ZD_MAP_LAUNCHER"))) result.on[size_t(DebugFeature::Launcher)] = true;

        result.cheats = split(switchGet("ZD_CHEATS"), ", ;");
        result.displays = split(switchGet("ZD_DEBUG_DISPLAYS"), ", ;");

        if (!result.cheats.empty() && !(result.cheats.size() == 1 && result.cheats[0] == "0"))
            result.on[size_t(DebugFeature::Cheats)] = true;

        if (!result.displays.empty() && !(result.displays.size() == 1 && result.displays[0] == "0"))
            result.on[size_t(DebugFeature::Displays)] = true;

        // "1" and "all" mean every flag. ZD_DEBUG=all alone leaves the lists empty: the tools are available, every
        // flag starts off, as in retail (the user turns them on in the pages)
        if (cheatsOn) result.cheats.push_back("all");
        if (displaysOn) result.displays.push_back("all");
        if (result.cheats.size() == 1 && result.cheats[0] == "1") result.cheats = {"all"};
        if (result.displays.size() == 1 && result.displays[0] == "1") result.displays = {"all"};

        return result;
    }();

    return parsed;
}

}  // namespace

const DebugSwitch* debugSwitchFind(const char* name) {
    for (const DebugSwitch& row : debugSwitches()) {
        if (std::strcmp(row.name, name) == 0) return &row;
    }

    return nullptr;
}

void debugSwitchesPrint(std::FILE* out) {
    std::string area;
    for (const DebugSwitch& row : debugSwitches()) {
        if (area != row.area) {
            area = row.area;
            std::fprintf(out, "%s%s\n", area == debugSwitches().front().area ? "" : "\n", area.c_str());
        }

        std::fprintf(out, "  %-30s %-7s %s\n", row.name, row.kind, row.description);
    }
}

bool debugFeature(DebugFeature feature) { return switches().on[size_t(feature)]; }

const std::vector<std::string>& debugCheatWords() { return switches().cheats; }
const std::vector<std::string>& debugDisplayWords() { return switches().displays; }

bool debugWordHas(const std::vector<std::string>& words, const char* word) {
    return std::find(words.begin(), words.end(), "all") != words.end() ||
           std::find(words.begin(), words.end(), word) != words.end();
}

bool debugWordNamed(const std::vector<std::string>& words, const char* word) {
    return std::find(words.begin(), words.end(), word) != words.end();
}

i32 debugWordValue(const std::vector<std::string>& words, const char* name) {
    const size_t nameLength = std::strlen(name);
    for (const std::string& word : words) {
        if (word.size() > nameLength + 1 && word.compare(0, nameLength, name) == 0 && word[nameLength] == '=')
            return std::atoi(word.c_str() + nameLength + 1);
    }

    return -1;
}

std::string debugStartupLine() {
    std::string line;
    const auto add = [&](const std::string& part) { line += (line.empty() ? "" : "; ") + part; };
    const auto join = [](const std::vector<std::string>& words) {
        std::string text;
        for (const std::string& word : words) text += (text.empty() ? "" : ",") + word;
        return text;
    };

    if (debugFeature(DebugFeature::Menu))
        add("developer menus: F10 (or ]) opens the pause menu in play: Resume / Options / Debug / Cheat / Restart "
            "(W/S or Up/Down move, Enter or Space confirms, Backspace or Esc goes back, F10 leaves); "
            "Fly cheat: LB + RB on a pad, or hold [ or F9");
    if (debugFeature(DebugFeature::Launcher)) add("map launcher: the top menu's MAP LAUNCHER row");
    if (debugFeature(DebugFeature::Cheats)) {
        // The Cheat page is there; a flag is on only when it was asked for
        if (debugCheatWords().empty())
            add("cheats: the Cheat page's toggles, all OFF at the start (ZD_CHEATS=god,buddha,ammo,... or ZD_CHEATS=all "
                "turns some on)");
        else
            add("cheats ON from the start: " + join(debugCheatWords()));
    }

    if (debugFeature(DebugFeature::Displays)) {
        // The Display page's toggles; a flag is on only when it was asked for
        if (debugDisplayWords().empty())
            add("displays: the Display page's toggles, all OFF at the start (ZD_DEBUG_DISPLAYS=enemycount,... "
                "turns some on; missiontree only by name)");
        else
            add("displays ON from the start: " + join(debugDisplayWords()));
    }

    return line.empty() ? std::string() : "ZD_DEBUG: " + line;
}

}  // namespace Gear
