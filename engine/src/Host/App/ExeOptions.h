#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Gear/Types.h"

// ExeOptions: the exe's launch options, read the way the exe reads them. ZOMBI.exe has one option parser, 0x5FEA10: a
// string of `/name`, `/name:value` and bare words, matched one after another by prefix (`strncmp`, or `_strnicmp` for
// the options the table marks), so `/maxdtframes:30` sets the largest frame time, and a word that merely starts with an
// option's name sets it. The shipped exe never gets an option (its boot parses the constant "/linfsz Data /nocpp",
// docs/formats/engine_options.md section 1), so reading the command line is ours: a launch with `/Region:JP` now works
// (docs/deviations.md 23). The port's own `--` options (--data, --size, --wog, --headless...) stay beside them.
//
// Where the text comes from, in the order the parser reads it (a later word wins, as in the exe):
//   1. the aliases: ZD_REGION, ZD_EXE_FLAGS and ZD_NO_SOUND, each read as option text (aliasText);
//   2. the command line's words that begin with `/` and are no path (exeOptionsFromCommandLine).
//
// Readers: Viewer.cpp (the frame time, /maxdtframes and /forcedtframes, the audio start, /nosound) reads exeOptions()
// itself, and so does the shader start-up check (Render/ShaderManifest.h, /shaderlog); the gamecode and the physics reach the other two through the engine's own objects, as in the exe (the region
// through bootEnvironment::Interface, 0x607F40; /RagdollMaxCount through the physics manager, 0x645530).
// Was: Gear::debugRegion and Gear::debugExeFlag (Gear/Logging/DebugSwitches). Specified by
// docs/formats/engine_options.md.
namespace Host::App {

// What 0x5FEA10 sets. Each field is the exe's variable with its static initial value; the comments name the variable.
struct ExeOptions {
    // A word the parser matched: the option's name as the table of engine_options.md spells it, and the word as given
    struct Given {
        std::string name;
        std::string text;
    };

    i32 checkFpsMem = 0;  // DAT_00D9B4CC: 2 for /checkfpsmem, 1 for /fpsmem
    bool memPools = false;  // DAT_00D9B4D4
    i32 skipMips = 0;  // DAT_00D93DB0: 2 without a number
    bool fullVersion = false;  // DAT_00D9D2CC
    bool shareableSaveGame = false;  // DAT_00D9D2D0
    bool forceAiTarget = false;  // DAT_00DA7548
    i32 aiTargetBuild = 3;  // DAT_00D3276C: 0 debug, 1 release, 2 optimized, 3 final (the shipped DLL's)
    i32 region = -1;  // DAT_00D326E4: 0x70 EU, 1 US, 2 JP, 0x40 GER, -1 none
    i32 shaderLog = 1;  // DAT_00D310F8
    std::string cfgDefine;  // DAT_00D9CCB8: the words after /cfg-define, each closed by ';'
    std::string cfgUndef;  // DAT_00D9CEB8
    std::string cfgTarget;  // DAT_00D9D0B8
    bool noDirectXHardware = false;  // DAT_00D9D3E0
    bool fullscreen = false;  // DAT_00D9D3DC
    i32 width = -1;  // DAT_00D326F0
    i32 height = -1;  // DAT_00D326F4
    bool cpuProfiler = false;  // DAT_00D9D3F0
    bool gpuProfiler = false;  // DAT_00D9D3F4
    i32 vsync = 0;  // DAT_00D9D3EC
    std::optional<i32> maxDtFrames;  // DAT_00D30204 = N / 60 (the exe's static value is 10 / 60)
    std::optional<i32> forceDtFrames;  // DAT_00D93A68 = N / 60 (static 0)
    i32 msaa = 0;  // DAT_00D9D3F8
    std::string projectId;  // the project name 0x6066B0 found, empty for none
    bool textureCapture = false;  // DAT_00D9D3FC
    i32 renderPath = -1;  // DAT_00D326F8: 1 forward, 0 deferred, 2 light prepass, -1 the engine picks
    std::optional<u32> worldKey;  // DAT_00D9D408: /wog<hex> and /wol<hex> (the same variable)
    bool universe = true;  // DAT_00D326DD: /nouniverse clears it
    bool noSectorRender = false;  // DAT_00D9D2B8
    bool noSectorApply = false;  // DAT_00D9D2BC
    bool whiteAmbient = false;  // DAT_00D93E6C
    bool noCpp = false;  // DAT_00D9D3E4 is 0 in both states; whether /nocpp was given
    bool noCrashReporter = false;  // DAT_00D9D3E8
    u32 soundFlags = 0;  // DAT_00D9B7C0 (0x5C1C50: a flag is ORed in, and flag 1 brings flag 2 with it)
    bool showTpInputs = false;  // DAT_00D9D404
    i32 jobThreads = 3;  // DAT_00D32704
    i32 uplayDummy = 0;  // DAT_00DA763C
    std::optional<i32> ragdollMaxCount;  // DAT_00D32700 (static 5): none keeps the physics manager's 5
    bool hiResShadowBuffer = false;  // DAT_00D9D2C8
    bool gobs = false;  // DAT_00D9D400
    i32 limitFrame = -1;  // DAT_00D326FC
    bool checkMemory = false;  // the call through DAT_00D301C0 vt+0xC
    i32 socketSendBufferSize = 0;  // DAT_00D9D2C0
    i32 socketRecvBufferSize = 0;  // DAT_00D9D2C4
    bool popup = true;  // DAT_00D326DE: /nopopup clears it (nothing reads it)
    std::string dataFolder;  // DAT_00D9D2D8: the last bare word
    std::vector<Given> given;  // every option the parser matched, in order

