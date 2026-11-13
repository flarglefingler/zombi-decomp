#include "core/debug_switches.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>

namespace core {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> split(const char* text, const char* separators) {
    std::vector<std::string> words;
    if (!text) return words;
    std::string word;
    for (const char* p = text;; ++p) {
        if (!*p || std::strchr(separators, *p)) {
            if (!word.empty()) words.push_back(lower(word));
            word.clear();
            if (!*p) break;
        } else {
            word += *p;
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
    bool on[4] = {};
    bool viaMaster[4] = {};
    std::vector<std::string> cheats, displays;
    i32 region = -1;
    std::map<std::string, i32> exeFlags;
};

const char* const kNames[] = {"menu", "launcher", "cheats", "displays"};

const Switches& switches() {
    static const Switches s = [] {
        Switches r;
        for (const std::string& word : split(std::getenv("ZD_DEBUG"), ", ;")) {
            const bool remove = word[0] == '-';
            const std::string name = remove ? word.substr(1) : word;
            for (size_t i = 0; i < 4; ++i) {
                if (name == "all" || name == kNames[i]) {
                    r.on[i] = !remove;
                    r.viaMaster[i] = !remove;
                }
            }
        }
        if (truthy(std::getenv("ZD_DEBUG_MENU"))) r.on[size_t(DebugFeature::Menu)] = true;
        if (truthy(std::getenv("ZD_MAP_LAUNCHER"))) r.on[size_t(DebugFeature::Launcher)] = true;
        r.cheats = split(std::getenv("ZD_CHEATS"), ", ;");
        r.displays = split(std::getenv("ZD_DEBUG_DISPLAYS"), ", ;");
        if (!r.cheats.empty() && !(r.cheats.size() == 1 && r.cheats[0] == "0")) r.on[size_t(DebugFeature::Cheats)] = true;
        if (!r.displays.empty() && !(r.displays.size() == 1 && r.displays[0] == "0"))
            r.on[size_t(DebugFeature::Displays)] = true;
        // "1" and "all" mean every flag; ZD_DEBUG=all alone, with the lists unset, means every flag too
        if (r.viaMaster[size_t(DebugFeature::Cheats)] && r.cheats.empty()) r.cheats = {"all"};
        if (r.viaMaster[size_t(DebugFeature::Displays)] && r.displays.empty()) r.displays = {"all"};
        if (r.cheats.size() == 1 && r.cheats[0] == "1") r.cheats = {"all"};
        if (r.displays.size() == 1 && r.displays[0] == "1") r.displays = {"all"};
        if (const char* region = std::getenv("ZD_REGION")) {
            const std::string v = lower(region);
            // DAT_00D326E4 as /Region: sets it (0x005FEA10): EU 0x70, US 1, JP 2, GER 0x40
            if (v == "eu") r.region = 0x70;
            else if (v == "us") r.region = 1;
            else if (v == "jp") r.region = 2;
            else if (v == "ger") r.region = 0x40;
        }
        for (const std::string& word : split(std::getenv("ZD_EXE_FLAGS"), " ,;")) {
            std::string w = word[0] == '/' ? word.substr(1) : word;
            const size_t colon = w.find(':');
            const std::string name = w.substr(0, colon);
            i32 value = -1;
            if (colon != std::string::npos) value = std::atoi(w.c_str() + colon + 1);
            r.exeFlags[name] = value;
        }
        return r;
    }();
    return s;
}

}  // namespace

bool debugFeature(DebugFeature feature) { return switches().on[size_t(feature)]; }

const std::vector<std::string>& debugCheatWords() { return switches().cheats; }
const std::vector<std::string>& debugDisplayWords() { return switches().displays; }

bool debugWordHas(const std::vector<std::string>& words, const char* word) {
    return std::find(words.begin(), words.end(), "all") != words.end() ||
           std::find(words.begin(), words.end(), word) != words.end();
}

i32 debugWordValue(const std::vector<std::string>& words, const char* name) {
    const size_t n = std::strlen(name);
    for (const std::string& w : words)
        if (w.size() > n + 1 && w.compare(0, n, name) == 0 && w[n] == '=') return std::atoi(w.c_str() + n + 1);
    return -1;
}

i32 debugRegion() { return switches().region; }

i32 debugExeFlag(const char* name) {
    const auto it = switches().exeFlags.find(lower(name));
    return it == switches().exeFlags.end() ? -2 : it->second;
}

std::string debugStartupLine() {
    std::string line;
    const auto add = [&](const std::string& s) { line += (line.empty() ? "" : "; ") + s; };
    if (debugFeature(DebugFeature::Menu))
        add("developer menus: F10 opens the pause + Debug + Cheat pages in play (W/S move, Enter confirms, Esc backs out)");
    if (debugFeature(DebugFeature::Launcher)) add("map launcher: the top menu's MAP LAUNCHER row");
    if (debugFeature(DebugFeature::Cheats)) {
        std::string words;
        for (const std::string& w : debugCheatWords()) words += (words.empty() ? "" : ",") + w;
        add("cheats on from the start: " + words);
    }
    if (debugFeature(DebugFeature::Displays)) {
        std::string words;
        for (const std::string& w : debugDisplayWords()) words += (words.empty() ? "" : ",") + w;
        add("debug displays on: " + words);
    }
    if (debugRegion() != -1) add("ZD_REGION set (the exe's /Region:)");
    for (const auto& [name, value] : switches().exeFlags)
        add("exe switch /" + name + (value >= 0 ? ":" + std::to_string(value) : std::string()));
    return line.empty() ? std::string() : "ZD_DEBUG: " + line;
}

}  // namespace core
