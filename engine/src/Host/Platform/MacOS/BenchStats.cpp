// BenchStats: the macOS side of the benchmark's measurements (declared in App/Bench.h; docs/performance_report.md).
//
//   processStats      the process's CPU time (getrusage), instructions, cycles and energy (proc_pid_rusage), and its
//                     memory (the mach task's TASK_VM_INFO);
//   threadCpu         every live thread's CPU time and name (mach task_threads);
//   alloc counting    the heap's counts since the last reset, through libmalloc's malloc_logger hook (the one
//                     malloc_history and the Allocations instrument hang on), with the main thread's apart and,
//                     on request, the main thread's allocations grouped by call stack (allocSites);
//   large tracking    every allocation of 64 KiB or more remembered with its call stack until it is freed, to see
//                     where the memory that stays comes from (largeSites).
// The hook runs inside the allocator, so it must never allocate itself: its tables are fixed, made once, and a
// thread-local guard stops it from recursing. Keep the statements of record, trackAlloc, trackFree and hook as they
// are. Host-only: nothing here reaches the game's state or its output.
// Was: bench_stats.cpp (App/), moved to the macOS folder by wave 6a.

#include "App/Bench.h"

#include <cxxabi.h>
#include <dlfcn.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "Gear/Logging/DebugSwitches.h"

// libmalloc's logging hook (the one malloc_history and the Allocations instrument hang on)
using MallocLogger = void(uint32_t type, uintptr_t zone, uintptr_t sizeOrPointer, uintptr_t newSize, uintptr_t result,
                          uint32_t skip);
extern "C" MallocLogger* malloc_logger;

