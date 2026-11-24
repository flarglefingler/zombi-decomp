#include "Gear/Logging/Module.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "Gear/Logging/DebugSwitches.h"

// Module.h's registry (the tag of every module, in the order of the enum) and the reading of ZD_LOG.

namespace Gear {
namespace {

// The tag of each module, in the order of Module: the original's spellings (docs/after-finishing/lyn-log-codes.md
// section 3) first, then the tags only this port writes
constexpr const char* kModuleRows[] = {
    "ACT",          "BIGfile",    "Bink",    "ConFiG", "EVE", "Flexi", "GRI",  "GRP",     "K3D",    "LOC",
    "LiveMoveBank", "Loading",    "OBJ",     "PAR",    "SDP", "SNF",   "SNK",  "SUB",     "Script", "Sound",
    "TBL",          "TOOdynpool", "VEG",     "VIS",    "ViD", "WORld", "ZON",  "Pilot",   "AI",     "COB",
    "MOTION",       "FIRe",       "Rabbids", "TXT",    "SKL", "SAV",   "Edge", "Shaders", "Gear",   "Host",
};
static_assert(sizeof(kModuleRows) / sizeof(kModuleRows[0]) == kModuleCount, "a tag for every module");

constexpr const char* kSeverityWords[] = {"MSG", "WAR", "ERR", "FAT"};

bool sameWord(const char* left, const char* right) {
    for (; *left && *right; ++left, ++right) {
        if (std::tolower(static_cast<unsigned char>(*left)) != std::tolower(static_cast<unsigned char>(*right)))
            return false;
    }

    return *left == *right;
}

// A level as ZD_LOG spells it: the three letters of the original, or the word
bool levelFromWord(const std::string& word, Severity* severity) {
    struct Spelling {
        const char* word;
        Severity severity;
    };

    static const Spelling spellings[] = {
        {"MSG", Severity::Msg},      {"INFO", Severity::Msg},        {"WAR", Severity::Warning},
        {"WARN", Severity::Warning}, {"WARNING", Severity::Warning}, {"ERR", Severity::Error},
        {"ERROR", Severity::Error},  {"FAT", Severity::Fatal},       {"FATAL", Severity::Fatal},
    };

    for (const Spelling& spelling : spellings) {
        if (sameWord(word.c_str(), spelling.word)) {
            *severity = spelling.severity;
            return true;
        }
    }

    return false;
}

std::string trimmed(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos) return std::string();

    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

}  // namespace

const char* moduleTag(Module module) { return kModuleRows[size_t(module)]; }

bool moduleFromTag(const char* tag, Module* module) {
    if (!tag) return false;

    for (size_t index = 0; index < kModuleCount; ++index) {
        if (!sameWord(tag, kModuleRows[index])) continue;

        *module = Module(index);
        return true;
    }

    return false;
}

Module moduleOfTag(const char* tag) {
    Module module = Module::Host;
    moduleFromTag(tag, &module);
    return module;
}

const char* severityWord(Severity severity) { return kSeverityWords[size_t(severity)]; }

LogLevels parseLogLevels(const char* text, std::vector<std::string>* rejected) {
    LogLevels levels;
    if (!text) return levels;

    // `*` is the level of every module the list does not name, wherever it stands in the list
    std::optional<Severity> others;

    // The entries are separated by a comma, a space or a semicolon; each is Tag=LEVEL
    std::string entry;
    const std::string all = std::string(text) + ",";
    for (const char character : all) {
        if (character != ',' && character != ' ' && character != ';') {
            entry += character;
            continue;
        }

        if (entry.empty()) continue;

        const size_t equals = entry.find('=');
        const std::string tag = equals == std::string::npos ? entry : trimmed(entry.substr(0, equals));
        const std::string word = equals == std::string::npos ? std::string() : trimmed(entry.substr(equals + 1));

        Severity severity = Severity::Msg;
        Module module = Module::Host;
        const bool everyModule = tag == "*";
        if (equals == std::string::npos || !levelFromWord(word, &severity) ||
            (!everyModule && !moduleFromTag(tag.c_str(), &module))) {
            if (rejected) rejected->push_back(entry);
        } else if (everyModule) {
            others = severity;
        } else {
            levels.level[size_t(module)] = severity;
        }

        entry.clear();
    }

    if (others) {
        for (std::optional<Severity>& level : levels.level) {
            if (!level) level = others;
        }
    }

    return levels;
}

std::optional<Severity> explicitLevel(Module module) {
    static const LogLevels levels = [] {
        std::vector<std::string> rejected;
        const LogLevels parsed = parseLogLevels(switchGet("ZD_LOG"), &rejected);

        // Written straight to stderr: this runs inside the first log line, which must not log
        for (const std::string& entry : rejected)
            std::fprintf(stderr, "warning: ZD_LOG: can't read \"%s\" (expected Tag=MSG, WAR, ERR or FAT)\n",
                         entry.c_str());
        return parsed;
    }();

    return levels.level[size_t(module)];
}

}  // namespace Gear
