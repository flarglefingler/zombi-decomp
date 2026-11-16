#include "FIRe/ActionScript/ActionQueue.h"

#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/Activation.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace LyN::FIRe::ActionScript {

bool ActionQueue::flash8Buckets() {
    static const bool on = Gear::switchGet("ZD_FIRE_QUEUE_BUCKETS") != nullptr;
    return on;
}

bool ActionQueue::empty() const {
    for (const auto& b : buckets_)
        if (!b.empty()) return false;
    return true;
}

void ActionQueue::run(Runtime& rt) {
    for (;;) {
        QueuedAction a;
        bool found = false;
        for (auto& b : buckets_) {
            if (!b.empty()) {
                a = std::move(b.front());
                b.pop_front();
                found = true;
                break;
            }
        }

        if (!found) return;
        runOne(rt, a);
    }
}

// Ruffle's Player::run_actions (MIT): a clip's actions don't run once it's gone, but its unload
void ActionQueue::runOne(Runtime& rt, QueuedAction& a) {
    if (!a.clip) return;
    if (!a.unload && !a.clip->display()) return;
    switch (a.kind) {
        case QueuedAction::Kind::Code:
            Activation::runClipCode(rt, a.clip, a.code, "frame script");
            break;
        case QueuedAction::Kind::Construct: {
            Function* ctor = a.function.object() ? a.function.object()->asFunction() : nullptr;
            if (!ctor) break;

            // the class's prototype again (it may have changed since the clip was made)
            a.clip->define("__proto__", ctor->get(rt, "prototype"), kDontEnum | kDontDelete);
            if (rt.traceLevel() >= 2 && a.clip->display())
                Gear::trace(Gear::Channel::FireScript, "fire as: construct %s\n",
                            displayPath(*a.clip->display()).c_str());
            ctor->constructOn(rt, a.clip, {}, 1);

            break;
        }
        case QueuedAction::Kind::Method: {
            // [I] looked up without __resolve (Ruffle calls event methods as "special" calls)
            Value fn;
            u8 depth = 0;
            if (!a.clip->find(rt, a.name, Value(a.clip), fn, depth, false)) break;
            Function* f = fn.object() ? fn.object()->asFunction() : nullptr;
            if (!f) break;
            if (rt.traceLevel() >= 2 && a.clip->display())
                Gear::trace(Gear::Channel::FireScript, "fire as: %s on %s\n", a.name.c_str(),
                            displayPath(*a.clip->display()).c_str());
            f->call(rt, Value(a.clip), {}, std::max<u8>(depth, 1));

            break;
        }
    }
}

void ActionQueue::trace(Tracer& t) {
    for (auto& b : buckets_)
        for (QueuedAction& a : b) {
            t.mark(a.clip);
            t.mark(a.function);
        }
}

}  // namespace LyN::FIRe::ActionScript
