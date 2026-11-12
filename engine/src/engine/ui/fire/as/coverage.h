#pragma once

#include <map>
#include <string>

#include "core/types.h"

// What the movies' scripts reach of the ActionScript runtime (docs/formats/fire.md 8.10): how
// often each action runs and each native function is called, summed over every runtime that ran
// (the regression's `zd_fire --run-all --as-coverage`, and ZD_FIRE_COVERAGE=<file> on a game run, %p in it the process id,
// which writes the totals at exit).
namespace fire::as {

class Runtime;

// How often the x87 mattered (docs/formats/fire.md 8.11): per precision in force when the operation
// ran, the operations and conversions done, and how many of them gave another result at 53 bits (an
// IEEE double's) and at 64 bits (FIRe's own calls)
struct NumberCensus {
    u64 total[3] = {};
    u64 differFromDouble[3] = {};
    u64 differFromExtended[3] = {};
};

struct Coverage {
    u64 actions[256] = {};
    NumberCensus arithmetic;  // the dispatcher's + - * / % and ++ --
    NumberCensus formats;     // ToString of a number that isn't an int
    NumberCensus parses;      // ToNumber / parseFloat of a decimal string
    std::map<std::string, u64> natives;  // by path from _global: "Math.min", "String.prototype.substr"
    u64 runtimes = 0;
    bool enabled = false;  // collect the natives of each runtime as it goes (its destructor)
};

Coverage& coverage();

// Adds the native calls of a runtime that is going away (walks _global's graph for the natives that
// were called)
void collectNativeCoverage(Runtime& rt);

// Every native the runtime has, by path, with its calls so far (0 for the unreached): the table of
// 8.10
std::map<std::string, u64> nativesOf(Runtime& rt);

// The totals as text: actions by name, natives by path
std::string describeCoverage();

}  // namespace fire::as
