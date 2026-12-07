#include "ExeOptionsCheck.h"

#include "PosixShim.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "App/ExeOptions.h"

// The exe's option parser (docs/formats/engine_options.md; Host/App/ExeOptions.h): exeOptionsCheck is the body of
// `zd_dump <Data dir> --check-exe-options`. For a text of options it prints what the parser set, the fields that
// differ from the exe's static values, and compares them with what 0x5FEA10 sets for that text (read from its code,
// each case names the quirk it shows). It needs no game data.
namespace Host::Tools {
namespace {

using Host::App::ExeOptions;

int failureCount = 0;

// What the parser set: each field that is not the exe's static value, "name=value" (a flag alone as "name")
std::string changes(const ExeOptions& options) {
    const ExeOptions fresh;
    std::string text;
    const auto add = [&](const std::string& part) { text += (text.empty() ? "" : " ") + part; };
    const auto number = [&](const char* name, i32 value, i32 original) {
        if (value != original) add(std::string(name) + "=" + std::to_string(value));
    };
    const auto flag = [&](const char* name, bool value, bool original) {
        if (value != original) add(name);
    };
    const auto optional = [&](const char* name, const std::optional<i32>& value) {
        if (value) add(std::string(name) + "=" + std::to_string(*value));
    };
    const auto words = [&](const char* name, const std::string& value) {
        if (!value.empty()) add(std::string(name) + "=\"" + value + "\"");
    };

    number("checkFpsMem", options.checkFpsMem, fresh.checkFpsMem);
    flag("memPools", options.memPools, fresh.memPools);
    number("skipMips", options.skipMips, fresh.skipMips);
    flag("fullVersion", options.fullVersion, fresh.fullVersion);
    flag("shareableSaveGame", options.shareableSaveGame, fresh.shareableSaveGame);
    flag("forceAiTarget", options.forceAiTarget, fresh.forceAiTarget);
    number("aiTargetBuild", options.aiTargetBuild, fresh.aiTargetBuild);
    number("region", options.region, fresh.region);
    number("shaderLog", options.shaderLog, fresh.shaderLog);
    words("cfgDefine", options.cfgDefine);
    words("cfgUndef", options.cfgUndef);
    words("cfgTarget", options.cfgTarget);
    flag("noDirectXHardware", options.noDirectXHardware, fresh.noDirectXHardware);
    flag("fullscreen", options.fullscreen, fresh.fullscreen);
    number("width", options.width, fresh.width);
    number("height", options.height, fresh.height);
    flag("cpuProfiler", options.cpuProfiler, fresh.cpuProfiler);
    flag("gpuProfiler", options.gpuProfiler, fresh.gpuProfiler);
    number("vsync", options.vsync, fresh.vsync);
    optional("maxDtFrames", options.maxDtFrames);
    optional("forceDtFrames", options.forceDtFrames);
    number("msaa", options.msaa, fresh.msaa);
    words("projectId", options.projectId);
    flag("textureCapture", options.textureCapture, fresh.textureCapture);
    number("renderPath", options.renderPath, fresh.renderPath);
    if (options.worldKey) {
        char key[16];
        std::snprintf(key, sizeof(key), "0x%X", *options.worldKey);
        add(std::string("worldKey=") + key);
    }

    flag("noUniverse", !options.universe, !fresh.universe);
    flag("noSectorRender", options.noSectorRender, fresh.noSectorRender);
    flag("noSectorApply", options.noSectorApply, fresh.noSectorApply);
    flag("whiteAmbient", options.whiteAmbient, fresh.whiteAmbient);
    flag("noCpp", options.noCpp, fresh.noCpp);
    flag("noCrashReporter", options.noCrashReporter, fresh.noCrashReporter);
    number("soundFlags", i32(options.soundFlags), i32(fresh.soundFlags));
    flag("showTpInputs", options.showTpInputs, fresh.showTpInputs);
    number("jobThreads", options.jobThreads, fresh.jobThreads);
    number("uplayDummy", options.uplayDummy, fresh.uplayDummy);
    optional("ragdollMaxCount", options.ragdollMaxCount);
    flag("hiResShadowBuffer", options.hiResShadowBuffer, fresh.hiResShadowBuffer);
    flag("gobs", options.gobs, fresh.gobs);
    number("limitFrame", options.limitFrame, fresh.limitFrame);
    flag("checkMemory", options.checkMemory, fresh.checkMemory);
    number("socketSendBufferSize", options.socketSendBufferSize, fresh.socketSendBufferSize);
    number("socketRecvBufferSize", options.socketRecvBufferSize, fresh.socketRecvBufferSize);
    flag("noPopup", !options.popup, !fresh.popup);
    words("dataFolder", options.dataFolder);
    return text;
}

// A text of options against what 0x5FEA10 sets for it
void expectParsed(const std::string& text, const std::string& want, const char* what) {
    const std::string got = changes(Host::App::parseExeOptions(text));
    const bool same = got == want;
    std::printf("%s %s: %s -> %s\n", same ? "ok  " : "FAIL", what, text.c_str(),
                got.empty() ? "(nothing)" : got.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.empty() ? "(nothing)" : want.c_str());
        failureCount++;
    }
}

void expectText(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, got.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.c_str());
        failureCount++;
    }
}

