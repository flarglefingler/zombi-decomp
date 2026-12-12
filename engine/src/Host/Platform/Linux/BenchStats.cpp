// BenchStats: the Linux side of the benchmark's measurements (declared in App/Bench.h; docs/performance_report.md).
//
//   processStats      the process's CPU time (getrusage), its resident memory (/proc/self/statm) and its peak (ru_maxrss),
//                     its age (/proc/self/stat's start time against the boot clock). The retired instructions, the cycles
//                     and the energy are not available to an unprivileged process without perf_event_open: they are 0, which
//                     Bench.h defines as "unavailable"; footprintBytes is the resident size (Linux has no counterpart of
//                     macOS's physical footprint) and compressedBytes 0;
//   threadCpu         every live thread's CPU time and name (/proc/self/task/<tid>/stat and comm);
//   alloc counting    a no-op: macOS counts through libmalloc's logging hook, glibc has no such hook, so every count stays
//                     0 and the call-stack lists are empty (the benchmark's allocation lines read "0").
// Host-only: nothing here reaches the game's state or its output. Ours, not the original's. Unverified: written for
// glibc and the usual /proc, cross-compiled with clang against a Debian sysroot, never run.

#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "App/Bench.h"

namespace Host::App::Bench {

namespace {

constexpr f64 kMicrosecondsToSeconds = 1e-6;
constexpr f64 kKibibyte = 1024.0;

f64 seconds(const timeval& time) { return f64(time.tv_sec) + f64(time.tv_usec) * kMicrosecondsToSeconds; }

// The fields of a /proc/<...>/stat line after the command name (which is in parentheses and may hold spaces and
// parentheses: the last ')' ends it). Field numbers are proc(5)'s, counted from 1 (pid, comm, state, ...).
std::vector<std::string> statFieldsAfterName(const std::string& text) {
    const size_t close = text.rfind(')');
    std::vector<std::string> fields;
    if (close == std::string::npos) return fields;

    std::istringstream rest(text.substr(close + 1));
    std::string field;
    while (rest >> field) fields.push_back(field);

    return fields;  // fields[0] is proc(5)'s field 3 (the state)
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::ostringstream text;
    text << file.rdbuf();

    return text.str();
}

}  // namespace

ProcessStats processStats() {
    ProcessStats stats;
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        stats.userSeconds = seconds(usage.ru_utime);
        stats.systemSeconds = seconds(usage.ru_stime);
        stats.peakResidentBytes = u64(usage.ru_maxrss) * u64(kKibibyte);  // (KiB on Linux, bytes on macOS)
    }

    // /proc/self/statm: size resident shared text lib data dt, in pages
    std::ifstream statm("/proc/self/statm");
    u64 sizePages = 0;
    u64 residentPages = 0;
    if (statm >> sizePages >> residentPages) {
        const u64 pageBytes = u64(sysconf(_SC_PAGESIZE));
        stats.residentBytes = residentPages * pageBytes;
        stats.footprintBytes = stats.residentBytes;
    }

    // Age: the boot-relative start time (field 22, in clock ticks) against now on the boot clock
    const std::vector<std::string> fields = statFieldsAfterName(readFile("/proc/self/stat"));
    timespec now{};
    if (fields.size() > 19 && clock_gettime(CLOCK_BOOTTIME, &now) == 0) {
        const f64 ticksPerSecond = f64(sysconf(_SC_CLK_TCK));
        const f64 started = std::strtod(fields[19].c_str(), nullptr) / ticksPerSecond;  // proc(5) field 22
        stats.ageSeconds = f64(now.tv_sec) + f64(now.tv_nsec) * 1e-9 - started;
    }

    return stats;
}

std::vector<ThreadCpu> threadCpu() {
    std::vector<ThreadCpu> threads;
    const f64 ticksPerSecond = f64(sysconf(_SC_CLK_TCK));
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/proc/self/task", error)) {
        const std::vector<std::string> fields = statFieldsAfterName(readFile(entry.path() / "stat"));
        if (fields.size() < 13) continue;

        // proc(5) fields 14 and 15: utime and stime in clock ticks
        ThreadCpu thread;
        thread.seconds =
            (std::strtod(fields[11].c_str(), nullptr) + std::strtod(fields[12].c_str(), nullptr)) / ticksPerSecond;
        thread.name = readFile(entry.path() / "comm");
        while (!thread.name.empty() && (thread.name.back() == '\n' || thread.name.back() == '\r'))
            thread.name.pop_back();
        threads.push_back(thread);
    }

    return threads;
}

void startAllocCounting(bool) {}

void resetAllocCounts() {}

AllocCounts allocCounts() { return {}; }

std::vector<std::string> allocSites(size_t) { return {}; }

void startLargeTracking() {}

std::vector<std::string> largeSites(size_t) { return {}; }

}  // namespace Host::App::Bench
