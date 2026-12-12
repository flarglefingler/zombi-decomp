#include "Gear/Logging/LogFile.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

#include "Gear/Core/Portable.h"
#include "Gear/Logging/LogSink.h"
#include "Gear/Logging/Module.h"
#include "Gear/Logging/Sink.h"

// LogFile.h's sink: the open file with its line state, the two entries it puts in the lists (a record sink and a Sink.h
// text sink), the timestamp, and the default file's name and the folder's rotation.

namespace Gear {
namespace {

// The prefix of every line: "HH:MM:SS.mmm "
constexpr size_t kStampCapacity = 16;

// The default file's name: ZOMBI-YYYYMMDD-HHMMSS.log
constexpr const char* kFilePrefix = "ZOMBI-";
constexpr const char* kFileSuffix = ".log";

struct FileState {
    std::mutex lock;
    std::FILE* file = nullptr;
    bool atLineStart = true;
    std::filesystem::path path;
};

std::atomic<int> g_descriptor{-1};  // the open file's (logFileDescriptor)

// Never destroyed: a line can be logged while the process exits (a statics' destructor), after this unit's statics are gone
FileState& state() {
    static FileState* const instance = new FileState;
    return *instance;
}

// "HH:MM:SS.mmm " of now, in local time
void writeStamp(std::FILE* file) {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    const int milliseconds =
        int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);

    std::tm local{};
    localTimeOf(seconds, local);

    char stamp[kStampCapacity];
    std::snprintf(stamp, sizeof(stamp), "%02d:%02d:%02d.%03d ", local.tm_hour, local.tm_min, local.tm_sec,
                  milliseconds);
    std::fputs(stamp, file);
}

// Appends `text`, a stamp at the start of every line
void appendText(std::string_view text) {
    FileState& file = state();
    std::lock_guard<std::mutex> guard(file.lock);
    if (!file.file) return;

    size_t start = 0;
    while (start < text.size()) {
        if (file.atLineStart) writeStamp(file.file);

        const size_t newline = text.find('\n', start);
        const size_t end = newline == std::string_view::npos ? text.size() : newline + 1;
        std::fwrite(text.data() + start, 1, end - start, file.file);
        file.atLineStart = newline != std::string_view::npos;
        start = end;
    }

    std::fflush(file.file);
}

// The record sink: the file takes every record its module's level admits (everything when ZD_LOG has no entry)
void writeRecord(void*, const LogRecord& record) {
    const std::optional<Severity> level = explicitLevel(record.module);
    if (level && record.severity < *level) return;

    appendText(record.text);
}

// The Sink.h entry: the text of a failed assert (level 0x10). Like the exe's own callbacks, level 0 writes nothing.
void writeText(void*, u32 level, const char* text) {
    if (level == 0 || !text) return;

    appendText(text);
}

const LogSink kRecordSink{nullptr, &writeRecord};
const Sink kTextSink{nullptr, &writeText};

// The names in `folder` that are ZOMBI-*.log, oldest first (the stamp sorts as time does)
std::vector<std::filesystem::path> keptFiles(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        const std::string name = entry.path().filename().string();
        const bool isLog =
            name.size() > std::char_traits<char>::length(kFilePrefix) + std::char_traits<char>::length(kFileSuffix) &&
            name.rfind(kFilePrefix, 0) == 0 &&
            name.compare(name.size() - std::char_traits<char>::length(kFileSuffix), std::string::npos, kFileSuffix) ==
                0;
        if (isLog && entry.is_regular_file(error)) files.push_back(entry.path());
    }

    std::sort(files.begin(), files.end());
    return files;
}

}  // namespace

bool openLogFile(const std::filesystem::path& path) {
    closeLogFile();

    std::FILE* opened = std::fopen(path.string().c_str(), "w");
    if (!opened) return false;

    {
        FileState& file = state();
        std::lock_guard<std::mutex> guard(file.lock);
        file.file = opened;
        file.atLineStart = true;
        file.path = path;
    }
    g_descriptor = fileno(opened);

    addLogSink(kRecordSink);
    addSink(kTextSink);
    return true;
}

bool openDefaultLogFile(const std::filesystem::path& folder) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);

    // The oldest go, so that this run's file is the tenth
    std::vector<std::filesystem::path> files = keptFiles(folder);
    while (files.size() >= kLogFilesKept) {
        std::filesystem::remove(files.front(), error);
        files.erase(files.begin());
    }

    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localTimeOf(now, local);

    char name[64];
    std::snprintf(name, sizeof(name), "%s%04d%02d%02d-%02d%02d%02d%s", kFilePrefix, local.tm_year + 1900,
                  local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec, kFileSuffix);
    return openLogFile(folder / name);
}

void closeLogFile() {
    FileState& file = state();
    {
        std::lock_guard<std::mutex> guard(file.lock);
        if (!file.file) return;
    }

    removeLogSink(kRecordSink);
    removeSink(kTextSink);

    std::lock_guard<std::mutex> guard(file.lock);
    g_descriptor = -1;
    std::fclose(file.file);
    file.file = nullptr;
    file.path.clear();
}

int logFileDescriptor() { return g_descriptor; }

std::filesystem::path logFilePath() {
    FileState& file = state();
    std::lock_guard<std::mutex> guard(file.lock);
    return file.path;
}

}  // namespace Gear
