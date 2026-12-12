#include "AssertCheck.h"
#ifndef _WIN32  // (fork has no Windows form: the stub at the end of the file)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "App/StartupError.h"
#include "Gear/Logging/Assert.h"
#include "Gear/Logging/FatalBox.h"
#include "Gear/Logging/Sink.h"
#include "Gear/Types.h"

// The assert layer's checks (docs/after-finishing/wave8-logging-parity.md, 3.1): the dispatcher and its handler rules
// (0x555240, 0x5552A0), the text (0x580DB0), the sink list (0x580750, 0x5808D0, 0x580490), what a failed assert does
// (the abort of an offline run, the box and the trap of a windowed one, each in a child process), the fatal box's print
// mode and the start-up error texts. assertCheck is the body of `zd_dump <Data dir> --check-assert`: it prints one "ok" or
// "FAIL" line per check and returns 1 when one failed. It needs no game data. Nothing here prints a path of this machine:
// the macro's file is compared, not shown.
namespace Host::Tools {
namespace {

// The status a child process ends with from its signal handler: the shell's number for SIGABRT (128 + 6) for an abort,
// 128 + 5 for a trap; the child catches the signal so that no crash report is written for the check
constexpr int kAbortStatus = 134;
constexpr int kTrapStatus = 133;

// What installFatalHandler and installWindowedFatalHandler exit with after an uncaught exception
constexpr int kFatalExitStatus = 3;

// The exe's own kind of source path (Gear's "src\*.cpp" paths) for the text check
constexpr const char* kExampleFile = "src\\container.cpp";
constexpr unsigned kExampleLine = 123;

// The cut of a message by the sink list's buffer (a 1 KiB buffer holds 1023 characters and the end)
constexpr size_t kSinkMessageLimit = 1023;

// A sink test's long message
constexpr size_t kLongMessageLength = 2000;

int failureCount = 0;

void expect(const std::string& got, const std::string& want, const char* what) {
    const bool same = got == want;
    std::string shown;
    for (char character : got) {
        if (character == '\n') {
            shown += "\\n";
        } else {
            shown += character;
        }
    }

    std::printf("%s %s: %s\n", same ? "ok  " : "FAIL", what, shown.c_str());
    if (!same) {
        std::printf("     wanted: %s\n", want.c_str());
        failureCount++;
    }
}

void expectTrue(bool condition, const char* what) {
    std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
    if (!condition) failureCount++;
}

// What `call` writes to stderr, read back through a pipe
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

    std::string text;
    char chunk[512];
    ssize_t count;
    while ((count = read(pipeEnds[0], chunk, sizeof(chunk))) > 0) text.append(chunk, size_t(count));
    close(pipeEnds[0]);
    return text;
}

// A handler that records its arguments and returns 7
struct Call {
    int count = 0;
    std::string expression, message, file;
    unsigned line = 0;
} lastCall;

int recordingHandler(const char* expression, const char* message, const char* file, unsigned line) {
    lastCall.count++;
    lastCall.expression = expression;
    lastCall.message = message;
    lastCall.file = file;
    lastCall.line = line;
    return 7;
}

int otherHandler(const char*, const char*, const char*, unsigned) { return 8; }

// A sink that appends the level and the text it is given to the string in `data`
void appendToString(void* data, u32 level, const char* text) {
    static_cast<std::string*>(data)->append(std::to_string(level) + ":" + text + ";");
}

// A child's signal handlers: the abort and the trap end it with their own status
void onAbort(int) { _exit(kAbortStatus); }
void onTrap(int) { _exit(kTrapStatus); }

// The deliberate failure of the child checks, with its line known: kFailingAssertLine is the GEAR_ASSERT's own
constexpr unsigned kFailingAssertLine = __LINE__ + 3;
void failDeliberately() {
    volatile int value = 1;
    GEAR_ASSERT(value == 2, "deliberate");
}

void throwDeliberately() { throw Gear::LoadError("deliberate exception"); }

// What a forked child writes to stderr and ends with after `body`. `windowed` gives it a box function (and
// ZD_FATAL_BOX=print, so the box is written as a line instead of shown) and the windowed terminate handler.
struct ChildResult {
    int status = -1;
    std::string stderrText;
};

ChildResult runChild(bool windowed, void (*body)()) {
    ChildResult result;
    int pipeEnds[2];
    if (pipe(pipeEnds) != 0) return result;

    std::fflush(stdout);
    std::fflush(stderr);
    const pid_t child = fork();
    if (child == 0) {
        dup2(pipeEnds[1], STDERR_FILENO);
        close(pipeEnds[0]);
        close(pipeEnds[1]);
        signal(SIGABRT, onAbort);
        signal(SIGTRAP, onTrap);
        signal(SIGILL, onTrap);  // the trap instruction of an architecture that raises it as an illegal instruction
        if (windowed) {
            setenv("ZD_FATAL_BOX", "print", 1);
            Gear::setFatalBox([](const char*, const char*) {});
            Gear::installWindowedFatalHandler();
        }

        body();
        _exit(0);  // a body that came back
    }

    close(pipeEnds[1]);
    char chunk[512];
    ssize_t count;
    while ((count = read(pipeEnds[0], chunk, sizeof(chunk))) > 0) result.stderrText.append(chunk, size_t(count));
    close(pipeEnds[0]);

    int status = 0;
    waitpid(child, &status, 0);
    result.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return result;
}

}  // namespace