namespace Host::App::Bench {

namespace {

constexpr f64 kMicrosecondsToSeconds = 1e-6;
constexpr f64 kNanosecondsToSeconds = 1e-9;

f64 seconds(const timeval& time) { return f64(time.tv_sec) + f64(time.tv_usec) * kMicrosecondsToSeconds; }

// The type bits of libmalloc's log calls (stack_logging.h): an allocation, a deallocation, both for a realloc
constexpr uint32_t kTypeAlloc = 2;
constexpr uint32_t kTypeDealloc = 4;

std::atomic<u64> gAllocs{0};
std::atomic<u64> gFrees{0};
std::atomic<u64> gReallocs{0};
std::atomic<u64> gBytes{0};
std::atomic<u64> gMainAllocs{0};
std::atomic<u64> gMainFrees{0};
std::atomic<u64> gMainBytes{0};

// Call-stack groups of the main thread's allocations: a table of fixed size, so the hook never
// allocates (open addressing; a full table drops new stacks).
constexpr size_t kDepth = 10;
constexpr size_t kTable = 1 << 15;

// The frames of a call stack that are the hook's own, not the allocating code's: the hook, libmalloc's entry and the
// allocator's wrapper
constexpr size_t kSkippedFrames = 3;

// How many frames a walk reads: the frames kept and a few of the hook's own to skip ([I]: the three skipped and one
// to spare)
constexpr size_t kFrameCapacity = kDepth + 4;

// The walk of the frame pointers stops at a pointer that is not 8-byte aligned or more than this far up the stack
// ([I]: a bound that tells a real frame chain from garbage)
constexpr uintptr_t kFramePointerAlignmentMask = 7;
constexpr uintptr_t kFrameDistanceLimit = 1 << 20;

// A return address keeps its low 47 bits (the high bits of an arm64 pointer may carry authentication codes)
constexpr uintptr_t kReturnAddressMask = 0x7fffffffffffull;

// FNV-1a's offset basis and prime, for the hash of a call stack
constexpr u64 kHashOffsetBasis = 1469598103934665603ull;
constexpr u64 kHashPrime = 1099511628211ull;

// A table's open addressing gives up on a full table after this many probes ([I]: the tables are far from full)
constexpr size_t kSiteProbeLimit = 64;
constexpr size_t kGroupProbeLimit = 64;
constexpr size_t kLiveProbeLimit = 256;

// malloc's blocks are 16-byte aligned: the pointer's low bits do not tell blocks apart
constexpr uintptr_t kMallocAlignment = 16;

// The text of a frame without a symbol ("0x...") and of the offset after a symbol's name ("@0x...")
constexpr size_t kUnnamedFrameTextSize = 32;
constexpr size_t kOffsetTextSize = 48;

// A thread's name from pthread_getname_np
constexpr size_t kThreadNameSize = 64;

struct Site {
    u64 hash = 0;
    u64 count = 0;
    u64 bytes = 0;
    uintptr_t frames[kDepth] = {};
};

Site* gSites = nullptr;
bool gSitesOn = false;
pthread_key_t gGuard;

void record(uintptr_t size) {
    // The frames of the allocating code: walk the frame pointers (arm64 keeps them), skipping the
    // hook, libmalloc's entry and the allocator's wrapper
    uintptr_t frames[kFrameCapacity] = {};
    size_t frameCount = 0;
    void** framePointer = static_cast<void**>(__builtin_frame_address(0));
    while (framePointer && frameCount < kFrameCapacity) {
        void** nextFramePointer = static_cast<void**>(*framePointer);
        if (nextFramePointer <= framePointer ||
            (reinterpret_cast<uintptr_t>(nextFramePointer) & kFramePointerAlignmentMask))
            break;
        if (reinterpret_cast<uintptr_t>(nextFramePointer) - reinterpret_cast<uintptr_t>(framePointer) >
            kFrameDistanceLimit)
            break;
        frames[frameCount++] = reinterpret_cast<uintptr_t>(framePointer[1]) & kReturnAddressMask;
        framePointer = nextFramePointer;
    }

    if (frameCount <= kSkippedFrames) return;
    const size_t skip = kSkippedFrames;
    u64 hash = kHashOffsetBasis;
    const size_t used = std::min(frameCount - skip, kDepth);

    for (size_t i = 0; i < used; ++i) hash = (hash ^ frames[skip + i]) * kHashPrime;
    for (size_t probe = 0; probe < kSiteProbeLimit; ++probe) {
        Site& site = gSites[(hash + probe) & (kTable - 1)];
        if (site.count == 0) {
            site.hash = hash;
            for (size_t i = 0; i < used; ++i) site.frames[i] = frames[skip + i];
        } else if (site.hash != hash) {
            continue;
        }

        site.count++;
        site.bytes += size;
        return;
    }
}

// Live large blocks: pointer -> (size, call-stack group). Fixed tables, so the hook never allocates.
constexpr size_t kLargeMin = 64 * 1024;
constexpr size_t kLiveTable = 1 << 20;
constexpr size_t kGroupTable = 1 << 14;
struct Live {
    uintptr_t ptr = 0;  // 0 empty, 1 removed
    u64 size = 0;
    u32 group = 0;
};

struct Group {
    u64 hash = 0;
    u64 liveBytes = 0;
    u64 liveBlocks = 0;
    uintptr_t frames[kDepth] = {};
};

Live* gLive = nullptr;
Group* gGroups = nullptr;
bool gLargeOn = false;

u32 groupOf(const uintptr_t* frames, size_t used) {
    u64 hash = kHashOffsetBasis;
    for (size_t i = 0; i < used; ++i) hash = (hash ^ frames[i]) * kHashPrime;
    for (size_t probe = 0; probe < kGroupProbeLimit; ++probe) {
        const size_t at = (hash + probe) & (kGroupTable - 1);
        Group& group = gGroups[at];
        if (group.hash == 0) {
            group.hash = hash | 1;
            for (size_t i = 0; i < used; ++i) group.frames[i] = frames[i];
        } else if (group.hash != (hash | 1)) {
            continue;
        }

        return u32(at);
    }

    return 0;
}

size_t frameStack(uintptr_t* frames, size_t capacity) {
    size_t frameCount = 0;
    void** framePointer = static_cast<void**>(__builtin_frame_address(0));
    while (framePointer && frameCount < capacity) {
        void** nextFramePointer = static_cast<void**>(*framePointer);
        if (nextFramePointer <= framePointer ||
            (reinterpret_cast<uintptr_t>(nextFramePointer) & kFramePointerAlignmentMask))
            break;
        if (reinterpret_cast<uintptr_t>(nextFramePointer) - reinterpret_cast<uintptr_t>(framePointer) >
            kFrameDistanceLimit)
            break;
        frames[frameCount++] = reinterpret_cast<uintptr_t>(framePointer[1]) & kReturnAddressMask;
        framePointer = nextFramePointer;
    }

    return frameCount;
}

void trackAlloc(uintptr_t ptr, u64 size) {
    uintptr_t frames[kFrameCapacity] = {};
    const size_t frameCount = frameStack(frames, kFrameCapacity);
    if (frameCount <= kSkippedFrames) return;
    const u32 group = groupOf(frames + kSkippedFrames, std::min(frameCount - kSkippedFrames, kDepth));
    for (size_t probe = 0; probe < kLiveProbeLimit; ++probe) {
        Live& live = gLive[(ptr / kMallocAlignment + probe) & (kLiveTable - 1)];
        if (live.ptr <= 1) {
            live = {ptr, size, group};
            gGroups[group].liveBytes += size;
            gGroups[group].liveBlocks++;
            return;
        }
    }
}

void trackFree(uintptr_t ptr) {
    for (size_t probe = 0; probe < kLiveProbeLimit; ++probe) {
        Live& live = gLive[(ptr / kMallocAlignment + probe) & (kLiveTable - 1)];
        if (live.ptr == 0) return;
        if (live.ptr == ptr) {
            gGroups[live.group].liveBytes -= live.size;
            gGroups[live.group].liveBlocks--;
            live.ptr = 1;
            return;
        }
    }
}

// libmalloc's call: for an allocation sizeOrPointer is the size and result the new block; for a free
// sizeOrPointer is the pointer; for a realloc (both bits) sizeOrPointer is the old pointer, newSize the new size and
// result the new block
void hook(uint32_t type, uintptr_t zone, uintptr_t sizeOrPointer, uintptr_t newSize, uintptr_t result, uint32_t) {
    const bool alloc = (type & kTypeAlloc) != 0;
    const bool dealloc = (type & kTypeDealloc) != 0;
    const bool main = pthread_main_np() != 0;

    if (alloc && dealloc) {  // realloc: sizeOrPointer the old pointer, newSize the new size
        gReallocs.fetch_add(1, std::memory_order_relaxed);
        gBytes.fetch_add(newSize, std::memory_order_relaxed);
        if (main) gMainBytes.fetch_add(newSize, std::memory_order_relaxed);
    } else if (alloc) {
        gAllocs.fetch_add(1, std::memory_order_relaxed);
        gBytes.fetch_add(sizeOrPointer, std::memory_order_relaxed);
        if (main) {
            gMainAllocs.fetch_add(1, std::memory_order_relaxed);
            gMainBytes.fetch_add(sizeOrPointer, std::memory_order_relaxed);
        }
    } else if (dealloc) {
        gFrees.fetch_add(1, std::memory_order_relaxed);
        if (main) gMainFrees.fetch_add(1, std::memory_order_relaxed);
    }

    if (gLargeOn && pthread_getspecific(gGuard) == nullptr) {
        pthread_setspecific(gGuard, reinterpret_cast<void*>(1));
        if (dealloc) trackFree(sizeOrPointer);
        if (alloc && result && (alloc && dealloc ? newSize : sizeOrPointer) >= kLargeMin)
            trackAlloc(result, alloc && dealloc ? newSize : sizeOrPointer);
        pthread_setspecific(gGuard, nullptr);
    }

    if (gSitesOn && main && alloc) {
        if (pthread_getspecific(gGuard) == nullptr) {
            pthread_setspecific(gGuard, reinterpret_cast<void*>(1));
            record(dealloc ? newSize : sizeOrPointer);
            pthread_setspecific(gGuard, nullptr);
        }
    }
}

std::string symbolName(uintptr_t address) {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(address), &info) || !info.dli_sname) {
        char buffer[kUnnamedFrameTextSize];
        std::snprintf(buffer, sizeof(buffer), "0x%lx", static_cast<unsigned long>(address));
        return buffer;
    }