    // SLib's flags 0x5C1C50 takes
    static constexpr u32 kSoundNoEngine = 1;
    static constexpr u32 kSoundNoData = 2;
    static constexpr u32 kSoundStub = 0x10;
    static constexpr u32 kSoundXAudio2DebugLog = 4;
    static constexpr u32 kSoundXAudio2DebugBreak = 8;
    static constexpr u32 kSoundCafeDsp = 0x20;

    // The values DAT_00D326E4 holds (0x5FEA10) and the Japanese version's answer (0x1018F507)
    static constexpr i32 kRegionEurope = 0x70;
    static constexpr i32 kRegionUnitedStates = 1;
    static constexpr i32 kRegionJapan = 2;
    static constexpr i32 kRegionGermany = 0x40;

    // Whether an option of that name was given
    bool wasGiven(const char* name) const;

    // No sound: SLib's flag 2 (/nosound, /soundnodata, and /soundnoengine with it)
    bool soundOff() const { return (soundFlags & kSoundNoData) != 0; }
};

// 0x5FEA10 over a string (words split at white space, `"` quoting a bare word)
ExeOptions parseExeOptions(const std::string& text);

// The aliases, as the option text they stand for: ZD_REGION=JP is "/Region:JP"; ZD_EXE_FLAGS is a list in the exe's
// spelling (blanks, commas or semicolons between words, a leading `/` optional); ZD_NO_SOUND is "/nosound"
std::string aliasText();

// The words of a command line that are exe options (a `/` and a letter, no other `/`, and no file or folder of that name:
// a path on macOS begins with `/` too; the value of --data is always a path), joined with blanks. `rest` gets argv without them (argv[0] first); the process's options are set from
// the aliases and these words. Call once, before anything reads exeOptions().
void exeOptionsFromCommandLine(int argc, char** argv, std::vector<char*>& rest);

// The process's options: the aliases alone until exeOptionsFromCommandLine has run (the tools never run it)
const ExeOptions& exeOptions();

// The options this port does not act on that were given, by name, each once: the Info line of a windowed boot lists them
std::vector<std::string> ignoredOptions(const ExeOptions& options);

// What the line of the windowed boot's developer features says about the options given ("/Region:JP /maxdtframes:30")
std::string givenText(const ExeOptions& options);

}  // namespace Host::App