int assertCheck() {
    // The text of 0x580DB0 / 0x56D780: file(line) : ASSERT FAILURE: expression(message), two newlines before and one after
    expect(Gear::assertText("bitCount != 0", "a bit count of zero", kExampleFile, kExampleLine),
           "\n\nsrc\\container.cpp(123) : ASSERT FAILURE: bitCount != 0(a bit count of zero)\n",
           "the exe's assert text");

    // The dispatcher (0x555240) and the setter (0x5552A0): a run starts with Gear's own handler (0x580DB0)
    const Gear::AssertHandler startHandler = Gear::setAssertHandler(&recordingHandler, false);
    expectTrue(startHandler == &Gear::assertHandlerSinks, "a run starts with the sink handler installed (0x580AB0)");

    lastCall = Call{};
    const int returned = Gear::assertFailed("expression", "message", "file.cpp", 9);
    expectTrue(returned == 7 && lastCall.count == 1 && lastCall.expression == "expression" &&
                   lastCall.message == "message" && lastCall.file == "file.cpp" && lastCall.line == 9,
               "the dispatcher calls the handler with the four arguments and returns its result");

    expectTrue(Gear::setAssertHandler(&otherHandler, true) == &recordingHandler &&
                   Gear::assertFailed("e", "m", "f", 1) == 7,
               "a setter that only replaces a default handler leaves another one in place");
    expectTrue(Gear::setAssertHandler(&otherHandler, false) == &recordingHandler &&
                   Gear::assertFailed("e", "m", "f", 1) == 8,
               "an unconditional setter replaces it and returns the old one");

    expectTrue(Gear::setAssertHandler(nullptr, false) == &otherHandler, "the setter takes no handler at all");
    expectTrue(Gear::setAssertHandler(&recordingHandler, true) == &Gear::assertHandlerDefault,
               "with none set the setter returns the default handler, and a start-up one replaces it");

    // The macro: the expression's text, the message, this file and the line of the call
    lastCall = Call{};
    const unsigned line = __LINE__ + 1;
    GEAR_ASSERT(1 + 1 == 3, "arithmetic");
    expectTrue(lastCall.count == 1 && lastCall.expression == "1 + 1 == 3" && lastCall.message == "arithmetic" &&
                   lastCall.file == __FILE__ && lastCall.line == line,
               "GEAR_ASSERT passes the condition's text, the message, the file and the line");

    lastCall = Call{};
    GEAR_ASSERT(1 + 1 == 2, "a true condition");
    expectTrue(lastCall.count == 0, "a condition that holds calls nothing");

    Gear::setAssertHandler(&Gear::assertHandlerSinks, false);

    // The sink list (0x580C00, 0x580750, 0x5808D0, 0x580490): the default sink first, sixteen at most, in order, 1 KiB
    expectTrue(Gear::sinkCount() == 1, "the list starts with its one default sink");
    std::string firstText, secondText, longText;
    const Gear::Sink first{&firstText, &appendToString};
    const Gear::Sink second{&secondText, &appendToString};
    const Gear::Sink third{&longText, &appendToString};
    expectTrue(Gear::addSink(first) && Gear::addSink(second) && Gear::sinkCount() == 3, "sinks are added in order");

    expect(captured([] { Gear::sinkWrite(1, "level %d, %s\n", 1, "text"); }), "level 1, text\n",
           "the default sink writes the text to stderr");
    expect(captured([] { Gear::sinkWrite(0, "not written\n"); }), "", "level 0 is not written by the default sink");
    expect(firstText, "1:level 1, text\n;0:not written\n;", "a sink gets the level and the text of every write");

    expectTrue(Gear::addSink(third), "a fourth sink");
    captured([] { Gear::sinkWrite(2, "%s", std::string(kLongMessageLength, 'x').c_str()); });
    expectTrue(longText == "2:" + std::string(kSinkMessageLimit, 'x') + ";", "a message is cut at 1 KiB");

    std::vector<std::string> extra(Gear::kSinkCapacity);
    u32 added = 0;
    while (added < extra.size() && Gear::addSink(Gear::Sink{&extra[added], &appendToString})) added++;
    expectTrue(Gear::sinkCount() == Gear::kSinkCapacity && added == Gear::kSinkCapacity - 4,
               "a seventeenth sink is refused");

    for (u32 i = 0; i < added; i++) Gear::removeSink(Gear::Sink{&extra[i], &appendToString});
    expectTrue(Gear::removeSink(third) && Gear::sinkCount() == 3, "a sink is removed by its data and callback");
    expectTrue(!Gear::removeSink(third), "a sink that is not there is not removed");

    // A failed assert's text reaches the sinks at level 0x10, as the exe's handler writes it
    firstText.clear();
    const std::string assertLine = Gear::assertText("x", "y", "f.cpp", 5);
    expect(captured([] { Gear::sinkWrite(Gear::kSinkLevelAssert, Gear::kAssertFormat, "f.cpp", 5u, "x", "y"); }),
           assertLine, "the default sink writes the assert text");
    expect(firstText, "16:" + assertLine + ";", "the assert text is at level 0x10");
    Gear::removeSink(first);
    Gear::removeSink(second);
    expectTrue(Gear::sinkCount() == 1, "the list is back to its default sink");

    // What a failed assert does after its text. An offline run (no box function): the text on stderr, then abort()
    const std::string failure = Gear::assertText("value == 2", "deliberate", __FILE__, kFailingAssertLine);
    const ChildResult offline = runChild(false, &failDeliberately);
    expectTrue(offline.status == kAbortStatus, "an offline run's failed assert aborts");
    expectTrue(offline.stderrText == failure,
               "its text on stderr is the exe's, with the file, the line and the expression");

    // A windowed run (a box function set; ZD_FATAL_BOX=print writes the box as a line): the text, the box, then the trap
    const ChildResult windowed = runChild(true, &failDeliberately);
    expectTrue(windowed.status == kTrapStatus, "a windowed run's failed assert traps");
    const std::string boxLine = "fatal-box: Fatal error: " + failure.substr(2, failure.size() - 3) + "\n";
    expectTrue(windowed.stderrText == failure + boxLine, "it writes the text, then shows the failure in a box");

    // An uncaught exception in a windowed run: its text, the box, exit status 3 (an offline run's handler has no box)
    const ChildResult uncaught = runChild(true, &throwDeliberately);
    expectTrue(uncaught.status == kFatalExitStatus, "a windowed run's uncaught exception ends with status 3");
    expect(uncaught.stderrText, "fatal: deliberate exception\nfatal-box: Fatal error: deliberate exception\n",
           "it writes the text, then shows it in a box");
    const ChildResult offlineUncaught = runChild(false, &throwDeliberately);
    expectTrue(offlineUncaught.status == kFatalExitStatus, "an offline run's uncaught exception ends with status 3");
    expect(offlineUncaught.stderrText, "fatal: deliberate exception\n",
           "and shows no box (installFatalHandler's text)");

    // The fatal box's print mode, and no box where none is installed
    setenv("ZD_FATAL_BOX", "print", 1);
    expect(captured([] { Gear::fatalBox("Startup error", "There is no BigFile to load."); }),
           "fatal-box: Startup error: There is no BigFile to load.\n", "ZD_FATAL_BOX=print writes the box as a line");
    unsetenv("ZD_FATAL_BOX");
    expect(captured([] { Gear::fatalBox("Startup error", "text"); }), "",
           "with no box function and no print mode nothing is shown");
    expectTrue(!Gear::fatalBoxInstalled(), "an offline run has no box function");

    // The start-up error texts (0x45BED0, 0x45BCB6) and the language table (0xD30020)
    expect(Host::App::audioDeviceSentence(0),
           "This game requires a functioning audio device. Please check your audio hardware then restart the "
           "application.",
           "the no-device sentence in language 0");
    expectTrue(std::strncmp(Host::App::audioDeviceSentence(2), "Ce jeu", 6) == 0 &&
                   std::strncmp(Host::App::audioDeviceSentence(5), "Dieses Spiel", 12) == 0 &&
                   std::strncmp(Host::App::audioDeviceSentence(26), "\xD0\x94\xD0\xBB\xD1\x8F", 6) == 0,
               "slots 2, 5 and 26 hold the French, German and Russian sentences");
    expectTrue(std::string(Host::App::audioDeviceSentence(1)) == Host::App::audioDeviceSentence(0) &&
                   std::string(Host::App::audioDeviceSentence(27)) == Host::App::audioDeviceSentence(0) &&
                   std::string(Host::App::audioDeviceSentence(-1)) == Host::App::audioDeviceSentence(0),
               "a slot with no translation, and an index past the table, give the English one");
    expect(Host::App::audioErrorText(6017, 0), Host::App::audioDeviceSentence(0), "[Sound]ERR6017 shows the sentence");
    expect(Host::App::audioErrorText(6000, 0),
           "[Sound]ERR6000: XAudio2 Init() has failed. Check your DirectX version !\n",
           "the other codes show SLib's line: 6000");
    expect(Host::App::audioErrorText(6001, 0), "[Sound]ERR6001: XAudio2 failed to create mastering voice !\n", "6001");
    expect(Host::App::audioErrorText(6002, 0), "[Sound]ERR6002: XAudio2 failed to get device details !\n", "6002");

    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
#else
// Windows has no fork(): this check runs a child process and reads what it ends with, so it is compiled out there and says so
// (a tester on Windows runs the logging checks on another OS; docs/after-finishing/windows-linux-port.md)
#include <cstdio>

namespace Host::Tools {
int assertCheck() {
    std::printf("FAIL the assert check forks child processes: it is not built on Windows\n");
    return 1;
}
}  // namespace Host::Tools
#endif  // _WIN32
