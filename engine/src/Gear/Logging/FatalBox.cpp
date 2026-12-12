#include "Gear/Logging/FatalBox.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <unistd.h>

#include "Gear/Core/Portable.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/LogSink.h"

// FatalBox.h's writers: the box function the windowed run installs, the ZD_FATAL_BOX=print test mode and the windowed
// terminate handler.

namespace Gear {
namespace {

// What the windowed handler exits with: the offline handler's status (Log.cpp)
constexpr int kExitStatus = 3;

FatalBoxFunction boxFunction = nullptr;

// The text of the exception being handled, as a std::string
std::string describeCurrentException() {
    try {
        if (std::exception_ptr thrown = std::current_exception()) std::rethrow_exception(thrown);
        return "terminate called";
    } catch (const std::exception& ex) {
        return ex.what();
    } catch (...) {
        return "unknown exception";
    }
}

}  // namespace

void setFatalBox(FatalBoxFunction function) { boxFunction = function; }

bool fatalBoxInstalled() { return boxFunction != nullptr; }

void fatalBox(const char* title, const char* text) {
    // The text goes into the log sinks before anything is shown: the file of a windowed run (LogFile.h) keeps what the
    // box said even when the box is not answered. The console takes it only in the print mode (a box is not stderr).
    const char* mode = Gear::switchGet("ZD_FATAL_BOX");
    const bool print = mode && std::strcmp(mode, "print") == 0;
    logRecordFormat(Module::Host, Severity::Fatal, RecordKind::Verbatim, print ? Stream::Stderr : Stream::None,
                    "fatal-box: %s: %s\n", title, text);
    if (print) {
        std::fflush(stderr);
        return;
    }

    // A box blocks until the click and belongs to the main thread: from another one it could wait for a main thread that
    // is waiting for it, so the text stays on stderr
    if (boxFunction && isMainThread()) boxFunction(title, text);
}

void installWindowedFatalHandler() {
    std::set_terminate([] {
        const std::string what = describeCurrentException();
        logRecordFormat(Module::Host, Severity::Fatal, RecordKind::Verbatim, Stream::Stderr, "fatal: %s\n",
                        what.c_str());
        std::fflush(stderr);

        // A box is the main thread's: from another thread the process keeps its crash (a block here, with the main thread
        // waiting for this one, would hang instead of ending)
        if (!isMainThread()) std::abort();

        fatalBox(kFatalBoxTitle, what.c_str());
        _exit(kExitStatus);
    });
}

}  // namespace Gear
