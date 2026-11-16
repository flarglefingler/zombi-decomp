#include "FIRe/ActionScript/Intervals.h"

#include <algorithm>

#include "FIRe/ActionScript/Gc.h"
#include "FIRe/ActionScript/ActionScriptObject.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"

namespace LyN::FIRe::ActionScript {

u32 Intervals::add(Value function, Value object, std::string method, u32 intervalMs, std::vector<Value> args,
                   u32 nowMs) {
    const u32 id = nextId_++;
    Timer t;
    t.function = std::move(function);
    t.object = std::move(object);
    t.method = std::move(method);
    t.interval = std::max<u32>(intervalMs, 1);
    t.next = nowMs + t.interval;
    t.args = std::move(args);
    timers_[id] = std::move(t);

    return id;
}

bool Intervals::remove(u32 id) { return timers_.erase(id) > 0; }

void Intervals::run(Runtime& rt, u32 nowMs) {
    std::vector<u32> due;
    for (const auto& [id, t] : timers_)
        if (i32(nowMs - t.next) >= 0) due.push_back(id);
    for (u32 id : due) {
        auto it = timers_.find(id);
        if (it == timers_.end()) continue;  // cleared by an earlier one
        Timer t = it->second;
        it->second.next = nowMs + t.interval;
        if (Object* o = t.object.object())
            o->callMethod(rt, t.method, t.args);
        else
            rt.call(t.function, Value(), t.args);
    }
}

void Intervals::trace(Tracer& t) {
    for (const auto& [id, timer] : timers_) {
        t.mark(timer.function);
        t.mark(timer.object);
        for (const Value& a : timer.args) t.mark(a);
    }
}

}  // namespace LyN::FIRe::ActionScript
