#include "App/bench_stats.h"

#include <cxxabi.h>
#include <dlfcn.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <mach/mach.h>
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
using MallocLogger = void(uint32_t type, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3, uintptr_t result,
                          uint32_t skip);
extern "C" MallocLogger* malloc_logger;

namespace Host::App::Bench {

namespace {

f64 seconds(const timeval& t) { return f64(t.tv_sec) + f64(t.tv_usec) * 1e-6; }

constexpr uint32_t kTypeAlloc = 2, kTypeDealloc = 4;

std::atomic<u64> gAllocs{0}, gFrees{0}, gReallocs{0}, gBytes{0};
std::atomic<u64> gMainAllocs{0}, gMainFrees{0}, gMainBytes{0};

// Call-stack groups of the main thread's allocations: a table of fixed size, so the hook never
// allocates (open addressing; a full table drops new stacks).
constexpr size_t kDepth = 10, kTable = 1 << 15;
struct Site {
    u64 hash = 0;
    u64 count = 0, bytes = 0;
    uintptr_t frames[kDepth] = {};
};

Site* gSites = nullptr;
bool gSitesOn = false;
pthread_key_t gGuard;

void record(uintptr_t size) {
    // The frames of the allocating code: walk the frame pointers (arm64 keeps them), skipping the
    // hook, libmalloc's entry and the allocator's wrapper
    uintptr_t frames[kDepth + 4] = {};
    size_t n = 0;
    void** fp = static_cast<void**>(__builtin_frame_address(0));
    while (fp && n < kDepth + 4) {
        void** next = static_cast<void**>(*fp);
        if (next <= fp || (reinterpret_cast<uintptr_t>(next) & 7)) break;
        if (reinterpret_cast<uintptr_t>(next) - reinterpret_cast<uintptr_t>(fp) > (1 << 20)) break;
        frames[n++] = reinterpret_cast<uintptr_t>(fp[1]) & 0x7fffffffffffull;
        fp = next;
    }

    if (n <= 3) return;
    const size_t skip = 3;
    u64 h = 1469598103934665603ull;
    const size_t used = std::min(n - skip, kDepth);

    for (size_t i = 0; i < used; ++i) h = (h ^ frames[skip + i]) * 1099511628211ull;
    for (size_t probe = 0; probe < 64; ++probe) {
        Site& s = gSites[(h + probe) & (kTable - 1)];
        if (s.count == 0) {
            s.hash = h;
            for (size_t i = 0; i < used; ++i) s.frames[i] = frames[skip + i];
        } else if (s.hash != h) {
            continue;
        }

        s.count++;
        s.bytes += size;
        return;
    }
}

// Live large blocks: pointer -> (size, call-stack group). Fixed tables, so the hook never allocates.
constexpr size_t kLargeMin = 64 * 1024, kLiveTable = 1 << 20, kGroupTable = 1 << 14;
struct Live {
    uintptr_t ptr = 0;  // 0 empty, 1 removed
    u64 size = 0;
    u32 group = 0;
};

struct Group {
    u64 hash = 0;
    u64 liveBytes = 0, liveBlocks = 0;
    uintptr_t frames[kDepth] = {};
};

Live* gLive = nullptr;
Group* gGroups = nullptr;
bool gLargeOn = false;

u32 groupOf(const uintptr_t* frames, size_t used) {
    u64 h = 1469598103934665603ull;
    for (size_t i = 0; i < used; ++i) h = (h ^ frames[i]) * 1099511628211ull;
    for (size_t probe = 0; probe < 64; ++probe) {
        const size_t at = (h + probe) & (kGroupTable - 1);
        Group& g = gGroups[at];
        if (g.hash == 0) {
            g.hash = h | 1;
            for (size_t i = 0; i < used; ++i) g.frames[i] = frames[i];
        } else if (g.hash != (h | 1)) {
            continue;
        }

        return u32(at);
    }

    return 0;
}

size_t frameStack(uintptr_t* frames, size_t capacity) {
    size_t n = 0;
    void** fp = static_cast<void**>(__builtin_frame_address(0));
    while (fp && n < capacity) {
        void** next = static_cast<void**>(*fp);
        if (next <= fp || (reinterpret_cast<uintptr_t>(next) & 7)) break;
        if (reinterpret_cast<uintptr_t>(next) - reinterpret_cast<uintptr_t>(fp) > (1 << 20)) break;
        frames[n++] = reinterpret_cast<uintptr_t>(fp[1]) & 0x7fffffffffffull;
        fp = next;
    }

    return n;
}

void trackAlloc(uintptr_t ptr, u64 size) {
    uintptr_t frames[kDepth + 4] = {};
    const size_t n = frameStack(frames, kDepth + 4);
    if (n <= 3) return;
    const u32 group = groupOf(frames + 3, std::min(n - 3, kDepth));
    for (size_t probe = 0; probe < 256; ++probe) {
        Live& l = gLive[(ptr / 16 + probe) & (kLiveTable - 1)];
        if (l.ptr <= 1) {
            l = {ptr, size, group};
            gGroups[group].liveBytes += size;
            gGroups[group].liveBlocks++;
            return;
        }
    }
}

void trackFree(uintptr_t ptr) {
    for (size_t probe = 0; probe < 256; ++probe) {
        Live& l = gLive[(ptr / 16 + probe) & (kLiveTable - 1)];
        if (l.ptr == 0) return;
        if (l.ptr == ptr) {
            gGroups[l.group].liveBytes -= l.size;
            gGroups[l.group].liveBlocks--;
            l.ptr = 1;
            return;
        }
    }
}

void hook(uint32_t type, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3, uintptr_t result, uint32_t) {
    const bool alloc = (type & kTypeAlloc) != 0, dealloc = (type & kTypeDealloc) != 0;
    const bool main = pthread_main_np() != 0;
    if (alloc && dealloc) {  // realloc: arg2 the old pointer, arg3 the new size
        gReallocs.fetch_add(1, std::memory_order_relaxed);
        gBytes.fetch_add(arg3, std::memory_order_relaxed);
        if (main) gMainBytes.fetch_add(arg3, std::memory_order_relaxed);
    } else if (alloc) {
        gAllocs.fetch_add(1, std::memory_order_relaxed);
        gBytes.fetch_add(arg2, std::memory_order_relaxed);
        if (main) {
            gMainAllocs.fetch_add(1, std::memory_order_relaxed);
            gMainBytes.fetch_add(arg2, std::memory_order_relaxed);
        }
    } else if (dealloc) {
        gFrees.fetch_add(1, std::memory_order_relaxed);
        if (main) gMainFrees.fetch_add(1, std::memory_order_relaxed);
    }

    if (gLargeOn && pthread_getspecific(gGuard) == nullptr) {
        pthread_setspecific(gGuard, reinterpret_cast<void*>(1));
        if (dealloc) trackFree(arg2);
        if (alloc && result && (alloc && dealloc ? arg3 : arg2) >= kLargeMin)
            trackAlloc(result, alloc && dealloc ? arg3 : arg2);
        pthread_setspecific(gGuard, nullptr);
    }

    if (gSitesOn && main && alloc) {
        if (pthread_getspecific(gGuard) == nullptr) {
            pthread_setspecific(gGuard, reinterpret_cast<void*>(1));
            record(dealloc ? arg3 : arg2);
            pthread_setspecific(gGuard, nullptr);
        }
    }
}

std::string symbolName(uintptr_t address) {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(address), &info) || !info.dli_sname) {
        char buffer[32];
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
        char buffer[48];
        const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
        std::snprintf(buffer, sizeof(buffer), "@0x%lx", static_cast<unsigned long>(address - base));
        name += buffer;
    }

