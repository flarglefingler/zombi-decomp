#include "LogFormatCheck.h"

#include "PosixShim.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Module.h"
#include "Gear/Logging/Trace.h"
#include "Objects/Object.h"

// The logging layer's checks (docs/conventions.md, Diagnostics): the coded line's format, what logCoded writes to
// stderr, the module registry (the original's tags, ours, the channels' modules), the trace channels while their
// switches are unset, and the switch table's shape. The sink list, the levels and the file sink are
// --check-log-sinks (LogSinksCheck.cpp). logFormatCheck is the
// body of `zd_dump <Data dir> --check-log-format`: it prints one "ok" or "FAIL" line per check and returns 1 when
// one failed. It needs no game data.
namespace Host::Tools {
namespace {

// The longest stderr text captured() reads back (one coded line is far shorter).
constexpr size_t kCapturedTextCapacity = 512;

// The length of the "ZD_" prefix every debug switch is spelled with.
constexpr size_t kSwitchPrefixLength = 3;

// The keys the group-modifier checks use: a made-up modifier, its owner, and the members of a group (a null member
// is the hole the exe complains about, 0x7E0FD4).
constexpr u32 kTestModifierKey = 0xAFD0B96Cu;
constexpr u32 kTestOwnerKey = 0x33333333u;
constexpr u32 kTestFirstMemberKey = 0x11111111u;
constexpr u32 kTestSecondMemberKey = 0x22222222u;

int failureCount = 0;

void expect(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, got.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.c_str());
        failureCount++;
    }
}

void expectTrue(bool condition, const char* what) {
    std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
    if (!condition) failureCount++;
}

// What a call writes to stderr, read back through a pipe
std::string captured(const std::function<void()>& call) {
    int pipeEnds[2];
    if (pipe(pipeEnds) != 0) return "(no pipe)";

    std::fflush(stderr);
    const int savedStderr = dup(STDERR_FILENO);
    dup2(pipeEnds[1], STDERR_FILENO);
    call();
    std::fflush(stderr);
    dup2(savedStderr, STDERR_FILENO);
    close(savedStderr);
    close(pipeEnds[1]);

    char text[kCapturedTextCapacity] = {};
    const ssize_t count = read(pipeEnds[0], text, sizeof(text) - 1);
    close(pipeEnds[0]);
    return count > 0 ? std::string(text, size_t(count)) : std::string();
}

}  // namespace

