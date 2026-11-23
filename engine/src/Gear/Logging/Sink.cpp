#include "Gear/Logging/Sink.h"

#include <cstdio>
#include <mutex>

// Sink.h's list: sixteen entries under a lock (the exe's critical section, which one thread can take twice, so a sink
// that writes a message of its own does not wait for itself), the default stderr sink put in when the list is first
// used (0x580C00).

namespace Gear {
namespace {

// The default sink (0x580B10 in the exe, which writes to stdout when its flag is 2): the text as it is, flushed. A level
// of 0 writes nothing (both of the exe's callbacks test it first).
void writeToStderr(void*, u32 level, const char* text) {
    if (level == 0 || !text) return;

    std::fputs(text, stderr);
    std::fflush(stderr);
}

struct SinkList {
    std::recursive_mutex lock;
    Sink entries[kSinkCapacity];
    u32 count = 0;

    SinkList() { entries[count++] = Sink{nullptr, &writeToStderr}; }
};

// Made on first use (0x580C00 runs at the start of every call that touches the list)
SinkList& sinks() {
    static SinkList list;
    return list;
}

}  // namespace

bool addSink(const Sink& sink) {
    SinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    if (list.count == kSinkCapacity) return false;  // 0x580750: the sixteenth is the last

    list.entries[list.count++] = sink;
    return true;
}

bool removeSink(const Sink& sink) {
    SinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    for (u32 i = 0; i < list.count; ++i) {
        if (list.entries[i].data != sink.data || list.entries[i].write != sink.write) continue;

        for (u32 later = i + 1; later < list.count; ++later) list.entries[later - 1] = list.entries[later];
        list.count--;
        return true;
    }

    return false;
}

u32 sinkCount() {
    SinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    return list.count;
}

void sinkWriteList(u32 level, const char* fmt, va_list args) {
    char text[kSinkMessageCapacity];
    std::vsnprintf(text, sizeof(text), fmt, args);

    SinkList& list = sinks();
    std::lock_guard<std::recursive_mutex> guard(list.lock);
    for (u32 i = 0; i < list.count; ++i) list.entries[i].write(list.entries[i].data, level, text);
}

void sinkWrite(u32 level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    sinkWriteList(level, fmt, args);
    va_end(args);
}

}  // namespace Gear
