#include "App/ExeOptions.h"

#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "Gear/Logging/DebugSwitches.h"

// ExeOptions (source): 0x5FEA10, the exe's option parser, over a string. The exe walks the text word by word; a word
// that starts with `/` is matched against the options in a fixed order, each by prefix (`strncmp`, or `_strnicmp` where
// the table of docs/formats/engine_options.md says), and the first group's options do not stop the search (a word that
// sets one is also tried against the later ones, then skipped to the next blank) while the others end the word where the
// option's own text ends (what follows is read as the next word). A bare word is the BigFile folder.
//
// Two of the exe's matches have an off-by-one that is reproduced: `/mempools` and `/soundstub` compare their name
// WITH the closing NUL (strncmp's length 9), so they match only a word that ends there, and the last word of the string
// at that (docs/known-bugs.md). The exe's reads of `LimitFrame=N` and the socket options scan for `=` and then a digit
// with no check for the end of the text; here a missing one ends the scan at the end of the text and leaves the value
// alone [I] (the exe reads past the buffer).
// Specified by docs/formats/engine_options.md. Was: Gear::debugRegion and Gear::debugExeFlag (DebugSwitches.cpp).

namespace Host::App {

namespace {

// The value DAT_00D9D408 starts from before /wog<hex> adds its digits (DAT_00D93604)
constexpr u32 kWorldKeyStart = 0;

// The digits FUN_00600A80 keeps of a number (the loop stops after 31)
constexpr size_t kMaxNumberDigits = 31;

// The project names 0x6066B0 knows. [I] the exe asks its project list (0x4628A0); the boot registers "Rabbids" there
// (0x462910), the only name read
constexpr const char* kProjectName = "Rabbids";

// The words of a name that the "acted on" rule and the Info line leave out: options this port acts on
const char* const kActedOn[] = {"Region",  "maxdtframes", "forcedtframes", "RagdollMaxCount",
                                "nosound", "soundnodata", "soundnoengine", "fullscreen",
                                "res",     "vsync",       "shaderlog"};

bool digit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
bool blank(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// `strncmp(word, name, length of name)`
bool startsWith(const char* word, const char* name) { return std::strncmp(word, name, std::strlen(name)) == 0; }

// `_strnicmp(word, name, length of name)`
bool startsWithNoCase(const char* word, const char* name) { return strncasecmp(word, name, std::strlen(name)) == 0; }

// The text parser's state: the options being filled and the word's recorded matches
class Parser {
public:
    explicit Parser(ExeOptions& options) : options_(options) {}

    // The text, word by word (0x5FEA10's loop)
    void parse(const std::string& text) {
        const char* p = text.c_str();
        while (true) {
            while (*p && blank(*p)) ++p;
            if (!*p) break;

            if (*p == '/') {
                const char* slash = p;
                const size_t before = options_.given.size();
                p = optionWord(p + 1);
                const std::string word(slash, p > slash ? p : slash + 1);
                for (size_t i = before; i < options_.given.size(); ++i) options_.given[i].text = word;
            } else {
                p = bareWord(p);
            }
        }
    }

private:
    void note(const char* name) { options_.given.push_back({name, {}}); }

    // The `:N` after an option's name: its number and where it ends; none unless a colon and a digit follow (the
    // exe's digit loop of /maxdtframes, /forcedtframes, /msaa, /vsync)
    static const char* colonNumber(const char* p, i32& value) {
        if (*p != ':' || !digit(p[1])) return p;

        const char* end = p + 1;
        while (digit(*end)) ++end;

        value = std::atoi(std::string(p + 1, end).c_str());
        return end;
    }

    // FUN_00600B20 then FUN_00600A80: from `length` characters in, to the `=`, then to the next digit and its number
    // (at most 31 digits). False when the text ends first [I]
    static const char* scanToNumber(const char* p, size_t length, i32& value, bool& found) {
        found = false;
        for (size_t i = 0; i < length; ++i) {
            if (!*p) return p;
            ++p;
        }

        while (*p != '=') {
            if (!*p) return p;
            ++p;
        }

        while (!digit(*p)) {
            if (!*p) return p;
            ++p;
        }

        std::string digits;
        while (digit(*p) && digits.size() < kMaxNumberDigits) digits += *p++;

        value = std::atoi(digits.c_str());
        found = true;
        return p;
    }

    // A word that has set nothing that ends it: skipped to the next blank outside a pair of quotes (the exe's last
    // `else`)
    static const char* skipWord(const char* p) {
        bool quoted = false;
        for (; *p; ++p) {
            if (blank(*p) && !quoted) break;
            if (*p == '"') quoted = !quoted;
        }

        return p;
    }

    // A word without a `/`: the folder the BigFile is opened from (DAT_00D9D2D8); a quoted one runs to the closing quote
    const char* bareWord(const char* p) {
        std::string value;

        if (*p == '"') {
            const char* last = p;
            const char* next = p + 1;
            while (*next && *next != '"') {
                value += *next;
                last = next;
                next = last + 1;
            }

            if (*next) next = last + 2;
            options_.dataFolder = value;
            return next;
        }

        for (; *p && !blank(*p); ++p) value += *p;
        options_.dataFolder = value;
        return p;
    }

    // The words of /cfg-define, /cfg-undef and /cfg-target: the rest of the word up to a blank, then ';'
    const char* configWord(const char* p, size_t nameLength, std::string& target) {
        p += nameLength;
        while (*p && *p != ' ') target += *p++;
        target += ';';
        return p;
    }

    // One option word, `word` just after the slash: 0x5FEA10's chain. Returns where the next word is read from.
    const char* optionWord(const char* word) {
        // The first group sets and goes on: the same word is tried against the rest
        if (startsWith(word, "checkfpsmem")) {
            options_.checkFpsMem = 2;
            note("checkfpsmem");
        } else if (startsWith(word, "fpsmem")) {
            options_.checkFpsMem = 1;
            note("fpsmem");
        }

        if (std::strncmp(word, "mempools", 9) == 0) {  // 9 includes the closing NUL: see the file's comment
            options_.memPools = true;
            note("mempools");
        }

        if (startsWith(word, "skipmips")) {
            options_.skipMips = 2;
            if (word[8] == ':') options_.skipMips = std::atoi(word + 9);
            note("skipmips");
        }

        if (startsWith(word, "fullversion")) {
            options_.fullVersion = true;
            note("fullversion");
        }

        if (startsWithNoCase(word, "shareableSaveGame")) {
            options_.shareableSaveGame = true;
            note("shareableSaveGame");
        }

        if (startsWithNoCase(word, "forceaitarget")) return forceAiTarget(word + std::strlen("forceaitarget"));

        if (startsWithNoCase(word, "Region:")) {
            note("Region");
            const char* value = word + std::strlen("Region:");
            if (startsWithNoCase(value, "EU"))
                options_.region = ExeOptions::kRegionEurope;
            else if (startsWithNoCase(value, "US"))
                options_.region = ExeOptions::kRegionUnitedStates;
            else if (startsWithNoCase(value, "JP"))
                options_.region = ExeOptions::kRegionJapan;
            else if (startsWithNoCase(value, "GER"))
                options_.region = ExeOptions::kRegionGermany;
        }

        if (startsWith(word, "shaderlog")) {
            options_.shaderLog = word[9] == ':' ? std::atoi(word + 10) : 1;
            note("shaderlog");
        }

        if (startsWith(word, "cfg-define")) {
            note("cfg-define");
            return configWord(word, 10, options_.cfgDefine);
        }

        if (startsWith(word, "cfg-undef")) {
            note("cfg-undef");
            return configWord(word, 9, options_.cfgUndef);
        }

        if (startsWith(word, "cfg-target")) {
            note("cfg-target");
            return configWord(word, 10, options_.cfgTarget);
        }

        if (startsWith(word, "nodirectXhardware")) {
            options_.noDirectXHardware = true;
            note("nodirectXhardware");
            return word + 17;
        }

        if (startsWith(word, "fullscreen")) {
            options_.fullscreen = true;
            note("fullscreen");
            return word + 10;
        }

        if (startsWith(word, "res")) return resolution(word + 3);

        if (startsWith(word, "CPUProfiler")) {
            options_.cpuProfiler = true;
            note("CPUProfiler");
            return word + 11;
        }

        if (startsWith(word, "GPUProfiler")) {
            options_.gpuProfiler = true;
            note("GPUProfiler");
            return word + 11;
        }

        if (startsWith(word, "vsync")) {
            note("vsync");
            options_.vsync = 1;
            const char* p = word + 5;
            if (word[5] == 'h') p = word + 6;  // "vsynch"

            i32 value = 0;
            const char* end = colonNumber(p, value);
            if (end != p) options_.vsync = value;
            return end;
        }

        if (startsWith(word, "maxdtframes")) {
            note("maxdtframes");
            i32 value = 0;
            const char* end = colonNumber(word + 11, value);
            if (end != word + 11) options_.maxDtFrames = value;
            return end;
        }

        if (startsWith(word, "forcedtframes")) {
            note("forcedtframes");
            i32 value = 0;
            const char* end = colonNumber(word + 13, value);
            if (end != word + 13) options_.forceDtFrames = value;
            return end;
        }

        if (startsWith(word, "msaa")) {
            note("msaa");
            options_.msaa = 0;
            i32 value = 0;
            const char* end = colonNumber(word + 4, value);
            if (end != word + 4) options_.msaa = value;
            return end;
        }

        if (startsWith(word, "projectid")) {
            note("projectid");
            const char* p = word + 9;
            if (*p != ':') return p;

            // 0x6066B0: the length of the project name the text starts with, 0 for none
            const char* name = p + 1;
            const size_t length = startsWithNoCase(name, kProjectName) ? std::strlen(kProjectName) : 0;
            options_.projectId = std::string(name, length);
            return name + length;
        }

        if (startsWith(word, "TextureCapture")) {
            options_.textureCapture = true;
            note("TextureCapture");
            return word + 14;
        }

        if (startsWith(word, "render")) return renderPath(word + 6);

        if (startsWith(word, "wog") || startsWith(word, "wol")) return worldKey(word);

        return remainingOptions(word);
    }

    // /forceaitarget[:debug|release|optimized|final]: which build of the gamecode library the loader asks for. `p`
    // is after the name
    const char* forceAiTarget(const char* p) {
        note("forceaitarget");
        if (*p != ':') return p;

        ++p;
        options_.forceAiTarget = true;
        static const struct {
            const char* name;
            i32 build;
        } kBuilds[] = {{"debug", 0}, {"release", 1}, {"optimized", 2}, {"final", 3}};

        for (const auto& build : kBuilds) {
            if (startsWithNoCase(p, build.name)) {
                options_.aiTargetBuild = build.build;
                return p + std::strlen(build.name);
            }
        }

        options_.forceAiTarget = false;
        return p;
    }

    // /res<W>x<H> (or <W>*<H>); `p` is after "res"
    const char* resolution(const char* p) {
        note("res");
        if (digit(*p)) {
            const char* end = p;
            while (digit(*end)) ++end;
            options_.width = std::atoi(std::string(p, end).c_str());
            p = end;
        }

        if ((*p == 'x' || *p == '*') && digit(p[1])) {
            const char* end = p + 1;
            while (digit(*end)) ++end;
            options_.height = std::atoi(std::string(p + 1, end).c_str());
            p = end;
        }

        return p;
    }

    // /render:forward|deferred|lightprepass: `p` is after "render"
    const char* renderPath(const char* p) {
        note("render");
        options_.renderPath = -1;
        if (*p != ':') return p;

        ++p;
        std::string name;
        while (std::isalpha(static_cast<unsigned char>(*p))) name += *p++;

        if (strcasecmp(name.c_str(), "forward") == 0)
            options_.renderPath = 1;
        else if (strcasecmp(name.c_str(), "deferred") == 0)
            options_.renderPath = 0;
        else if (strcasecmp(name.c_str(), "lightprepass") == 0)
            options_.renderPath = 2;

        return p;
    }

    // /wog<hex>, /wol<hex>: the same variable, the hexadecimal digits of the word (the letters A to F in either case,
    // any other character skipped), up to a blank
    const char* worldKey(const char* word) {
        note(startsWith(word, "wog") ? "wog" : "wol");

        u32 key = kWorldKeyStart;
        const char* p = word + 3;
        while (*p && *p != ' ') {
            const int c = std::toupper(static_cast<unsigned char>(*p++));
            if (std::isdigit(c))
                key = key * 16 + u32(c - '0');
            else if (c > '@' && c < 'G')
                key = key * 16 + u32(c - 'A' + 10);
        }

        options_.worldKey = key;
        return p;
    }

    // The rest of the chain (after /wog and /wol): the options that end the word where their own text ends, the sound
    // flags (which skip the rest of the word), and the last group
    const char* remainingOptions(const char* word) {
        if (startsWithNoCase(word, "nouniverse")) {
            options_.universe = false;
            note("nouniverse");
            return word + 10;
        }

        if (startsWith(word, "nosectorender")) {
            options_.noSectorRender = true;
            note("nosectorender");
            return word + 13;
        }

        if (startsWith(word, "nosectoapply")) {
            options_.noSectorApply = true;
            note("nosectoapply");
            return word + 12;
        }

        if (startsWith(word, "whiteambiant")) {
            options_.whiteAmbient = true;
            note("whiteambiant");
            return word + 12;
        }

        if (startsWith(word, "nocpp")) {
            options_.noCpp = true;
            note("nocpp");
            return word + 5;
        }

        if (startsWith(word, "nocrashreporter")) {
            options_.noCrashReporter = true;
            note("nocrashreporter");
            return word + 15;
        }

        soundOptions(word);
        return lastGroup(word);
    }

    // 0x5C1C50: the flag is ORed in, flag 1 brings flag 2
    void soundFlag(u32 flag) {
        options_.soundFlags |= flag;
        if (options_.soundFlags & ExeOptions::kSoundNoEngine) options_.soundFlags |= ExeOptions::kSoundNoData;
    }

    // The sound options, each setting a flag of SLib and none ending the word. "soundnoengine" compares 11 characters
    // and "soundstub" 9 with the NUL, as the exe does
    void soundOptions(const char* word) {
        if (std::strncmp(word, "soundnoengine", 0xb) == 0) {
            soundFlag(ExeOptions::kSoundNoEngine);
            note("soundnoengine");
        }

        if (std::strncmp(word, "soundstub", 9) == 0) {  // 9 includes the closing NUL: see the file's comment
            soundFlag(ExeOptions::kSoundStub);
            note("soundstub");
        } else if (startsWith(word, "soundnodata")) {
            soundFlag(ExeOptions::kSoundNoData);
            note("soundnodata");
        } else if (startsWith(word, "nosound")) {
            soundFlag(ExeOptions::kSoundNoData);
            note("nosound");
        } else if (startsWith(word, "soundxaudio2dbglog")) {
            soundFlag(ExeOptions::kSoundXAudio2DebugLog);
            note("soundxaudio2dbglog");
        } else if (startsWith(word, "soundxaudio2dbgbreak")) {
            soundFlag(ExeOptions::kSoundXAudio2DebugBreak);
            note("soundxaudio2dbgbreak");
        } else if (startsWith(word, "soundcafedsp")) {
            soundFlag(ExeOptions::kSoundCafeDsp);
            note("soundcafedsp");
        } else if (startsWithNoCase(word, "showTPInputs")) {
            options_.showTpInputs = true;
            note("showTPInputs");
        } else if (startsWith(word, "jobthd")) {
            if (word[6] == ':') options_.jobThreads = std::atoi(word + 7);
            note("jobthd");
        } else if (startsWith(word, "nouplaydummy")) {
            options_.uplayDummy = 0;
            note("nouplaydummy");
        } else if (startsWith(word, "uplaydummy")) {
            options_.uplayDummy = 1;
            note("uplaydummy");
        } else if (startsWith(word, "RagdollMaxCount")) {
            options_.ragdollMaxCount = word[15] == ':' ? std::atoi(word + 16) : 0;
            note("RagdollMaxCount");
        }
    }

    // The last group (0x60030E): options that end the word where their text ends, and the skip of whatever is left
    const char* lastGroup(const char* word) {
        if (startsWith(word, "hiresshadowbuffer")) {
            options_.hiResShadowBuffer = true;
            note("hiresshadowbuffer");
            return word + 17;
        }

        if (startsWith(word, "gobs")) {
            options_.gobs = true;
            note("gobs");
            return word + 4;
        }

        if (startsWithNoCase(word, "LimitFrame")) {
            note("LimitFrame");
            bool found = false;
            i32 value = 0;
            const char* end = scanToNumber(word, 10, value, found);
            if (found) options_.limitFrame = value;
            return end;
        }

        if (startsWithNoCase(word, "CheckMemory")) {
            options_.checkMemory = true;
            note("CheckMemory");
            return word + 11;
        }

        if (startsWithNoCase(word, "socketSendBufferSize")) {
            note("socketSendBufferSize");
            bool found = false;
            i32 value = 0;
            const char* end = scanToNumber(word, 20, value, found);
            if (found) options_.socketSendBufferSize = value;
            return end;
        }

        if (startsWithNoCase(word, "socketRecvBufferSize")) {
            note("socketRecvBufferSize");
            bool found = false;
            i32 value = 0;
            const char* end = scanToNumber(word, 20, value, found);
            if (found) options_.socketRecvBufferSize = value;
            return end;
        }

        if (startsWithNoCase(word, "nopopup")) {
            options_.popup = false;
            note("nopopup");
            return word + 7;
        }

        return skipWord(word);
    }

    ExeOptions& options_;
};

// The process's options. The aliases alone until the command line has been read
ExeOptions& processOptions() {
    static ExeOptions options = parseExeOptions(aliasText());
    return options;
}

// An argument that is an exe option: a `/` and a letter, no further `/`, and no file or folder of that name (a path on
// macOS begins with `/` too: the Data folder may be given first, or after --data, whether or not it exists yet)
bool isExeOption(const char* argument) {
    if (argument[0] != '/' || !std::isalpha(static_cast<unsigned char>(argument[1])) || std::strchr(argument + 1, '/'))
        return false;

    std::error_code error;
    return !std::filesystem::exists(argument, error);
}

}  // namespace

bool ExeOptions::wasGiven(const char* name) const {
    return std::any_of(given.begin(), given.end(), [&](const Given& option) { return option.name == name; });
}

ExeOptions parseExeOptions(const std::string& text) {
    ExeOptions options;
    Parser(options).parse(text);
    return options;
}

std::string aliasText() {
    std::string text;
    const auto add = [&](const std::string& word) { text += (text.empty() ? "" : " ") + word; };

    if (const char* region = Gear::switchGet("ZD_REGION")) add(std::string("/Region:") + region);

    if (const char* flags = Gear::switchGet("ZD_EXE_FLAGS")) {
        std::string word;
        for (const char* p = flags;; ++p) {
            if (!*p || *p == ' ' || *p == ',' || *p == ';') {
                if (!word.empty()) add(word[0] == '/' ? word : "/" + word);
                word.clear();
                if (!*p) break;
            } else {
                word += *p;
            }
        }
    }

    if (Gear::switchGet("ZD_NO_SOUND")) add("/nosound");
    return text;
}

void exeOptionsFromCommandLine(int argc, char** argv, std::vector<char*>& rest) {
    std::string text = aliasText();

    rest.clear();
    if (argc > 0) rest.push_back(argv[0]);

    for (int i = 1; i < argc; i++) {
        const bool dataValue = i > 1 && std::strcmp(argv[i - 1], "--data") == 0;
        if (!dataValue && isExeOption(argv[i])) {
            text += (text.empty() ? "" : " ") + std::string(argv[i]);
        } else {
            rest.push_back(argv[i]);
        }
    }

    processOptions() = parseExeOptions(text);
}

const ExeOptions& exeOptions() { return processOptions(); }

std::vector<std::string> ignoredOptions(const ExeOptions& options) {
    std::vector<std::string> names;
    for (const ExeOptions::Given& option : options.given) {
        const bool acted = std::any_of(std::begin(kActedOn), std::end(kActedOn),
                                       [&](const char* name) { return option.name == name; });
        const std::string spelled = "/" + option.name;
        if (!acted && std::find(names.begin(), names.end(), spelled) == names.end()) names.push_back(spelled);
    }

    return names;
}

std::string givenText(const ExeOptions& options) {
    std::string text;
    for (const ExeOptions::Given& option : options.given) text += (text.empty() ? "" : " ") + option.text;
    return text;
}

}  // namespace Host::App