int logFormatCheck() {
    using Gear::Severity;

    // The format of lyn-log-codes.md section 1: [Tag]SEV####: text
    expect(Gear::codedLine("SNF", Severity::Error, 1006, "Global SNF is not enabled on WORLD !n"),
           "[SNF]ERR1006: Global SNF is not enabled on WORLD !n", "an error with a four-digit code");
    expect(Gear::codedLine("Loading", Severity::Error, 6, "SwapRef file $k0000ABCD can't be found in project"),
           "[Loading]ERR0006: SwapRef file $k0000ABCD can't be found in project", "a code below 1000 is zero-padded");
    expect(Gear::codedLine("WORld", Severity::Warning, 9002, "object $k00000001: boom"),
           "[WORld]WAR9002: object $k00000001: boom", "a warning in the port's 9xxx range");
    expect(Gear::codedLine("Sound", Severity::Msg, 1532, "SPY:\tSCR SND_Play."), "[Sound]MSG1532: SPY:\tSCR SND_Play.",
           "a message");
    expect(Gear::codedLine("K3D", Severity::Fatal, 12, "too recent"), "[K3D]FAT0012: too recent", "a fatal line");

    // logCoded: printf formatting, a LyN key as $k%08X, the newline, nothing else on the line
    expect(captured([] {
               Gear::logCoded("GRP", Severity::Error, 5029, "GRP modifier $k%08X contains a hole (%s).",
                              kTestModifierKey, "x.grp");
           }),
           "[GRP]ERR5029: GRP modifier $kAFD0B96C contains a hole (x.grp).\n", "logCoded writes one line to stderr");

    // A line of the exe's, fired where the code mirrors its condition (0x7E0FD4: a group member that is the null key)
    expect(captured([] {
               LyN::Objects::Group group;
               group.members = {{kTestFirstMemberKey, 0}, {0, 0}, {kTestSecondMemberKey, 0}};
               LyN::Objects::GroupModifier modifier(kTestModifierKey, kTestOwnerKey, group);
           }),
           "[GRP]ERR5029: GRP modifier $kAFD0B96C contains a hole.\n",
           "a group with a null member writes the exe's line");
    expect(captured([] {
               LyN::Objects::Group group;
               group.members = {{kTestFirstMemberKey, 0}};
               LyN::Objects::GroupModifier modifier(kTestModifierKey, kTestOwnerKey, group);
           }),
           "", "a group without a hole writes nothing");

    // The module registry (Module.h): the spelling of a tag is the original's, the module found by it in any case
    const char* const registerTags[] = {
        "ACT",          "BIGfile",    "Bink",    "ConFiG", "EVE", "Flexi", "GRI",  "GRP",     "K3D",    "LOC",
        "LiveMoveBank", "Loading",    "OBJ",     "PAR",    "SDP", "SNF",   "SNK",  "SUB",     "Script", "Sound",
        "TBL",          "TOOdynpool", "VEG",     "VIS",    "ViD", "WORld", "ZON",  "Pilot",   "AI",     "COB",
        "MOTION",       "FIRe",       "Rabbids", "TXT",    "SKL", "SAV",   "Edge", "Shaders", "Gear",   "Host"};
    std::set<std::string> tags;
    size_t unknownTags = 0, badRoundTrips = 0;
    for (const char* tag : registerTags) {
        Gear::Module module = Gear::Module::Host;
        if (!Gear::moduleFromTag(tag, &module) || std::strcmp(Gear::moduleTag(module), tag) != 0) {
            std::printf("FAIL tag %s\n", tag);
            unknownTags++;
        }

        tags.insert(tag);
    }

    for (size_t index = 0; index < Gear::kModuleCount; ++index) {
        Gear::Module module = Gear::Module::Host;
        const char* tag = Gear::moduleTag(Gear::Module(index));
        if (!Gear::moduleFromTag(tag, &module) || module != Gear::Module(index)) badRoundTrips++;
    }

    expectTrue(unknownTags == 0 && badRoundTrips == 0 && tags.size() == Gear::kModuleCount &&
                   sizeof(registerTags) / sizeof(registerTags[0]) == Gear::kModuleCount,
               "every module has its tag, and every tag of the register has its module");
    std::printf("%zu modules\n", Gear::kModuleCount);

    Gear::Module found = Gear::Module::Host;
    expectTrue(Gear::moduleFromTag("worLD", &found) && found == Gear::Module::World, "a tag is found in any case");
    expectTrue(!Gear::moduleFromTag("NoSuchModule", &found) && Gear::moduleOfTag("NoSuchModule") == Gear::Module::Host,
               "a tag no module has: not found, and the line is filed under Host");
    expect(Gear::codedLine(Gear::Module::World, Severity::Warning, 9002, "object $k00000001: boom"),
           "[WORld]WAR9002: object $k00000001: boom", "a line by its module is spelled with the module's tag");
    expectTrue(captured([] { Gear::logCoded(Gear::Module::Pilot, Severity::Warning, 9001, "by module"); }) ==
                   captured([] { Gear::logCoded("Pilot", Severity::Warning, 9001, "by module"); }),
               "logCoded by module and by tag write the same line");
    expectTrue(captured([] { Gear::logCoded("NoSuchModule", Severity::Error, 9001, "kept as given"); }) ==
                   "[NoSuchModule]ERR9001: kept as given\n",
               "a tag no module has is written as given");
    expect(std::string(Gear::severityWord(Severity::Msg)) + Gear::severityWord(Severity::Warning) +
               Gear::severityWord(Severity::Error) + Gear::severityWord(Severity::Fatal),
           "MSGWARERRFAT", "the severities' words");

    // Each channel's module: the lines of the original's modules under its own tag, the gamecode's under Rabbids
    expect(std::string(Gear::moduleTag(Gear::traceModule(Gear::Channel::Zone))) + " " +
               Gear::moduleTag(Gear::traceModule(Gear::Channel::Section)) + " " +
               Gear::moduleTag(Gear::traceModule(Gear::Channel::MprStats)) + " " +
               Gear::moduleTag(Gear::traceModule(Gear::Channel::Sound)) + " " +
               Gear::moduleTag(Gear::traceModule(Gear::Channel::Profile)),
           "ZON Rabbids MOTION Sound Gear", "a channel's module");
    expect(Gear::traceSwitch(Gear::Channel::NanTrace), "ZD_NAN_TRACE", "the nan-trace channel has its switch");
    expect(std::string(Gear::traceSwitch(Gear::Channel::Profile)) + " " + Gear::traceSwitch(Gear::Channel::MprStats) +
               " " + Gear::traceSwitch(Gear::Channel::ObjectLists) + " " + Gear::traceSwitch(Gear::Channel::Mouse) +
               " " + Gear::traceSwitch(Gear::Channel::DebugFeatures) + " " +
               Gear::traceSwitch(Gear::Channel::AudioStats),
           "ZD_CPU_PROFILE ZD_MPR_STATS ZD_CHECK_OBJECT_LISTS ZD_MOUSE_LOG ZD_DEBUG ZD_AUDIO_STATS",
           "the other channels have their own switches");

    // The trace channels are quiet while their switch is unset (a script's environment has none of them)
    expectTrue(!Gear::traceOn(Gear::Channel::DoorSave) || Gear::switchGet("ZD_DOOR_SAVE_TRACE") != nullptr,
               "a trace channel follows its switch");
    expect(Gear::traceSwitch(Gear::Channel::Section), "ZD_SECTION_TRACE", "a channel's switch name");

    // The switch table: names unique, spelled ZD_..., kinds from the vocabulary, a description each
    const std::set<std::string> kinds = {"set", "on", "number", "text", "list", "path"};
    std::set<std::string> names;
    size_t badRows = 0;

    for (const Gear::DebugSwitch& row : Gear::debugSwitches()) {
        const bool wellFormed = std::strncmp(row.name, "ZD_", kSwitchPrefixLength) == 0 && kinds.count(row.kind) &&
                                *row.description && *row.area && names.insert(row.name).second;
        if (!wellFormed) {
            std::printf("FAIL switch row %s\n", row.name);
            badRows++;
        }
    }

    expectTrue(badRows == 0, "every switch row is well formed and unique");
    expectTrue(Gear::debugSwitchFind("ZD_DEBUG") != nullptr && Gear::debugSwitchFind("ZD_NOT_A_SWITCH") == nullptr,
               "debugSwitchFind");
    if (badRows) failureCount++;

    std::printf("%zu switches declared\n", Gear::debugSwitches().size());
    std::printf("%s\n", failureCount ? "log format check: FAILED" : "log format check: ok");
    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
