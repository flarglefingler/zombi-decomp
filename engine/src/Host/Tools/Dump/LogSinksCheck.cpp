#include "LogSinksCheck.h"
#ifndef _WIN32  // (fork has no Windows form: the stub at the end of the file)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Gear/Logging/Assert.h"
#include "Gear/Logging/CrashLog.h"
#include "Gear/Logging/FatalBox.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/LogFile.h"
#include "Gear/Logging/LogSink.h"
#include "Gear/Logging/Module.h"
#include "Gear/Logging/Sink.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Types.h"

// The log layer's sink checks (docs/after-finishing/wave8-logging-parity.md, 3.2): the record sink list (its order, its
// sixteen places, what a record carries), the console sink's rule for the windowed game and ZD_LOG's levels, and the file
// sink (the stamp, the pieces of a line, the rotation, what the fatal box and a failed assert write into it). The last are
// runs of this program in a child process (`--log-sinks-probe`), because ZD_LOG and ZD_LOG_FILE are read once, at the first
// line. logSinksCheck is the body of `zd_dump <Data dir> --check-log-sinks`: one "ok" or "FAIL" line per check, 1 when one
// failed. It needs no game data, and every file it makes is in a temporary folder it removes. Nothing here prints a path of
// this machine.
namespace Host::Tools {
namespace {

// The status a child ends with from its signal handler for an abort (the shell's 128 + 6), and the status of an uncaught
// exception's handler (Log.cpp)
constexpr int kAbortStatus = 134;
constexpr int kFatalExitStatus = 3;

// How many files the rotation test makes ahead: more than the folder keeps
constexpr u32 kOldFileCount = 12;

// The length of a line's stamp, "HH:MM:SS.mmm "
constexpr size_t kStampLength = 13;

int failureCount = 0;

std::string shown(const std::string& text) {
    std::string out;
    for (char character : text) {
        if (character == '\n') {
            out += "\\n";
        } else {
            out += character;
        }
    }

    return out;
}

void expect(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, shown(got).c_str());
    if (!same) {
        std::printf("     wanted: %s\n", shown(want).c_str());
        failureCount++;
    }
}

void expectTrue(bool condition, const char* what) {
    std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
    if (!condition) failureCount++;
}

// What `call` writes to a file descriptor (stderr or stdout), read back through a pipe
std::string captured(int descriptor, const std::function<void()>& call) {
    int pipeEnds[2];
    if (pipe(pipeEnds) != 0) return "(no pipe)";

    std::fflush(stdout);
    std::fflush(stderr);
    const int saved = dup(descriptor);
    dup2(pipeEnds[1], descriptor);
    call();
    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved, descriptor);
    close(saved);
    close(pipeEnds[1]);

    std::string text;
    char chunk[512];
    ssize_t count;
    while ((count = read(pipeEnds[0], chunk, sizeof(chunk))) > 0) text.append(chunk, size_t(count));
    close(pipeEnds[0]);
    return text;
}

std::string capturedStderr(const std::function<void()>& call) { return captured(STDERR_FILENO, call); }

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

// The text of a file with the stamp of each line taken off; `stamped` says whether every line had one ("HH:MM:SS.mmm ")
std::string withoutStamps(const std::string& text, bool* stamped) {
    *stamped = true;
    std::string out;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start + 1);
        start = end == std::string::npos ? text.size() : end + 1;

        bool matches = line.size() >= kStampLength;
        for (size_t index = 0; matches && index < kStampLength; ++index) {
            const char character = line[index];
            const bool digit = std::isdigit(static_cast<unsigned char>(character)) != 0;
            const bool wantsDigit = index != 2 && index != 5 && index != 8 && index != 12;
            const char separator = index == 8 ? '.' : index == 12 ? ' ' : ':';
            matches = wantsDigit ? digit : character == separator;
        }

        if (!matches) *stamped = false;
        out += matches ? line.substr(kStampLength) : line;
    }

    return out;
}

