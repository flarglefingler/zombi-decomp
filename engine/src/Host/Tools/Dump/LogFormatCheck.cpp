#include "log_format_check.h"

#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Objects/group_modifier.h"

// The logging layer's checks (docs/conventions.md, Diagnostics): the coded line's format, what logCoded writes to
// stderr, the trace channels while their switches are unset, and the switch table's shape.
namespace Host::Tools {
namespace {

int g_failures = 0;

void expect(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, got.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.c_str());
        g_failures++;
    }
}

void expectTrue(bool condition, const char* what) {
    std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
    if (!condition) g_failures++;
}

// What a call writes to stderr, read back through a pipe
std::string captured(const std::function<void()>& call) {
    int pipeEnds[2];
    if (pipe(pipeEnds) != 0) return "(no pipe)";

    std::fflush(stderr);
    const int saved = dup(2);
    dup2(pipeEnds[1], 2);
    call();
    std::fflush(stderr);
    dup2(saved, 2);
    close(saved);
    close(pipeEnds[1]);

    char text[512] = {};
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
               Gear::logCoded("GRP", Severity::Error, 5029, "GRP modifier $k%08X contains a hole (%s).", 0xAFD0B96Cu,
                              "x.grp");
           }),
           "[GRP]ERR5029: GRP modifier $kAFD0B96C contains a hole (x.grp).\n", "logCoded writes one line to stderr");

    // A line of the exe's, fired where the code mirrors its condition (0x7E0FD4: a group member that is the null key)
    expect(captured([] {
               LyN::Objects::Group group;
               group.members = {{0x11111111u, 0}, {0, 0}, {0x22222222u, 0}};
               LyN::Objects::GroupModifier modifier(0xAFD0B96Cu, 0x33333333u, group);
           }),
           "[GRP]ERR5029: GRP modifier $kAFD0B96C contains a hole.\n",
           "a group with a null member writes the exe's line");
    expect(captured([] {
               LyN::Objects::Group group;
               group.members = {{0x11111111u, 0}};
               LyN::Objects::GroupModifier modifier(0xAFD0B96Cu, 0x33333333u, group);
           }),
           "", "a group without a hole writes nothing");

    // The trace channels are quiet while their switch is unset (a script's environment has none of them)
    expectTrue(!Gear::traceOn(Gear::Channel::DoorSave) || Gear::switchGet("ZD_DOOR_SAVE_TRACE") != nullptr,
               "a trace channel follows its switch");
    expect(Gear::traceSwitch(Gear::Channel::Section), "ZD_SECTION_TRACE", "a channel's switch name");

    // The switch table: names unique, spelled ZD_..., kinds from the vocabulary, a description each
    const std::set<std::string> kinds = {"set", "on", "number", "text", "list", "path"};
    std::set<std::string> names;
    size_t bad = 0;
    for (const Gear::DebugSwitch& row : Gear::debugSwitches()) {
        const bool good = std::strncmp(row.name, "ZD_", 3) == 0 && kinds.count(row.kind) && *row.description &&
                          *row.area && names.insert(row.name).second;
        if (!good) {
            std::printf("FAIL switch row %s\n", row.name);
            bad++;
        }
    }

    expectTrue(bad == 0, "every switch row is well formed and unique");
    expectTrue(Gear::debugSwitchFind("ZD_DEBUG") != nullptr && Gear::debugSwitchFind("ZD_NOT_A_SWITCH") == nullptr,
               "debugSwitchFind");
    if (bad) g_failures++;

    std::printf("%zu switches declared\n", Gear::debugSwitches().size());
    std::printf("%s\n", g_failures ? "log format check: FAILED" : "log format check: ok");
    return g_failures ? 1 : 0;
}

}  // namespace Host::Tools
