// BenchStats: the Windows side of the benchmark's measurements (declared in App/Bench.h; docs/performance_report.md).
//
//   processStats      the process's CPU time (GetProcessTimes), its cycles (QueryProcessCycleTime), its working set and
//                     private bytes with their peak (GetProcessMemoryInfo) and its age (the creation time). The retired
//                     instructions and the energy are not available through a documented call: they are 0, which Bench.h
//                     defines as "unavailable"; compressedBytes is 0;
//   threadCpu         every live thread's CPU time (Toolhelp's thread list and GetThreadTimes) with its description's name
//                     (GetThreadDescription, Windows 10) or "thread <id>";
//   alloc counting    a no-op: macOS counts through libmalloc's logging hook, the Windows heap has none that is cheap and
//                     documented, so every count stays 0 and the call-stack lists are empty.
// Host-only: nothing here reaches the game's state or its output. Ours, not the original's. Unverified: compiled with
// mingw-w64, never run on Windows.

#include <windows.h>

#include <psapi.h>
#include <tlhelp32.h>

#include <cstdio>

#include "App/Bench.h"

namespace Host::App::Bench {

namespace {

// FILETIME and the other 100-nanosecond counts of Windows' clocks, in seconds
constexpr f64 kHundredNanosecondsToSeconds = 1e-7;

f64 fileTimeSeconds(const FILETIME& time) {
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return f64(value.QuadPart) * kHundredNanosecondsToSeconds;
}

// A thread's description (SetThreadDescription's), "" when it has none or the system is older than Windows 10 1607
std::string threadDescription(HANDLE thread) {
    using GetThreadDescriptionFunction = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    static const auto get = reinterpret_cast<GetThreadDescriptionFunction>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
    if (!get) return "";

    PWSTR wide = nullptr;
    if (FAILED(get(thread, &wide)) || !wide) return "";

    char narrow[64] = {};
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, narrow, int(sizeof(narrow)) - 1, nullptr, nullptr);
    LocalFree(wide);
    return narrow;
}

}  // namespace

ProcessStats processStats() {
    ProcessStats stats;
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        stats.userSeconds = fileTimeSeconds(user);
        stats.systemSeconds = fileTimeSeconds(kernel);

        FILETIME nowTime{};
        GetSystemTimeAsFileTime(&nowTime);
        stats.ageSeconds = fileTimeSeconds(nowTime) - fileTimeSeconds(created);
    }

    ULONG64 cycles = 0;
    if (QueryProcessCycleTime(GetCurrentProcess(), &cycles)) stats.cycles = u64(cycles);

    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                             sizeof(memory))) {
        stats.residentBytes = u64(memory.WorkingSetSize);
        stats.footprintBytes = u64(memory.PrivateUsage);
        stats.peakResidentBytes = u64(memory.PeakWorkingSetSize);
        stats.peakFootprintBytes = u64(memory.PeakPagefileUsage);
    }

    return stats;
}

std::vector<ThreadCpu> threadCpu() {
    std::vector<ThreadCpu> threads;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return threads;

    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    const DWORD process = GetCurrentProcessId();
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != process) continue;

        HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread) continue;

        FILETIME created{};
        FILETIME exited{};
        FILETIME kernel{};
        FILETIME user{};
        if (GetThreadTimes(thread, &created, &exited, &kernel, &user)) {
            ThreadCpu cpu;
            cpu.name = threadDescription(thread);
            if (cpu.name.empty()) {
                char text[32];
                std::snprintf(text, sizeof(text), "thread %lu", static_cast<unsigned long>(entry.th32ThreadID));
                cpu.name = text;
            }

            cpu.seconds = fileTimeSeconds(kernel) + fileTimeSeconds(user);
            threads.push_back(cpu);
        }

        CloseHandle(thread);
    }

    CloseHandle(snapshot);
    return threads;
}

void startAllocCounting(bool) {}

void resetAllocCounts() {}

AllocCounts allocCounts() { return {}; }

std::vector<std::string> allocSites(size_t) { return {}; }

void startLargeTracking() {}

std::vector<std::string> largeSites(size_t) { return {}; }

}  // namespace Host::App::Bench