// What a sink of the check was handed, one entry per record: "Tag:SEV:kind:stream:text;"
struct Recorded {
    std::string text;
};

const char* kindName(Gear::RecordKind kind) {
    static const char* const names[] = {"plain", "coded", "channel", "raw"};
    return names[size_t(kind)];
}

const char* streamName(Gear::Stream stream) {
    static const char* const names[] = {"stderr", "stdout", "none"};
    return names[size_t(stream)];
}

void recordInto(void* data, const Gear::LogRecord& record) {
    static_cast<Recorded*>(data)->text += std::string(Gear::moduleTag(record.module)) + ":" +
                                          Gear::severityWord(record.severity) + ":" + kindName(record.kind) + ":" +
                                          streamName(record.stream) + ":" + shown(std::string(record.text)) + ";";
}

// The lines the sample writes, in the order it writes them (stderr), and the one it writes to stdout
constexpr const char* kSampleStderr = "probe info\n"
                                      "warning: probe warning\n"
                                      "error: probe error\n"
                                      "[Pilot]WAR9001: probe pilot warning\n"
                                      "[Pilot]ERR9002: probe pilot error\n"
                                      "[K3D]WAR9001: probe k3d warning\n"
                                      "[Sound]MSG1532: SPY: probe\n"
                                      "probe zone channel\n";
constexpr const char* kSampleStdout = "probe section channel\n";

void writeSampleLines() {
    using Gear::Severity;
    LOG_INFO("probe info");
    LOG_WARN("probe warning");
    LOG_ERROR("probe error");
    Gear::logCoded("Pilot", Severity::Warning, 9001, "probe pilot warning");
    Gear::logCoded("Pilot", Severity::Error, 9002, "probe pilot error");
    Gear::logCoded(Gear::Module::K3D, Severity::Warning, 9001, "probe k3d warning");
    Gear::logCoded("Sound", Severity::Msg, 1532, "SPY: probe");
    Gear::traceWrite(Gear::Channel::Zone, "probe zone channel\n");
    Gear::traceWrite(Gear::Channel::Section, "probe section channel\n");
}

// The lines of the module probe, in the order it writes them: a status line of a module, one of the host, a warning of
// another module, and a diagnostic of a switch (the channel ZD_LOAD_PROFILE turns on)
constexpr const char* kModuleStatus = "probe k3d status\n";
constexpr const char* kHostStatus = "probe host status\n";
constexpr const char* kSoundWarning = "warning: probe sound warning\n";
constexpr const char* kSwitchLine = "probe load profile\n";

void writeModuleLines() {
    LOG_INFO(Gear::Module::K3D, "probe %s status", "k3d");
    LOG_INFO("probe host status");
    LOG_WARN(Gear::Module::Sound, "probe sound warning");
    Gear::trace(Gear::Channel::LoadProfile, "probe load profile\n");
}

// Without the line that names a text of the sample
std::string without(const std::string& text, const std::string& line) {
    std::string out = text;
    const size_t at = out.find(line);
    if (at != std::string::npos) out.erase(at, line.size());
    return out;
}

// A child's result
struct ProbeRun {
    int status = -1;
    std::string out, err;
};

