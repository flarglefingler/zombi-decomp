#pragma once

#include <filesystem>

#include "Gear/Types.h"

// LogFile: the file sink of the log layer, ours (one concept of Gear/Logging). The original has no log file
// (docs/after-finishing/wave8-logging-parity.md, 2.1: no CreateFileA caller opens one); this is the macOS counterpart of
// the place a developer looks, ~/Library/Logs/ZOMBI, which Console.app shows.
//
// What it writes: every record the sink list hands it that its module's level admits (LogSink.h; the file's default is
// every severity), and the text the exe's sink list receives (Sink.h: a failed assert's text), each line preceded by
// `HH:MM:SS.mmm ` (local time). The text is the one the console writes, nothing added; a line that arrives in pieces
// (a channel whose format has no newline) is prefixed once, at its start. The file is flushed after every write, so a
// crash leaves what was logged.
//
// Where: a windowed run opens ZOMBI-YYYYMMDD-HHMMSS.log in the platform's log folder (Host::Platform::logDir) and keeps the
// last ten; ZD_LOG_FILE=<path> names the file of any run, written as given (an offline run with it set is the only
// offline run with a file). The headless mode, the tools, --screenshot and --front-end-play never open one otherwise:
// a run of ours once overwrote the player's real save, and a log file written by a check would be the same mistake
// (Gear/Logging/Log.h, isolateUserFolders).
namespace Gear {

// The runs of the windowed game whose files are kept: the folder holds this many ZOMBI-*.log after a new one opens
constexpr u32 kLogFilesKept = 10;

// Opens `path` (truncating it) as the file sink and puts the sink into the log sink list and Gear's sink list. False
// when the file can't be made (the run goes on without one). An open file is closed first.
bool openLogFile(const std::filesystem::path& path);

// Opens a new ZOMBI-YYYYMMDD-HHMMSS.log in `folder` (made when missing), after deleting the oldest ZOMBI-*.log so that
// kLogFilesKept remain. False when none could be made.
bool openDefaultLogFile(const std::filesystem::path& folder);

// Closes the file and takes the sink out of both lists
void closeLogFile();

// The open file's path, empty when there is none
std::filesystem::path logFilePath();

// The open file's descriptor, -1 when there is none (for CrashLog's signal handler, which cannot take the file's lock)
int logFileDescriptor();

}  // namespace Gear