    int status = 0;
    char* demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
    std::string name = status == 0 && demangled ? demangled : info.dli_sname;

    std::free(demangled);

    // (the argument list only makes the line long)
    if (const size_t paren = name.find('('); paren != std::string::npos) name.resize(paren);

    // ZD_BENCH_SITE_ADDRESSES=1: the frame's offset in its image after the name, for `atos` (a function without
    // an exported name shows as the exported symbol before it)
    static const bool addresses = Gear::switchGet("ZD_BENCH_SITE_ADDRESSES") != nullptr;
    if (addresses) {
        char buffer[kOffsetTextSize];
        const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
        std::snprintf(buffer, sizeof(buffer), "@0x%lx", static_cast<unsigned long>(address - base));
        name += buffer;
    }

    return name;
}

}  // namespace

ProcessStats processStats() {
    ProcessStats stats;
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    stats.userSeconds = seconds(usage.ru_utime);
    stats.systemSeconds = seconds(usage.ru_stime);
    stats.peakResidentBytes = u64(usage.ru_maxrss);  // bytes on macOS
    rusage_info_v6 processInfo{};
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V6, reinterpret_cast<rusage_info_t*>(&processInfo)) == 0) {
        stats.instructions = processInfo.ri_instructions;
        stats.cycles = processInfo.ri_cycles;
        stats.energyNanojoules = processInfo.ri_energy_nj;
        stats.peakFootprintBytes = processInfo.ri_lifetime_max_phys_footprint;
        mach_timebase_info_data_t timebase{};
        mach_timebase_info(&timebase);
        stats.ageSeconds = f64(mach_absolute_time() - processInfo.ri_proc_start_abstime) * f64(timebase.numer) /
                           f64(timebase.denom) * kNanosecondsToSeconds;
    }

    task_vm_info_data_t vmInfo{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&vmInfo), &count) == KERN_SUCCESS) {
        stats.residentBytes = vmInfo.resident_size;
        stats.footprintBytes = vmInfo.phys_footprint;
        stats.compressedBytes = vmInfo.compressed;
    }

    return stats;
}

