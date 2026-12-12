#include "Gear/Logging/Log.h"

#ifndef _WIN32
#include <execinfo.h>
#endif

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include "Gear/Core/Portable.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/LogSink.h"
#include "Gear/Logging/Trace.h"

// The writers of Log.h: format (printf into a std::string), log and logCoded (a line as a record for the sinks, plain
// or coded), the handler for an exception nobody catches (installFatalHandler) and the guard that points the offline
// entry points away from the real saves and config (isolateUserFolders), and the NaN trace's report.
// Was: log.cpp, fatal.cpp.

namespace Gear {
namespace {

// printf into a std::string, from a va_list
std::string formatList(const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    const int length = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);

    std::vector<char> buffer(length > 0 ? size_t(length) + 1 : 1);
    std::vsnprintf(buffer.data(), buffer.size(), fmt, args);
    return std::string(buffer.data());
}

// A coded line as a record: the tag as spelled, the line and its newline
void writeCoded(Module module, const char* tag, Severity severity, int code, const char* fmt, va_list args) {
    const std::string line = codedLine(tag, severity, code, formatList(fmt, args).c_str()) + "\n";

    LogRecord record;
    record.module = module;
    record.severity = severity;
    record.kind = RecordKind::Coded;
    record.text = line;
    logRecord(record);
}

}  // namespace

std::string format(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::string text = formatList(fmt, args);
    va_end(args);
    return text;
}

std::string codedLine(const char* tag, Severity severity, int code, const char* text) {
    return format("[%s]%s%04d: %s", tag, severityWord(severity), code, text);
}

std::string codedLine(Module module, Severity severity, int code, const char* text) {
    return codedLine(moduleTag(module), severity, code, text);
}

void logCoded(const char* tag, Severity severity, int code, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    writeCoded(moduleOfTag(tag), tag, severity, code, fmt, args);
    va_end(args);
}

void logCoded(Module module, Severity severity, int code, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    writeCoded(module, moduleTag(module), severity, code, fmt, args);
    va_end(args);
}

namespace {

// A plain line as a record: the level's prefix, the text and the newline, under `module`
void writePlain(LogLevel level, Module module, const char* fmt, va_list args) {
    static const char* const prefixes[] = {"", "warning: ", "error: "};
    static const Severity severities[] = {Severity::Msg, Severity::Warning, Severity::Error};

    const std::string line = std::string(prefixes[static_cast<int>(level)]) + formatList(fmt, args) + "\n";

    LogRecord record;
    record.module = module;
    record.severity = severities[static_cast<int>(level)];
    record.kind = RecordKind::Plain;
    record.text = line;
    logRecord(record);
}

}  // namespace

void log(LogLevel level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    writePlain(level, Module::Host, fmt, args);
    va_end(args);
}

void log(LogLevel level, Module module, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    writePlain(level, module, fmt, args);
    va_end(args);
}

void nanTraceReport(const char* what, const float* v, int n) {
    std::string line = format("nan-trace: %s non-finite:", what);
    for (int i = 0; i < n && i < 16; i++) line += format(" %f", v[i]);

    trace(Channel::NanTrace, "%s\n", line.c_str());

#ifdef _WIN32
    for (const std::string& frame : backtraceLines(24)) trace(Channel::NanTrace, "%s\n", frame.c_str());
#else
    void* frames[24];
    const int count = backtrace(frames, 24);
    char** symbols = backtrace_symbols(frames, count);
    for (int i = 0; symbols && i < count; i++) trace(Channel::NanTrace, "%s\n", symbols[i]);
    std::free(symbols);
#endif

    if (Gear::switchGet("ZD_NAN_TRAP")) std::abort();
}

namespace {

// What the handler of installFatalHandler exits with
constexpr int kFatalExitStatus = 3;

// The folder isolateUserFolders made, removed at exit
std::string offlineFolder;

void removeOfflineFolder() {
    std::error_code error;
    if (!offlineFolder.empty()) std::filesystem::remove_all(offlineFolder, error);
}

// "fatal: <what>" to the sinks: stderr as ever, and the file of a run that has one
void writeFatal(const char* what) {
    logRecordFormat(Module::Host, Severity::Fatal, RecordKind::Verbatim, Stream::Stderr, "fatal: %s\n", what);
}

}  // namespace

void isolateUserFolders() {
    const bool save = Gear::switchGet("ZD_SAVE_DIR") != nullptr;
    const bool config = Gear::switchGet("ZD_CONFIG_DIR") != nullptr;
    if (save && config) return;

    std::error_code error;
#ifdef _WIN32
    std::string pattern = makeTempFolder("zd-offline-");
    if (pattern.empty()) return;
#else
    std::string pattern = (std::filesystem::temp_directory_path(error) / "zd-offline-XXXXXX").string();
    if (!mkdtemp(pattern.data())) return;
#endif

    offlineFolder = pattern;
    if (!save) setEnvironment("ZD_SAVE_DIR", (pattern + "/saves").c_str());
    if (!config) setEnvironment("ZD_CONFIG_DIR", (pattern + "/config").c_str());

    std::atexit(removeOfflineFolder);
    log(LogLevel::Info, "offline: %s%s unset, using %s (the real saves and config are untouched)",
        save ? "" : "ZD_SAVE_DIR ", config ? "" : "ZD_CONFIG_DIR", pattern.c_str());
}

void installFatalHandler() {
    isolateUserFolders();

    std::set_terminate([] {
        try {
            if (std::exception_ptr thrown = std::current_exception()) std::rethrow_exception(thrown);
            writeFatal("terminate called");
        } catch (const std::exception& ex) {
            writeFatal(ex.what());
        } catch (...) {
            writeFatal("unknown exception");
        }

        std::fflush(stderr);
        _exit(kFatalExitStatus);
    });
}

}  // namespace Gear