void expectCount(size_t got, size_t want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %zu\n", same ? "ok  " : "FAIL", what, got);
    if (!same) {
        std::printf("     wanted: %zu\n", want);
        failureCount++;
    }
}

// What the alias variables give: the three of them set, and then cleared
std::string aliasesWith(const char* region, const char* flags, const char* noSound) {
    const auto set = [](const char* name, const char* value) {
        if (value)
            setenv(name, value, 1);
        else
            unsetenv(name);
    };

    set("ZD_REGION", region);
    set("ZD_EXE_FLAGS", flags);
    set("ZD_NO_SOUND", noSound);
    const std::string text = Host::App::aliasText();
    set("ZD_REGION", nullptr);
    set("ZD_EXE_FLAGS", nullptr);
    set("ZD_NO_SOUND", nullptr);
    return text;
}

}  // namespace

int exeOptionsCheck() {
    // The shipped game's own string: /linfsz matches nothing, Data is the BigFile folder, /nocpp is the one option set
    expectParsed("/linfsz Data /nocpp", "noCpp dataFolder=\"Data\"", "the string the exe's boot parses");
    expectParsed("", "", "no text sets nothing");

    // The options this port acts on
    expectParsed("/Region:EU", "region=112", "/Region:EU is 0x70");
    expectParsed("/Region:US", "region=1", "/Region:US");
    expectParsed("/Region:JP", "region=2", "/Region:JP, the Japanese version");
    expectParsed("/Region:GER", "region=64", "/Region:GER is 0x40");
    expectParsed("/region:jp", "region=2", "/Region: and its value are compared without case");
    expectParsed("/Region:JPN", "region=2", "a value that merely starts with JP sets it");
    expectParsed("/Region:XX", "", "an unknown region sets nothing");
    expectParsed("/Region:EU /Region:JP", "region=2", "the later word wins");
    expectParsed("/maxdtframes:30", "maxDtFrames=30", "/maxdtframes:30 (30/60 s)");
    expectParsed("/maxdtframes", "", "/maxdtframes without a number sets nothing");
    expectParsed("/maxdtframes:x", "dataFolder=\":x\"", "/maxdtframes:x sets nothing and ':x' is the next word");
    expectParsed("/maxdtframes:0", "maxDtFrames=0", "/maxdtframes:0");
    expectParsed("/maxdtframesZ:5", "dataFolder=\"Z:5\"", "the rest of an option's word is read as the next word");
    expectParsed("/forcedtframes:2", "forceDtFrames=2", "/forcedtframes:2");
    expectParsed("/forcedtframes:2 /maxdtframes:6", "maxDtFrames=6 forceDtFrames=2", "two options in one text");
    expectParsed("/RagdollMaxCount:2", "ragdollMaxCount=2", "/RagdollMaxCount:2");
    expectParsed("/RagdollMaxCount", "ragdollMaxCount=0", "/RagdollMaxCount without a number is 0");
    expectParsed("/ragdollmaxcount:2", "", "/RagdollMaxCount is compared with strncmp: case counts");
    expectParsed("/RagdollMaxCount:7 /nocpp", "noCpp ragdollMaxCount=7",
                 "the sound-group options skip the rest of the word");
    expectParsed("/nosound", "soundFlags=2", "/nosound is SLib's flag 2");
    expectParsed("/soundnodata", "soundFlags=2", "/soundnodata is flag 2 as well");
    expectParsed("/soundnoengine", "soundFlags=3", "/soundnoengine is flag 1, which brings flag 2");
    expectParsed("/soundxaudio2dbglog /soundxaudio2dbgbreak /soundcafedsp", "soundFlags=44",
                 "the three other sound flags");

    // The rest of the table, in its order
    expectParsed("/checkfpsmem", "checkFpsMem=2", "/checkfpsmem");
    expectParsed("/fpsmem", "checkFpsMem=1", "/fpsmem");
    expectParsed("/mempools", "memPools", "/mempools at the end of the text");
    expectParsed("/mempools /nocpp", "noCpp", "/mempools compares its NUL too: not at the end, it is skipped");
    expectParsed("/skipmips", "skipMips=2", "/skipmips without a number is 2");
    expectParsed("/skipmips:3", "skipMips=3", "/skipmips:3");
    expectParsed("/fullversion", "fullVersion", "/fullversion");
    expectParsed("/SHAREABLESAVEGAME", "shareableSaveGame", "/shareableSaveGame is compared without case");
    expectParsed("/forceaitarget", "", "/forceaitarget alone changes nothing");
    expectParsed("/forceaitarget:debug", "forceAiTarget aiTargetBuild=0", "/forceaitarget:debug");
    expectParsed("/forceaitarget:RELEASE", "forceAiTarget aiTargetBuild=1", "/forceaitarget:release, any case");
    expectParsed("/forceaitarget:optimized", "forceAiTarget aiTargetBuild=2", "/forceaitarget:optimized");
    expectParsed("/forceaitarget:final", "forceAiTarget", "/forceaitarget:final is the shipped build, 3");
    expectParsed("/forceaitarget:other", "dataFolder=\"other\"",
                 "/forceaitarget with another name leaves the flag off");
    expectParsed("/shaderlog", "", "/shaderlog alone is level 1, the static value");
    expectParsed("/shaderlog:3", "shaderLog=3", "/shaderlog:3");
    expectParsed("/cfg-define:FOO", "cfgDefine=\":FOO;\"",
                 "/cfg-define keeps the rest of the word, the colon too, and a ';'");
    expectParsed("/cfg-define BAR /cfg-undefX /cfg-targetY",
                 "cfgDefine=\";\" cfgUndef=\"X;\" cfgTarget=\"Y;\" dataFolder=\"BAR\"",
                 "the config words stop at a blank");
    expectParsed("/nodirectXhardware", "noDirectXHardware", "/nodirectXhardware");
    expectParsed("/fullscreen", "fullscreen", "/fullscreen");
    expectParsed("/fullscreenfoo", "fullscreen dataFolder=\"foo\"",
                 "a word that merely starts with an option's name sets it");
    expectParsed("/res1280x720", "width=1280 height=720", "/res<W>x<H>");
    expectParsed("/res800*600", "width=800 height=600", "/res<W>*<H>");
    expectParsed("/res1024", "width=1024", "/res<W> alone");
    expectParsed("/resolution", "dataFolder=\"olution\"", "/res matches any word that starts with it");
    expectParsed("/CPUProfiler /GPUProfiler", "cpuProfiler gpuProfiler", "the profilers");
    expectParsed("/vsync", "vsync=1", "/vsync is 1");
    expectParsed("/vsynch", "vsync=1", "/vsynch is /vsync");
    expectParsed("/vsync:2", "vsync=2", "/vsync:2");
    expectParsed("/vsync:0", "", "/vsync:0 is the static value");
    expectParsed("/msaa", "", "/msaa alone is 0");
    expectParsed("/msaa:4", "msaa=4", "/msaa:4");
    expectParsed("/projectid:Rabbids", "projectId=\"Rabbids\"", "/projectid:Rabbids");
    expectParsed("/projectid:Other", "dataFolder=\"Other\"", "an unknown project name is read as the next word");
    expectParsed("/TextureCapture", "textureCapture", "/TextureCapture");
    expectParsed("/render:forward", "renderPath=1", "/render:forward");
    expectParsed("/render:Deferred", "renderPath=0", "/render:deferred, any case");
    expectParsed("/render:lightprepass", "renderPath=2", "/render:lightprepass");
    expectParsed("/render:forward2", "renderPath=1 dataFolder=\"2\"", "the render name ends at the first non-letter");
    expectParsed("/wogDEADBEEF", "worldKey=0xDEADBEEF", "/wog<hex>");
    expectParsed("/wol1a", "worldKey=0x1A", "/wol<hex> is the same variable");
    expectParsed("/wogXYZ1", "worldKey=0x1", "a character that is no hex digit is skipped");
    expectParsed("/NoUniverse", "noUniverse", "/nouniverse is compared without case");
    expectParsed("/nosectorender /nosectoapply /whiteambiant", "noSectorRender noSectorApply whiteAmbient",
                 "the sector and ambient flags");
    expectParsed("/nocpp /nocrashreporter", "noCpp noCrashReporter", "/nocpp and /nocrashreporter");
    expectParsed("/showtpinputs", "showTpInputs", "/showTPInputs is compared without case");
    expectParsed("/jobthd:5", "jobThreads=5", "/jobthd:5");
    expectParsed("/jobthd", "", "/jobthd without a number sets nothing");
    expectParsed("/uplaydummy", "uplayDummy=1", "/uplaydummy");
    expectParsed("/nouplaydummy", "", "/nouplaydummy is 0, the static value");
    expectParsed("/hiresshadowbuffer /gobs", "hiResShadowBuffer gobs", "/hiresshadowbuffer and /gobs");
    expectParsed("/LimitFrame=30", "limitFrame=30", "/LimitFrame=30");
    expectParsed("/limitframe=60 /nocpp", "noCpp limitFrame=60", "/LimitFrame is compared without case");
    expectParsed("/LimitFrame", "", "/LimitFrame without '=' reads to the end of the text [I]");
    expectParsed("/CheckMemory", "checkMemory", "/CheckMemory");
    expectParsed("/socketSendBufferSize=1024 /socketRecvBufferSize=2048",
                 "socketSendBufferSize=1024 socketRecvBufferSize=2048", "the socket buffer sizes");
    expectParsed("/nopopup", "noPopup", "/nopopup");

    // Words that are not options
    expectParsed("/unknown:thing /nocpp", "noCpp", "an unknown option is skipped to the next blank");
    expectParsed("/unknown:\"a b\" /nocpp", "noCpp", "a quoted blank does not end a skipped word");
    expectParsed("\"C:\\Program Files\\Data\" /nocpp", "noCpp dataFolder=\"C:\\Program Files\\Data\"",
                 "a quoted bare word");
    expectParsed("First Second", "dataFolder=\"Second\"", "the last bare word is the folder");
    expectParsed("/", "", "a lone slash");

    // What the parser matched, in order, and what this port does not act on
    {
        const ExeOptions options =
            Host::App::parseExeOptions("/Region:JP /fullscreen /msaa:4 /nosound /fullscreen /maxdtframes:30");
        std::string given;
        for (const ExeOptions::Given& option : options.given) given += (given.empty() ? "" : " ") + option.text;
        expectText(given, "/Region:JP /fullscreen /msaa:4 /nosound /fullscreen /maxdtframes:30",
                   "the words matched, as given");

        std::string ignored;
        for (const std::string& name : Host::App::ignoredOptions(options))
            ignored += (ignored.empty() ? "" : " ") + name;
        expectText(ignored, "/msaa", "the options the port does not act on, each once");
        expectCount(Host::App::ignoredOptions(Host::App::parseExeOptions("/Region:JP /RagdollMaxCount:2")).size(), 0,
                    "no ignored option when only the acted-on ones are given");
    }

    // The aliases, read as option text before the command line
    expectText(aliasesWith("JP", nullptr, nullptr), "/Region:JP", "ZD_REGION is /Region:");
    expectText(aliasesWith(nullptr, "/maxdtframes:6 /RagdollMaxCount:2", nullptr), "/maxdtframes:6 /RagdollMaxCount:2",
               "ZD_EXE_FLAGS is its words");
    expectText(aliasesWith(nullptr, "maxdtframes:6,forcedtframes:1;nosound", nullptr),
               "/maxdtframes:6 /forcedtframes:1 /nosound",
               "ZD_EXE_FLAGS takes commas, semicolons and a missing slash as it always did");
    expectText(aliasesWith(nullptr, nullptr, "1"), "/nosound", "ZD_NO_SOUND is /nosound");
    expectText(aliasesWith("EU", "/forcedtframes:2", "1"), "/Region:EU /forcedtframes:2 /nosound",
               "the aliases in their order");
    expectText(aliasesWith(nullptr, nullptr, nullptr), "", "no alias, no text");

    // The command line: the exe's words come out, paths and the port's own options stay
    {
        char arguments[][32] = {"ZOMBI",   "--headless",      "/Region:JP", "/",        "/tmp",         "--size",
                                "640x480", "/maxdtframes:30", "--data",     "/missing", "/missing/Data"};
        std::vector<char*> argv;
        for (char* argument : arguments) argv.push_back(argument);
        std::vector<char*> rest;
        Host::App::exeOptionsFromCommandLine(int(argv.size()), argv.data(), rest);

        std::string kept;
        for (char* argument : rest) kept += (kept.empty() ? "" : " ") + std::string(argument);
        expectText(
            kept, "ZOMBI --headless / /tmp --size 640x480 --data /missing /missing/Data",
            "the command line keeps its paths (also a missing one: the value of --data, or with a slash) and its own options");
        expectText(changes(Host::App::exeOptions()), "region=2 maxDtFrames=30",
                   "the process's options came from the words");
    }

    std::printf("exe options check: %s\n", failureCount ? "FAILED" : "ok");
    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