// Runs `executable <data> --log-sinks-probe <arguments>` in a child process. The child starts with none of the switches of the
// layer set but the ones in `environment`.
ProbeRun runProbe(const char* executable, const std::vector<std::string>& arguments,
                  const std::vector<std::pair<std::string, std::string>>& environment) {
    ProbeRun run;
    int outEnds[2], errEnds[2];
    if (pipe(outEnds) != 0 || pipe(errEnds) != 0) return run;

    std::fflush(stdout);
    std::fflush(stderr);
    const pid_t child = fork();
    if (child == 0) {
        dup2(outEnds[1], STDOUT_FILENO);
        dup2(errEnds[1], STDERR_FILENO);
        close(outEnds[0]);
        close(outEnds[1]);
        close(errEnds[0]);
        close(errEnds[1]);

        unsetenv("ZD_LOG");
        unsetenv("ZD_LOG_FILE");
        unsetenv("ZD_FATAL_BOX");
        unsetenv("ZD_LOAD_PROFILE");
        for (const auto& [name, value] : environment) setenv(name.c_str(), value.c_str(), 1);

        std::vector<std::string> words = {executable, "-", "--log-sinks-probe"};
        words.insert(words.end(), arguments.begin(), arguments.end());
        std::vector<char*> pointers;
        for (std::string& word : words) pointers.push_back(word.data());
        pointers.push_back(nullptr);
        execv(executable, pointers.data());
        _exit(127);
    }

    close(outEnds[1]);
    close(errEnds[1]);

    // Both pipes are read to their end: the probe writes little, far under a pipe's capacity
    char chunk[512];
    ssize_t count;
    while ((count = read(outEnds[0], chunk, sizeof(chunk))) > 0) run.out.append(chunk, size_t(count));
    while ((count = read(errEnds[0], chunk, sizeof(chunk))) > 0) run.err.append(chunk, size_t(count));
    close(outEnds[0]);
    close(errEnds[0]);

    int status = 0;
    waitpid(child, &status, 0);
    run.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return run;
}

// The probe's two ends that show the file: the box's function writes whether the text was already in the log file
void boxReadsFile(const char*, const char*) {
    const std::string content = readFile(Gear::logFilePath());
    std::printf("the box opened with %s in the file\n",
                content.find("fatal-box: Fatal error: probe box text") != std::string::npos ? "its text" : "no text");
}

void boxDoesNothing(const char*, const char*) {}

void onAbort(int) { _exit(kAbortStatus); }

void failAnAssert() {
    volatile int value = 1;
    GEAR_ASSERT(value == 2, "probe assert");
}

}  // namespace

int logSinksProbe(int argc, char** argv) {
    const std::string mode = argc > 0 ? argv[0] : "";
    if (mode == "lines") {
        writeSampleLines();
        return 0;
    }

    // The windowed game's start: with the isolation of a check's run kept ("windowed-isolated"), or lifted as the player's is
    if (mode == "windowed" || mode == "windowed-isolated") {
        if (mode == "windowed") {
            unsetenv("ZD_SAVE_DIR");
            unsetenv("ZD_CONFIG_DIR");
        }

        Gear::useWindowedLog(argc > 1 ? argv[1] : "");
        writeSampleLines();
        return 0;
    }

    // The module lines, in an offline run or in the windowed game's (no log file)
    if (mode == "modules" || mode == "modules-windowed") {
        if (mode == "modules-windowed") Gear::useWindowedLog("");
        writeModuleLines();
        return 0;
    }

    if (mode == "box") {
        Gear::setFatalBox(&boxReadsFile);
        Gear::fatalBox("Fatal error", "probe box text");
        return 0;
    }

    if (mode == "assert") {
        signal(SIGABRT, onAbort);
        failAnAssert();
        return 0;
    }

    if (mode == "fatal") {
        Gear::setFatalBox(&boxDoesNothing);
        Gear::installWindowedFatalHandler();
        throw std::runtime_error("probe exception");
    }

    // A crash in the windowed game (CrashLog.h): its signal and stack to stderr and the file, then the signal's own end
    if (mode == "crash") {
        Gear::useWindowedLog("");
        Gear::installCrashLog();
        volatile int* nowhere = nullptr;
        *nowhere = 1;
        return 0;
    }

    std::fprintf(stderr, "log-sinks-probe: unknown mode\n");
    return 2;
}

