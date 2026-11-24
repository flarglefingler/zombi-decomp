#include "Gear/Logging/LogSink.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/LogFile.h"

// LogSink.h's list: sixteen entries under a lock that one thread can take twice (a sink that logs a line of its own does
// not wait for itself), the console sink as the first, and the run's kind.

namespace Gear {
namespace {

std::atomic<bool> windowedRun{false};
std::atomic<LogForward> logForward{nullptr};

// The console sink: the text as it is, to the record's stream. stderr is not buffered, so nothing is flushed here (the
// exe's default sinks flush after each message, Sink.cpp); a stdout channel keeps stdout's own buffering.
void writeConsole(void*, const LogRecord& record) {
    if (record.stream == Stream::None || !consoleAdmits(record)) return;

    std::FILE* stream = record.stream == Stream::Stdout ? stdout : stderr;
    std::fwrite(record.text.data(), 1, record.text.size(), stream);
}

struct LogSinkList {
    std::recursive_mutex lock;
    LogSink entries[kLogSinkCapacity];
    u32 count = 0;

    LogSinkList() { entries[count++] = LogSink{nullptr, &writeConsole}; }
};

// Made on first use and never destroyed: a trace written by a static's destructor (the MPR statistics, the object lists'
// tally) comes after this unit's statics are gone otherwise
LogSinkList& sinks() {
    static LogSinkList* const list = new LogSinkList;
    return *list;
}

// The run's file of ZD_LOG_FILE, opened once, by the first line written (any run: the headless mode, a tool, the window).
// The flag is set first: the opening adds a sink to the list.
void startOnce() {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return;

    const char* path = switchGet("ZD_LOG_FILE");
    if (path && *path) openLogFile(path);
}

}  // namespace

bool consoleAdmits(const LogRecord& record) {
    // A level of ZD_LOG's for the module decides alone
    if (const std::optional<Severity> level = explicitLevel(record.module)) return record.severity >= *level;

    // Otherwise everything, but the windowed game's status lines (the plain lines at the lowest severity)
    if (windowedRun.load() && record.kind == RecordKind::Plain && record.severity == Severity::Msg) return false;

    return true;
}

bool addLogSink(const LogSink& sink) {
    LogSinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    if (list.count == kLogSinkCapacity) return false;

    list.entries[list.count++] = sink;
    return true;
}

bool removeLogSink(const LogSink& sink) {
    LogSinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    for (u32 i = 0; i < list.count; ++i) {
        if (list.entries[i].data != sink.data || list.entries[i].write != sink.write) continue;

        for (u32 later = i + 1; later < list.count; ++later) list.entries[later - 1] = list.entries[later];
        list.count--;
        return true;
    }

    return false;
}

u32 logSinkCount() {
    LogSinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    return list.count;
}

void setLogForward(LogForward forward) { logForward.store(forward); }

void startLogSinks() {
    if (!logForward.load()) startOnce();
}

void logRecord(const LogRecord& record) {
    // The gamecode library's copy hands its lines to the engine's list (the file is the engine's)
    if (const LogForward forward = logForward.load()) {
        forward(record);
        return;
    }

    startOnce();

    LogSinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    for (u32 i = 0; i < list.count; ++i) list.entries[i].write(list.entries[i].data, record);
}

void logRecordList(Module module, Severity severity, RecordKind kind, Stream stream, const char* fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    const int length = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);

    std::vector<char> text(length > 0 ? size_t(length) + 1 : 1);
    std::vsnprintf(text.data(), text.size(), fmt, args);

    LogRecord record;
    record.module = module;
    record.severity = severity;
    record.kind = kind;
    record.stream = stream;
    record.text = std::string_view(text.data(), length > 0 ? size_t(length) : 0);
    logRecord(record);
}

void logRecordFormat(Module module, Severity severity, RecordKind kind, Stream stream, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    logRecordList(module, severity, kind, stream, fmt, args);
    va_end(args);
}

void setLogWindowed(bool windowed) { windowedRun.store(windowed); }

bool logIsWindowed() { return windowedRun.load(); }

void useWindowedLog(const std::filesystem::path& logFolder) {
    setLogWindowed(true);

    // The switch's file first (the first line's opening, made now), else the platform's folder, unless the run keeps its
    // saves or its config out of the player's folders: an isolated run is a check's, and writes none of the player's files
    startOnce();

    const bool isolated = switchGet("ZD_SAVE_DIR") != nullptr || switchGet("ZD_CONFIG_DIR") != nullptr;
    if (logFilePath().empty() && !logFolder.empty() && !isolated) openDefaultLogFile(logFolder);
}

}  // namespace Gear
