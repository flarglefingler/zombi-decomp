#pragma once

#include <cstdarg>
#include <filesystem>
#include <string_view>

#include "Gear/Logging/Module.h"
#include "Gear/Types.h"

// LogSink: the list of sinks the log records go to, and the console sink that is always in it (one concept of
// Gear/Logging).
//
// Every line the layer writes (a plain line of LOG_INFO / LOG_WARN / LOG_ERROR, a coded line of logCoded, the text of a
// trace channel) is one LogRecord: its module, its severity, what kind of line it is, the stream the console writes it to
// and the exact text. The list mirrors the shape of Gear's own (Sink.h: at most 16 entries under a lock, each written in
// the order it was added: the exe's 0x580C00, 0x580750, 0x5808D0) but carries records and not formatted messages, because
// a log sink decides by module and severity what it takes. Sink.h's list is the assert and fatal-error path; the file sink
// (LogFile.h) is in both. The exe's log functions go to no sink at all (the stub 0x829D80, 0x404980's empty hook,
// docs/after-finishing/wave8-logging-parity.md 2.3): a record list is ours.
//
// The console sink is the first entry and writes `text` exactly as given to the stream of the record: stderr for the plain
// and coded lines and for most channels, stdout for the three channels of the check scripts that read stdout. It is the
// stderr every run has had, byte for byte; what a run adds is the file sink (LogFile.h).
//
// What each sink takes: a module with a level of ZD_LOG's (Module.h) takes the records at or above it, in every sink.
// A module without one takes what the sink's default says: the file takes everything, and the console takes everything in
// an offline run (the headless mode, the tools, a screenshot: where the baselines are) but, in the windowed game, not the
// plain lines of severity Msg (the status lines: `world ...: N objects`, `sectors: ...`, `sound: ...`), which the
// file keeps. Coded and channel lines are written whatever the mode: a switch or a condition of the code already asked
// for each. That is the one thing a run's kind changes (docs/after-finishing/wave8-logging-parity.md, D6).
namespace Gear {

// The stream the console sink writes a record to; None for a record that only the other sinks take (the fatal box's text)
enum class Stream : u8 { Stderr, Stdout, None };

// What kind of line a record is
enum class RecordKind : u8 {
    Plain,    // LOG_INFO / LOG_WARN / LOG_ERROR: "warning: " and "error: " prefixed lines, the status lines
    Coded,    // logCoded: "[Tag]SEV####: text"
    Channel,  // a trace channel's text (Trace.h), a diagnostic its switch turned on
    Verbatim,  // text the code writes as it is: the fatal handler's "fatal: ..." and the fatal box's lines
};

// One line to write. `text` is the bytes every sink writes, the newline included; it lives while the sinks run.
struct LogRecord {
    Module module = Module::Host;
    Severity severity = Severity::Msg;
    RecordKind kind = RecordKind::Plain;
    Stream stream = Stream::Stderr;
    std::string_view text;
};

// The array's size: Gear's list has sixteen (0x580750 refuses a seventeenth), this one has as many
constexpr u32 kLogSinkCapacity = 16;

// One sink: what a record is written with, and the first argument it gets
struct LogSink {
    void* data = nullptr;
    void (*write)(void* data, const LogRecord& record) = nullptr;
};

// Appends `sink`; false when the sixteen places are taken
bool addLogSink(const LogSink& sink);

// Removes the first entry with the same data and callback, the later ones moving up; false when none matches
bool removeLogSink(const LogSink& sink);

// How many sinks the list holds (the console sink counts)
u32 logSinkCount();

// Hands `record` to every sink in order. The first call of a run also opens the file ZD_LOG_FILE names, when it is set.
void logRecord(const LogRecord& record);

// What the first call of logRecord does, for the code that writes to Gear's sink list (Sink.h) without a record first: a
// failed assert's text must reach the file as well. Harmless to call again.
void startLogSinks();

// Formats like printf and writes the text as one record
void logRecordFormat(Module module, Severity severity, RecordKind kind, Stream stream, const char* fmt, ...)
    __attribute__((format(printf, 5, 6)));
void logRecordList(Module module, Severity severity, RecordKind kind, Stream stream, const char* fmt, va_list args);

// The gamecode library is a second copy of Gear (it links the static library with hidden symbols), so it has a list of its
// own that nobody configured. The engine hands it its `logRecord` when it loads the library (LyN/AiNative/LibraryLoading.cpp,
// the export kRabbidsLogAttach of Abi/Library.h), and from then on that copy writes no line itself and no file: every record
// goes to the engine's list, which has the run's kind, the levels and the file.
using LogForward = void (*)(const LogRecord& record);
void setLogForward(LogForward forward);

// The windowed game's start (Host/App/Main.cpp), once: the console sink stops writing the plain Msg lines, and the file
// sink opens in `logFolder` (LogFile.h: openDefaultLogFile) unless ZD_LOG_FILE names a file or the run keeps its saves
// away from the player's folders (ZD_SAVE_DIR or ZD_CONFIG_DIR set: an isolated run, as every check's is). An empty folder opens none.
void useWindowedLog(const std::filesystem::path& logFolder);

// True after useWindowedLog
bool logIsWindowed();

// Whether the console sink writes `record` now (what ZD_LOG and the run's kind say): the sinks' rule, for the checks
bool consoleAdmits(const LogRecord& record);

// The run's kind for the console sink's default, for the checks (useWindowedLog sets it; a check turns it back)
void setLogWindowed(bool windowed);

}  // namespace Gear
