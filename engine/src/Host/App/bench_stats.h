#pragma once

// Process measurements for the benchmark runs (tools/perf_bench.py, docs/performance_report.md):
// CPU time, retired instructions and cycles, resident memory, per-thread CPU time and the heap's
// allocation counts. Host-only: nothing here reaches the game's state or its output.
//
// CPU time, instructions and cycles are what a loaded or throttled machine leaves comparable
// (wall-clock frame times are not), so the benchmark reports those first.

#include <string>
#include <vector>

#include "Gear/Core/Types.h"

namespace Host::App::Bench {

struct ProcessStats {
    f64 userSeconds = 0, systemSeconds = 0;   // getrusage(RUSAGE_SELF), every thread
    u64 instructions = 0, cycles = 0;         // proc_pid_rusage ri_instructions / ri_cycles (0 if unavailable)
    u64 energyNanojoules = 0;                 // ri_energy_nj: the kernel's CPU energy estimate for the process
    u64 residentBytes = 0;                    // TASK_VM_INFO resident_size
    u64 footprintBytes = 0;                   // phys_footprint: the number Activity Monitor calls Memory
    u64 peakFootprintBytes = 0;               // ri_lifetime_max_phys_footprint
    u64 peakResidentBytes = 0;                // ru_maxrss
    u64 compressedBytes = 0;                  // memory the VM compressor holds for the process
    f64 ageSeconds = 0;                       // since the process started (ri_proc_start_abstime)
};

ProcessStats processStats();

struct ThreadCpu {
    std::string name;
    f64 seconds = 0;  // user + system
};

// Every live thread's CPU time (threads that have exited are only in the process total)
std::vector<ThreadCpu> threadCpu();

// The heap's counts since the last reset, read through libmalloc's malloc_logger hook. The main
// thread's are kept apart; the hook costs a few ns an allocation, so it is on only when asked for
// (startAllocCounting). With sites on, the main thread's allocations are also grouped by call
// stack, for allocSites.
struct AllocCounts {
    u64 allocs = 0, frees = 0, reallocs = 0, bytes = 0;
    u64 mainAllocs = 0, mainFrees = 0, mainBytes = 0;
};

void startAllocCounting(bool sites);
void resetAllocCounts();
AllocCounts allocCounts();

// The `count` call stacks the main thread allocated from most since the reset, as text lines
// "<allocations> <bytes> <frame> < <frame> < ..." (symbolised as far as the executable's symbols go)
std::vector<std::string> allocSites(size_t count);

// Where the memory that stays comes from: from the call to startLargeTracking, every allocation of
// 64 KiB or more is remembered with its call stack until it is freed. largeSites gives the stacks
// holding the most bytes now, as "<live bytes> <live blocks> <frame> < <frame> ...". (The textures'
// pixels, the meshes' vertices, the sound waves; the many small blocks are not followed.)
void startLargeTracking();
std::vector<std::string> largeSites(size_t count);

}  // namespace Host::App::Bench
