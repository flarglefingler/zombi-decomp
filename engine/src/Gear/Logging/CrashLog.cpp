#include "Gear/Logging/CrashLog.h"

#include <csignal>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <cstdio>
#else
#include <execinfo.h>
#include <unistd.h>
#endif

#include "Gear/Logging/LogFile.h"

namespace Gear {

namespace {

#ifdef _WIN32
// Keep Windows and Wine's normal crash reporting after recording the fault.
LONG WINAPI onException(EXCEPTION_POINTERS* info) {
    char line[192];
    const auto* record = info->ExceptionRecord;
    const int count = std::snprintf(line, sizeof(line), "fatal: exception 0x%08lx at %p\n",
                                    record->ExceptionCode, record->ExceptionAddress);
    if (count > 0 && count < int(sizeof(line))) {
        const int fd = logFileDescriptor();
        if (fd >= 0) _write(fd, line, unsigned(count));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE};
constexpr int kFramesMost = 64;

const char* signalName(int signal) {
    switch (signal) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGBUS:
            return "SIGBUS";
        case SIGILL:
            return "SIGILL";
        case SIGFPE:
            return "SIGFPE";
        default:
            return "?";
    }
}

// (in a signal handler: write(2) only, no allocation)
void writeText(int descriptor, const char* text) {
    if (descriptor < 0) return;
    size_t left = std::strlen(text);
    while (left > 0) {
        const ssize_t written = write(descriptor, text, left);
        if (written <= 0) return;
        text += written;
        left -= size_t(written);
    }
}

void writeNumber(int descriptor, int number) {
    char digits[12];
    int at = int(sizeof digits) - 1;
    digits[at] = '\0';
    do {
        digits[--at] = char('0' + number % 10);
        number /= 10;
    } while (number > 0 && at > 0);
    writeText(descriptor, digits + at);
}

void onCrash(int signal) {
    void* frames[kFramesMost];
    const int count = backtrace(frames, kFramesMost);
    for (const int descriptor : {STDERR_FILENO, logFileDescriptor()}) {
        writeText(descriptor, "fatal: crash: signal ");
        writeNumber(descriptor, signal);
        writeText(descriptor, " (");
        writeText(descriptor, signalName(signal));
        writeText(descriptor, ")\n");
        if (descriptor >= 0) backtrace_symbols_fd(frames, count, descriptor);
    }

    // The signal's own end (its handler back to the default, raised again)
    std::signal(signal, SIG_DFL);
    raise(signal);
}

#endif
}  // namespace

void installCrashLog() {
    static bool installed = false;
    if (installed) return;
    installed = true;

#ifdef _WIN32
    SetUnhandledExceptionFilter(onException);
#else
    struct sigaction action{};
    action.sa_handler = onCrash;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESETHAND;
    for (const int signal : kSignals) sigaction(signal, &action, nullptr);
#endif
}

}  // namespace Gear