    return name;
}

}  // namespace

ProcessStats processStats() {
    ProcessStats s;
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    s.userSeconds = seconds(usage.ru_utime);
    s.systemSeconds = seconds(usage.ru_stime);
    s.peakResidentBytes = u64(usage.ru_maxrss);  // bytes on macOS
    rusage_info_v6 info{};
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V6, reinterpret_cast<rusage_info_t*>(&info)) == 0) {
        s.instructions = info.ri_instructions;
        s.cycles = info.ri_cycles;
        s.energyNanojoules = info.ri_energy_nj;
        s.peakFootprintBytes = info.ri_lifetime_max_phys_footprint;
        mach_timebase_info_data_t timebase{};
        mach_timebase_info(&timebase);
        s.ageSeconds =
            f64(mach_absolute_time() - info.ri_proc_start_abstime) * f64(timebase.numer) / f64(timebase.denom) * 1e-9;
    }

    task_vm_info_data_t vm{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&vm), &count) == KERN_SUCCESS) {
        s.residentBytes = vm.resident_size;
        s.footprintBytes = vm.phys_footprint;
        s.compressedBytes = vm.compressed;
    }

    return s;
}

std::vector<ThreadCpu> threadCpu() {
    std::vector<ThreadCpu> out;
    thread_act_array_t threads = nullptr;
    mach_msg_type_number_t n = 0;

    if (task_threads(mach_task_self(), &threads, &n) != KERN_SUCCESS) return out;
    for (mach_msg_type_number_t i = 0; i < n; ++i) {
        thread_basic_info_data_t basic{};
        mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
        if (thread_info(threads[i], THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&basic), &count) != KERN_SUCCESS)
            continue;
        ThreadCpu t;
        t.seconds = f64(basic.user_time.seconds) + f64(basic.user_time.microseconds) * 1e-6 +
                    f64(basic.system_time.seconds) + f64(basic.system_time.microseconds) * 1e-6;
        char name[64] = {};
        if (pthread_t p = pthread_from_mach_thread_np(threads[i])) pthread_getname_np(p, name, sizeof(name));
        t.name = name[0] ? name : "thread " + std::to_string(i);
        if (pthread_t p = pthread_from_mach_thread_np(threads[i]);
            p && pthread_main_np() && pthread_equal(p, pthread_self()))
            t.name = "main";
        out.push_back(std::move(t));
        mach_port_deallocate(mach_task_self(), threads[i]);
    }

    vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(threads), n * sizeof(*threads));
    return out;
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
    std::sort(used.begin(), used.end(), [](const Group* a, const Group* b) { return a->liveBytes > b->liveBytes; });
    MallocLogger* saved = malloc_logger;
    malloc_logger = nullptr;
    for (size_t i = 0; i < used.size() && i < count; ++i) {
        std::string line = std::to_string(used[i]->liveBytes) + " " + std::to_string(used[i]->liveBlocks);
        for (size_t f = 0; f < kDepth && used[i]->frames[f]; ++f)
            line += (f ? " < " : " ") + symbolName(used[i]->frames[f]);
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
    AllocCounts c;
    c.allocs = gAllocs;
    c.frees = gFrees;
    c.reallocs = gReallocs;
    c.bytes = gBytes;
    c.mainAllocs = gMainAllocs;
    c.mainFrees = gMainFrees;
    c.mainBytes = gMainBytes;

    return c;
}

std::vector<std::string> allocSites(size_t count) {
    std::vector<std::string> lines;
    if (!gSites) return lines;
    std::vector<const Site*> used;
    for (size_t i = 0; i < kTable; ++i)
        if (gSites[i].count) used.push_back(&gSites[i]);
    std::sort(used.begin(), used.end(), [](const Site* a, const Site* b) { return a->count > b->count; });

    // (the hook off while symbolising: dladdr and the demangler allocate)
    MallocLogger* saved = malloc_logger;
    malloc_logger = nullptr;
    for (size_t i = 0; i < used.size() && i < count; ++i) {
        std::string line = std::to_string(used[i]->count) + " " + std::to_string(used[i]->bytes);
        for (size_t f = 0; f < kDepth && used[i]->frames[f]; ++f)
            line += (f ? " < " : " ") + symbolName(used[i]->frames[f]);
        lines.push_back(std::move(line));
    }

    malloc_logger = saved;
    return lines;
}

}  // namespace Host::App::Bench
