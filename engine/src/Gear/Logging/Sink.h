#pragma once

#include <cstdarg>

#include "Gear/Types.h"

// Sink: Gear's list of log sinks, the places a formatted message is sent to (one concept of Gear/Logging).
//
// The exe keeps a fixed array of 16 sinks under a critical section: 0x580C00 builds it on first use and puts its two
// default sinks in (OutputDebugStringA through 0x580AF0, stdout through 0x580B10), 0x580750 adds one (it refuses a
// seventeenth), 0x5808D0 removes the entry with the same data and callback (the later ones move up), and 0x580490 /
// 0x580510 format a message into a 1 KiB buffer and 0x580B30 hands it to every sink in the order they were added, with
// the message's level (a callback writes only when its level is not 0). Assert failures go to it at level 0x10
// (0x580DB0, Assert.h). [V] 2026-11-23.
// Ours: the one default sink is stderr (the exe's two go to the debugger's window and to stdout; stdout is where our
// tools write their reports, and OutputDebugString has no macOS counterpart: docs/deviations.md, Fatal errors).
namespace Gear {

// The array's size (0x580750 refuses an entry past the sixteenth)
constexpr u32 kSinkCapacity = 16;

// The level an assert failure is written at (0x580DB0 passes 0x10 to 0x580490)
constexpr u32 kSinkLevelAssert = 0x10;

// The longest message a sink gets: the exe formats into a 0x400-byte buffer (0x580510)
constexpr u32 kSinkMessageCapacity = 0x400;

// One sink: what a message is written with, and what it gets as its first argument. The exe's entry is four words (the
// callback in the last, the first and third its identity: 0x5808D0 compares them); `data` and `write` are the same.
struct Sink {
    void* data = nullptr;
    void (*write)(void* data, u32 level, const char* text) = nullptr;
};

// Appends `sink` (0x580750); false when the sixteen places are taken
bool addSink(const Sink& sink);

// Removes the first entry with the same data and callback (0x5808D0), the later ones moving up; false when none matches
bool removeSink(const Sink& sink);

// How many sinks the list holds now (the default stderr sink counts)
u32 sinkCount();

// Formats like printf into a buffer of kSinkMessageCapacity bytes (longer text is cut) and writes it to every sink in
// order, with `level` (0x580490 and 0x580510; 0x580B30 is the dispatch)
void sinkWrite(u32 level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void sinkWriteList(u32 level, const char* fmt, va_list args);

}  // namespace Gear