std::vector<ThreadCpu> threadCpu() {
    std::vector<ThreadCpu> result;
    thread_act_array_t threads = nullptr;
    mach_msg_type_number_t threadCount = 0;

    if (task_threads(mach_task_self(), &threads, &threadCount) != KERN_SUCCESS) return result;
    for (mach_msg_type_number_t i = 0; i < threadCount; ++i) {
        thread_basic_info_data_t basic{};
        mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
        if (thread_info(threads[i], THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&basic), &count) != KERN_SUCCESS)
            continue;
        ThreadCpu entry;
        entry.seconds = f64(basic.user_time.seconds) + f64(basic.user_time.microseconds) * kMicrosecondsToSeconds +
                        f64(basic.system_time.seconds) + f64(basic.system_time.microseconds) * kMicrosecondsToSeconds;
        char name[kThreadNameSize] = {};
        if (pthread_t thread = pthread_from_mach_thread_np(threads[i])) pthread_getname_np(thread, name, sizeof(name));
        entry.name = name[0] ? name : "thread " + std::to_string(i);
        if (pthread_t thread = pthread_from_mach_thread_np(threads[i]);
            thread && pthread_main_np() && pthread_equal(thread, pthread_self()))
            entry.name = "main";
        result.push_back(std::move(entry));
        mach_port_deallocate(mach_task_self(), threads[i]);
    }

    vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(threads), threadCount * sizeof(*threads));
    return result;
}

void startLargeTracking() {
    if (gLargeOn) return;
    gLive = static_cast<Live*>(calloc(kLiveTable, sizeof(Live)));
    gGroups = static_cast<Group*>(calloc(kGroupTable, sizeof(Group)));
    if (!gSites) pthread_key_create(&gGuard, nullptr);
    gLargeOn = true;
    malloc_logger = hook;
}

std::vector<std::string> largeSites(size_t count) {
    std::vector<std::string> lines;
    if (!gGroups) return lines;
    std::vector<const Group*> used;
    for (size_t i = 0; i < kGroupTable; ++i)
        if (gGroups[i].hash && gGroups[i].liveBytes) used.push_back(&gGroups[i]);
    std::sort(used.begin(), used.end(),
              [](const Group* left, const Group* right) { return left->liveBytes > right->liveBytes; });
    MallocLogger* saved = malloc_logger;
    malloc_logger = nullptr;
    for (size_t i = 0; i < used.size() && i < count; ++i) {
        std::string line = std::to_string(used[i]->liveBytes) + " " + std::to_string(used[i]->liveBlocks);
        for (size_t frame = 0; frame < kDepth && used[i]->frames[frame]; ++frame)
            line += (frame ? " < " : " ") + symbolName(used[i]->frames[frame]);
        lines.push_back(std::move(line));
    }

    malloc_logger = saved;
    return lines;
}

void startAllocCounting(bool sites) {
    if (sites && !gSites) {
        gSites = static_cast<Site*>(calloc(kTable, sizeof(Site)));
        pthread_key_create(&gGuard, nullptr);
        gSitesOn = true;
    }

    resetAllocCounts();
    malloc_logger = hook;
}

void resetAllocCounts() {
    gAllocs = gFrees = gReallocs = gBytes = 0;
    gMainAllocs = gMainFrees = gMainBytes = 0;
    if (gSites) std::memset(gSites, 0, kTable * sizeof(Site));
}

AllocCounts allocCounts() {
    AllocCounts counts;
    counts.allocs = gAllocs;
    counts.frees = gFrees;
    counts.reallocs = gReallocs;
    counts.bytes = gBytes;
    counts.mainAllocs = gMainAllocs;
    counts.mainFrees = gMainFrees;
    counts.mainBytes = gMainBytes;

    return counts;
}

std::vector<std::string> allocSites(size_t count) {
    std::vector<std::string> lines;
    if (!gSites) return lines;
    std::vector<const Site*> used;
    for (size_t i = 0; i < kTable; ++i)
        if (gSites[i].count) used.push_back(&gSites[i]);
    std::sort(used.begin(), used.end(), [](const Site* left, const Site* right) { return left->count > right->count; });

    // (the hook off while symbolising: dladdr and the demangler allocate)
    MallocLogger* saved = malloc_logger;
    malloc_logger = nullptr;
    for (size_t i = 0; i < used.size() && i < count; ++i) {
        std::string line = std::to_string(used[i]->count) + " " + std::to_string(used[i]->bytes);
        for (size_t frame = 0; frame < kDepth && used[i]->frames[frame]; ++frame)
            line += (frame ? " < " : " ") + symbolName(used[i]->frames[frame]);
        lines.push_back(std::move(line));
    }

    malloc_logger = saved;
    return lines;
}

}  // namespace Host::App::Bench
