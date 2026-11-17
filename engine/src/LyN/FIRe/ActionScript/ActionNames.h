#pragma once

#include <map>
#include <string>

#include "Gear/Types.h"
#include "FIRe/ActionScript/Value.h"
#include "FIRe/ActionScript/ActionScriptObject.h"

// The AVM1 action names and the ActionScript coverage census.
//   actionName   the SWF specification's name of an action code, for the trace and the errors
//   NumberCensus how often the x87 precision mattered for one kind of number operation
//   Coverage     which actions ran, which natives were called and how, over every runtime of a run
// Was: ActionNames.cpp / Coverage.cpp / ActionNames.h / Coverage.h
// Specified by docs/formats/fire.md 8.10 (the coverage) and 8.11 (the number census).

namespace LyN::FIRe::ActionScript {

class Runtime;

// An action code is one byte, so a table by action code has 256 rows
constexpr u32 kActionCodeCount = 256;

// The x87 precisions a census tells apart: 24 bits, 53 bits (an IEEE double's) and 64 bits (FIRe's own calls)
constexpr u32 kCensusPrecisionCount = 3;

// The SWF specification's names of the actions (SWF 3-8, and Flash Lite's FSCommand2 0x2D), for
// the trace and the errors
const char* actionName(u8 code);

// What the movies' scripts reach of the ActionScript runtime (docs/formats/fire.md 8.10): how
// often each action runs and each native function is called, summed over every runtime that ran
// (the regression's `zd_fire --run-all --as-coverage`, and ZD_FIRE_COVERAGE=<file> on a game run, %p in it the process id,
// which writes the totals at exit).
// How often the x87 mattered (docs/formats/fire.md 8.11): per precision in force when the operation
// ran, the operations and conversions done, and how many of them gave another result at 53 bits (an
// IEEE double's) and at 64 bits (FIRe's own calls)
struct NumberCensus {
    u64 total[kCensusPrecisionCount] = {};
    u64 differFromDouble[kCensusPrecisionCount] = {};
    u64 differFromExtended[kCensusPrecisionCount] = {};
};

struct Coverage {
    u64 actions[kActionCodeCount] = {};
    NumberCensus arithmetic;  // the dispatcher's + - * / % and ++ --
    NumberCensus formats;     // ToString of a number that isn't an int
    NumberCensus parses;      // ToNumber / parseFloat of a decimal string
    std::map<std::string, u64> natives;  // by path from _global: "Math.min", "String.prototype.substr"

    // each native's call shapes by path (callSignature): which kinds of `this` and arguments the scripts gave it
    std::map<std::string, std::map<std::string, u64>> signatures;

    // other events the scripts' runs raised (the display list's placements that FIRe treats in its own way)
    std::map<std::string, u64> events;
    u64 runtimes = 0;
    bool enabled = false;  // collect the natives of each runtime as it goes (its destructor)
};

Coverage& coverage();

// A call's shape as text: `this` and each argument by type, a number by its kind (a whole number's
// sign, a fraction, NaN), an object by its class: "this=Array (int>=0, string)"
std::string callSignature(const Value& thisVal, Args args);

// One event of the display list or the runtime, counted when the coverage is on (callers that build
// the text first ask coverageOn())
void noteEvent(const std::string& what);
bool coverageOn();

// Adds the native calls of a runtime that is going away (walks _global's graph for the natives that
// were called)
void collectNativeCoverage(Runtime& rt);

// Every native the runtime has, by path, with its calls so far (0 for the unreached): the table of
// 8.10
std::map<std::string, u64> nativesOf(Runtime& rt);

// The totals as text: actions by name, natives by path
std::string describeCoverage();

}  // namespace LyN::FIRe::ActionScript