int logSinksCheck(const char* executable) {
    using Gear::Module;
    using Gear::RecordKind;
    using Gear::Severity;
    using Gear::Stream;

    // The list: the console sink is the first, sixteen places, the order a record visits them in
    expectTrue(Gear::logSinkCount() == 1, "the list starts with its one console sink");

    Recorded first, second;
    const Gear::LogSink firstSink{&first, &recordInto};
    const Gear::LogSink secondSink{&second, &recordInto};
    expectTrue(Gear::addLogSink(firstSink) && Gear::addLogSink(secondSink) && Gear::logSinkCount() == 3,
               "sinks are added in order");

    // What a line is as a record: its module, severity, kind, stream and exact text (the newline included)
    const std::string console = capturedStderr([] { LOG_INFO("record %d", 1); });
    expect(console, "record 1\n", "the console sink writes a plain line as the layer always wrote it");
    capturedStderr([] {
        LOG_WARN("careful");
        LOG_ERROR("broken");
        Gear::logCoded("Pilot", Severity::Warning, 9001, "coded %s", "line");
        Gear::logCoded("NoSuchTag", Severity::Error, 9002, "unknown tag");
        Gear::logCoded(Module::World, Severity::Warning, 9002, "by module");
        Gear::trace(Gear::Channel::Zone, "never: the channel is off\n");
        Gear::traceWrite(Gear::Channel::Zone, "channel text\n");
    });
    expect(
        first.text,
        "Host:MSG:plain:stderr:record 1\\n;Host:WAR:plain:stderr:warning: careful\\n;"
        "Host:ERR:plain:stderr:error: broken\\n;Pilot:WAR:coded:stderr:[Pilot]WAR9001: coded line\\n;"
        "Host:ERR:coded:stderr:[NoSuchTag]ERR9002: unknown tag\\n;WORld:WAR:coded:stderr:[WORld]WAR9002: by module\\n;"
        "ZON:MSG:channel:stderr:channel text\\n;",
        "a sink gets each line as a record: module, severity, kind, stream, text");
    expectTrue(first.text == second.text, "every sink gets every record, in the order of the list");

    // The sixteen places (the console and the two sinks above take three)
    std::vector<Recorded> filler(Gear::kLogSinkCapacity);
    u32 added = 0;
    while (added < filler.size() && Gear::addLogSink(Gear::LogSink{&filler[added], &recordInto})) added++;
    expectTrue(Gear::logSinkCount() == Gear::kLogSinkCapacity && added == Gear::kLogSinkCapacity - 3,
               "a seventeenth sink is refused");
    for (u32 i = 0; i < added; i++) Gear::removeLogSink(Gear::LogSink{&filler[i], &recordInto});
    expectTrue(Gear::removeLogSink(secondSink) && !Gear::removeLogSink(secondSink) && Gear::logSinkCount() == 2,
               "a sink is removed by its data and callback, once");

    // The stdout channels: the record names the stream, the console writes it there
    first.text.clear();
    const std::string standardOutput =
        captured(STDOUT_FILENO, [] { Gear::traceWrite(Gear::Channel::Section, "section text\n"); });
    expect(standardOutput, "section text\n", "a stdout channel's text is written to stdout");
    expect(first.text, "Rabbids:MSG:channel:stdout:section text\\n;", "and filed under its module");

    // The console sink's rule: everything in an offline run; in the windowed game not the plain lines of severity Msg
    const auto admits = [](RecordKind kind, Severity severity) {
        Gear::LogRecord record;
        record.kind = kind;
        record.severity = severity;
        return Gear::consoleAdmits(record);
    };

    expectTrue(admits(RecordKind::Plain, Severity::Msg) && admits(RecordKind::Plain, Severity::Warning) &&
                   admits(RecordKind::Coded, Severity::Msg) && admits(RecordKind::Channel, Severity::Msg),
               "an offline run's console takes every record");

    Gear::setLogWindowed(true);
    expectTrue(!admits(RecordKind::Plain, Severity::Msg) && admits(RecordKind::Plain, Severity::Warning) &&
                   admits(RecordKind::Plain, Severity::Error) && admits(RecordKind::Coded, Severity::Msg) &&
                   admits(RecordKind::Channel, Severity::Msg),
               "the windowed game's console leaves out the plain status lines and nothing else");

    first.text.clear();
    expect(capturedStderr([] { LOG_INFO("status line"); }), "", "so a status line is not written to stderr");
    expect(first.text, "Host:MSG:plain:stderr:status line\\n;", "though every sink was handed it");
    expect(capturedStderr([] { LOG_WARN("kept"); }), "warning: kept\n", "a warning is written");

    // A plain line that names a module: the same text, filed under the module
    first.text.clear();
    expect(capturedStderr([] {
               LOG_WARN(Gear::Module::Sound, "careful %d", 2);
               LOG_ERROR(Gear::Module::K3D, "broken");
           }),
           "warning: careful 2\nerror: broken\n", "a plain line with a module writes the text of a plain line");
    expect(first.text, "Sound:WAR:plain:stderr:warning: careful 2\\n;K3D:ERR:plain:stderr:error: broken\\n;",
           "and is a record of that module");
    expect(capturedStderr([] { LOG_INFO(Gear::Module::K3D, "module status"); }), "",
           "the windowed game's console leaves out the status line of a module too");
    Gear::setLogWindowed(false);
    Gear::removeLogSink(firstSink);

    // The gamecode library's copy of Gear (LogSink.h, setLogForward) writes nothing itself: it hands each record on
    static std::string forwarded;
    Gear::setLogForward([](const Gear::LogRecord& record) { forwarded += std::string(record.text); });
    expect(capturedStderr([] { LOG_WARN("through the forward"); }), "", "a copy with a forward writes nothing itself");
    Gear::setLogForward(nullptr);
    expect(forwarded, "warning: through the forward\n", "it hands the record to the forward");

    // ZD_LOG's entries
    {
        std::vector<std::string> rejected;
        const Gear::LogLevels levels =
            Gear::parseLogLevels("Pilot=ERR, K3D=war;*=MSG,pilot=fat,Nothing=ERR,K3D,Sound=LOUD", &rejected);
        expectTrue(levels.level[size_t(Module::Pilot)] == Severity::Fatal &&
                       levels.level[size_t(Module::K3D)] == Severity::Warning &&
                       levels.level[size_t(Module::World)] == Severity::Msg,
                   "ZD_LOG entries: the tags and levels in any case, the later entry for a module wins, * the rest");
        expectTrue(rejected == std::vector<std::string>({"Nothing=ERR", "K3D", "Sound=LOUD"}),
                   "an entry with no such module, no level or no = is rejected");

        const Gear::LogLevels starFirst = Gear::parseLogLevels("*=ERR,Pilot=MSG", nullptr);
        expectTrue(starFirst.level[size_t(Module::Pilot)] == Severity::Msg &&
                       starFirst.level[size_t(Module::K3D)] == Severity::Error,
                   "* is the level of the modules the list does not name, wherever it stands");
        expectTrue(!Gear::parseLogLevels("", nullptr).level[size_t(Module::Pilot)] &&
                       !Gear::parseLogLevels(nullptr, nullptr).level[size_t(Module::Pilot)],
                   "no ZD_LOG gives no module a level");
    }

    // The file sink in this process: the stamp, a line that comes in pieces, the level-0 rule of Gear's sink list
    const std::filesystem::path scratch = [] {
        std::error_code error;
        std::string pattern = (std::filesystem::temp_directory_path(error) / "zd-logsinks-XXXXXX").string();
        return mkdtemp(pattern.data()) ? std::filesystem::path(pattern) : std::filesystem::path();
    }();
    if (scratch.empty()) {
        expectTrue(false, "a temporary folder for the file checks");
        std::printf("log sinks check: FAILED\n");
        return 1;
    }

    expectTrue(Gear::openLogFile(scratch / "a.log") && Gear::logSinkCount() == 2 && Gear::sinkCount() == 2 &&
                   Gear::logFilePath() == scratch / "a.log",
               "opening the file puts its sink into both lists");
    capturedStderr([] {
        LOG_INFO("to the file");
        Gear::traceWrite(Gear::Channel::Zone, "one line ");
        Gear::traceWrite(Gear::Channel::Zone, "in two pieces\n");
        Gear::sinkWrite(Gear::kSinkLevelAssert, "\n\nan assert text\n");
        Gear::sinkWrite(0, "level zero\n");
    });
    Gear::closeLogFile();
    expectTrue(Gear::logSinkCount() == 1 && Gear::sinkCount() == 1 && Gear::logFilePath().empty(),
               "closing it takes the sink out of both");

    bool stamped = false;
    const std::string fileText = readFile(scratch / "a.log");
    expect(withoutStamps(fileText, &stamped), "to the file\none line in two pieces\n\n\nan assert text\n",
           "the file has the lines, a stamp at the start of each, and no text of level 0");
    expectTrue(stamped, "every line of the file starts with HH:MM:SS.mmm");
    expectTrue(!Gear::openLogFile(scratch / "no such folder" / "b.log"), "a file that can't be made is refused");

    // The runs in a child process: ZD_LOG, ZD_LOG_FILE, the windowed game's start, the fatal box and a failed assert
    const std::string all = kSampleStderr;
    const std::string pilotWarning = "[Pilot]WAR9001: probe pilot warning\n";

    ProbeRun run = runProbe(executable, {"lines"}, {});
    expectTrue(run.status == 0 && run.err == all && run.out == kSampleStdout,
               "a run with no switch writes the sample lines to stderr and stdout");

    run = runProbe(executable, {"lines"}, {{"ZD_LOG", "Pilot=ERR,K3D=WAR,*=MSG"}});
    expectTrue(run.err == without(all, pilotWarning) && run.out == kSampleStdout,
               "ZD_LOG=Pilot=ERR,K3D=WAR,*=MSG leaves out the Pilot warning only");

    run = runProbe(executable, {"lines"}, {{"ZD_LOG", "*=ERR"}});
    expect(run.err, "error: probe error\n[Pilot]ERR9002: probe pilot error\n",
           "ZD_LOG=*=ERR keeps the errors on stderr");
    expectTrue(run.out.empty(), "and silences a channel: stdout has nothing");

    // A plain line's module: the offline run writes every line, the windowed game's console the ones it admits
    const std::string offlineModules = std::string(kModuleStatus) + kHostStatus + kSoundWarning + kSwitchLine;
    run = runProbe(executable, {"modules"}, {{"ZD_LOAD_PROFILE", "1"}});
    expect(run.err, offlineModules, "an offline run writes the status lines of every module, as it always did");
    run = runProbe(executable, {"modules"}, {});
    expect(run.err, std::string(kModuleStatus) + kHostStatus + kSoundWarning,
           "and the switch's line only when the switch is set");

    run = runProbe(executable, {"modules-windowed"}, {});
    expect(run.err, kSoundWarning, "the windowed game's console writes the warning and no status line");
    run = runProbe(executable, {"modules-windowed"}, {{"ZD_LOAD_PROFILE", "1"}});
    expect(run.err, std::string(kSoundWarning) + kSwitchLine,
           "and a diagnostic whose switch is set (a channel: the windowed game's console does not leave it out)");
    run = runProbe(executable, {"modules-windowed"}, {{"ZD_LOAD_PROFILE", "1"}, {"ZD_LOG", "K3D=MSG"}});
    expect(run.err, std::string(kModuleStatus) + kSoundWarning + kSwitchLine,
           "ZD_LOG=K3D=MSG brings back the status lines of that module only");
    run = runProbe(executable, {"modules-windowed"}, {{"ZD_LOG", "*=MSG"}});
    expect(run.err, std::string(kModuleStatus) + kHostStatus + kSoundWarning, "ZD_LOG=*=MSG brings back all of them");
    run = runProbe(executable, {"modules-windowed"}, {{"ZD_LOAD_PROFILE", "1"}, {"ZD_LOG", "Sound=ERR,Host=ERR"}});
    expect(run.err, "", "a level for a module also silences its warnings and the channels filed under it");

    run = runProbe(executable, {"lines"}, {{"ZD_LOG", "Rabbids=ERR"}});
    expectTrue(run.err == all && run.out.empty(), "ZD_LOG=Rabbids=ERR silences the Rabbids channel only");

    const std::filesystem::path logged = scratch / "d.log";
    run = runProbe(executable, {"lines"}, {{"ZD_LOG_FILE", logged.string()}});
    expectTrue(run.err == all && run.out == kSampleStdout, "ZD_LOG_FILE leaves stderr and stdout as they were");
    expect(withoutStamps(readFile(logged), &stamped), all + kSampleStdout,
           "and the file has every line, then the stdout channel");
    expectTrue(stamped, "each with its stamp");

    // The windowed game: the status line leaves stderr, the file keeps it
    run = runProbe(executable, {"windowed", (scratch / "unused").string()},
                   {{"ZD_LOG_FILE", (scratch / "e.log").string()}});
    expectTrue(run.err == without(all, "probe info\n") && run.out == kSampleStdout,
               "the windowed game's stderr has no status line");
    expect(withoutStamps(readFile(scratch / "e.log"), &stamped), all + kSampleStdout,
           "its file has all of them: ZD_LOG_FILE names the file");
    expectTrue(!std::filesystem::exists(scratch / "unused"), "and no file is made in the log folder");

    run = runProbe(executable, {"windowed", (scratch / "ZOMBI").string()}, {});
    expectTrue(run.err == without(all, "probe info\n"), "the windowed game's run with no ZD_LOG_FILE");
    std::vector<std::filesystem::path> made;
    for (const auto& entry : std::filesystem::directory_iterator(scratch / "ZOMBI")) made.push_back(entry.path());
    const std::string name = made.size() == 1 ? made[0].filename().string() : std::string();
    bool nameMatches = name.size() == std::strlen("ZOMBI-YYYYMMDD-HHMMSS.log") && name.rfind("ZOMBI-", 0) == 0 &&
                       name.compare(name.size() - 4, 4, ".log") == 0 && name[14] == '-';
    for (size_t index = 6; nameMatches && index < 21; ++index)
        nameMatches = index == 14 || std::isdigit(static_cast<unsigned char>(name[index]));
    expectTrue(nameMatches, "writes one ZOMBI-YYYYMMDD-HHMMSS.log in the folder");
    if (made.size() == 1) expect(withoutStamps(readFile(made[0]), &stamped), all + kSampleStdout, "with every line");

    run = runProbe(executable, {"windowed-isolated", (scratch / "isolated").string()}, {});
    expectTrue(run.status == 0 && !std::filesystem::exists(scratch / "isolated"),
               "a windowed run that has ZD_SAVE_DIR or ZD_CONFIG_DIR set (a check's) makes no file in the folder");

    // The folder keeps the last ten
    const std::filesystem::path crowded = scratch / "crowded";
    std::filesystem::create_directories(crowded);
    for (u32 index = 1; index <= kOldFileCount; ++index) {
        char oldName[64];
        std::snprintf(oldName, sizeof(oldName), "ZOMBI-20200101-0000%02u.log", index);
        std::ofstream(crowded / oldName) << "old\n";
    }

    std::ofstream(crowded / "notes.txt") << "not a log\n";
    run = runProbe(executable, {"windowed", crowded.string()}, {});
    u32 logs = 0;
    bool oldestGone = true, newestKept = true;
    for (const auto& entry : std::filesystem::directory_iterator(crowded)) {
        const std::string entryName = entry.path().filename().string();
        if (entryName.rfind("ZOMBI-", 0) == 0) logs++;
        if (entryName == "ZOMBI-20200101-000001.log" || entryName == "ZOMBI-20200101-000002.log" ||
            entryName == "ZOMBI-20200101-000003.log")
            oldestGone = false;
    }

    newestKept = std::filesystem::exists(crowded / "ZOMBI-20200101-000012.log") &&
                 std::filesystem::exists(crowded / "notes.txt");
    expectTrue(
        logs == Gear::kLogFilesKept && oldestGone && newestKept,
        "twelve old files and a new one: the three oldest go, ten ZOMBI-*.log stay and a file that is not one stays");

    // The fatal box writes into the file before it shows
    run = runProbe(executable, {"box"}, {{"ZD_LOG_FILE", (scratch / "f.log").string()}});
    expect(run.out, "the box opened with its text in the file\n",
           "the box's text is in the file before the box is shown");
    expectTrue(run.err.empty(), "and none is written to stderr");
    expect(withoutStamps(readFile(scratch / "f.log"), &stamped), "fatal-box: Fatal error: probe box text\n",
           "the file has the box's line");

    run = runProbe(executable, {"box"}, {{"ZD_LOG_FILE", (scratch / "g.log").string()}, {"ZD_FATAL_BOX", "print"}});
    expect(run.err, "fatal-box: Fatal error: probe box text\n", "ZD_FATAL_BOX=print writes the box's line to stderr");
    expect(withoutStamps(readFile(scratch / "g.log"), &stamped), "fatal-box: Fatal error: probe box text\n",
           "and to the file");

    // A failed assert's text reaches the file through Gear's sink list; a windowed uncaught exception's through the log's
    run = runProbe(executable, {"assert"}, {{"ZD_LOG_FILE", (scratch / "h.log").string()}});
    const std::string assertFile = withoutStamps(readFile(scratch / "h.log"), &stamped);
    expectTrue(run.status == kAbortStatus &&
                   assertFile.find("ASSERT FAILURE: value == 2(probe assert)\n") != std::string::npos,
               "a failed assert's text is in the file, then the run aborts");

    run = runProbe(executable, {"fatal"}, {{"ZD_LOG_FILE", (scratch / "i.log").string()}, {"ZD_FATAL_BOX", "print"}});
    expectTrue(run.status == kFatalExitStatus &&
                   run.err == "fatal: probe exception\nfatal-box: Fatal error: probe exception\n",
               "an uncaught exception writes its text and the box's line to stderr, then exits with status 3");
    expect(withoutStamps(readFile(scratch / "i.log"), &stamped),
           "fatal: probe exception\nfatal-box: Fatal error: probe exception\n", "and to the file");

    run = runProbe(executable, {"crash"}, {{"ZD_LOG_FILE", (scratch / "c.log").string()}});
    const std::string crashed = readFile(scratch / "c.log");
    expectTrue(run.status == -1 && run.err.rfind("fatal: crash: signal 11 (SIGSEGV)\n", 0) == 0 &&
                   run.err.find("logSinksProbe") != std::string::npos,
               "a crash writes its signal and its stack (the probe's frame in it) to stderr and ends by the signal");
    expectTrue(crashed.find("fatal: crash: signal 11 (SIGSEGV)\n") != std::string::npos &&
                   crashed.find("logSinksProbe") != std::string::npos,
               "and to the file");

    std::error_code error;
    std::filesystem::remove_all(scratch, error);

    std::printf("%s\n", failureCount ? "log sinks check: FAILED" : "log sinks check: ok");
    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
#else
// Windows has no fork(): this check runs a child process and reads what it ends with, so it is compiled out there and says so
// (a tester on Windows runs the logging checks on another OS; docs/after-finishing/windows-linux-port.md)
#include <cstdio>

namespace Host::Tools {
int logSinksCheck(const char*) {
    std::printf("FAIL the log sinks check forks child processes: it is not built on Windows\n");
    return 1;
}

int logSinksProbe(int, char**) { return 1; }
}  // namespace Host::Tools
#endif  // _WIN32
