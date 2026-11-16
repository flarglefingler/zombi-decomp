#pragma once

#include <map>
#include <string>
#include <vector>

#include "FIRe/ActionScript/Value.h"

// setInterval / clearInterval (ASnative 250; only the credits use them): a function, or an
// object's method by name, called every so many milliseconds of getTimer's clock. [I] FIRe's
// timers aren't traced: they're run at the start of a frame, each once when it's due (a late
// one doesn't catch up), as Flash's run between frames.
namespace LyN::FIRe::ActionScript {

class Runtime;
class Tracer;

class Intervals {
public:
    // id (1, 2, ...)
    u32 add(Value function, Value object, std::string method, u32 intervalMs, std::vector<Value> args, u32 nowMs);
    bool remove(u32 id);
    void run(Runtime& rt, u32 nowMs);
    void trace(Tracer& t);

private:
    struct Timer {
        Value function, object;
        std::string method;
        u32 interval = 0, next = 0;
        std::vector<Value> args;
    };

    std::map<u32, Timer> timers_;
    u32 nextId_ = 1;
};

}  // namespace LyN::FIRe::ActionScript
