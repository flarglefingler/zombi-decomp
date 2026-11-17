#include "FIRe/ActionScript/ActionQueue.h"

#include <cstdlib>
#include <vector>
#include <algorithm>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/Activation.h"
#include "FIRe/ActionScript/Function.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/ActionScript/Gc.h"
#include "FIRe/ActionScript/ActionScriptObject.h"

// The queued actions, the timelines' scripts and the interval timers (docs/formats/fire.md 8.5):
//   ActionQueue      runs the init bucket first, then every other action first in first out
//   TimelineScripts  the player's ScriptHost: queues a clip's constructor, load, unload and frame actions, runs its
//                    class's init action once, and runs a frame (each clip's enterFrame and step, then the queue)
//   Intervals        setInterval timers, each run once when due at the start of a frame
// Was: ActionQueue.cpp (the queue), TimelineScripts.cpp (the timelines' scripts), Intervals.cpp (the timers); their
// headers are folded into ActionQueue.h. The parts stay in this order.

namespace LyN::FIRe::ActionScript {

namespace {

// The FireScript trace channel's level (Runtime::traceLevel) from which the actions that run are logged
constexpr int kTraceActionsLevel = 2;

}  // namespace

bool ActionQueue::flash8Buckets() {
    static const bool on = Gear::switchGet("ZD_FIRE_QUEUE_BUCKETS") != nullptr;

    return on;
}

bool ActionQueue::empty() const {
    for (const auto& bucket : buckets_) {
        if (!bucket.empty()) return false;
    }

    return true;
}

void ActionQueue::run(Runtime& runtime) {
    for (;;) {
        QueuedAction action;
        bool found = false;
        for (auto& bucket : buckets_) {
            if (!bucket.empty()) {
                action = std::move(bucket.front());
                bucket.pop_front();
                found = true;
                break;
            }
        }

        if (!found) return;

        runOne(runtime, action);
    }
}

// Ruffle's Player::run_actions (MIT): a clip's actions don't run once it's gone, but its unload
void ActionQueue::runOne(Runtime& runtime, QueuedAction& action) {
    if (!action.clip) return;
    if (!action.unload && !action.clip->display()) return;

    switch (action.kind) {
        case QueuedAction::Kind::Code:
            Activation::runClipCode(runtime, action.clip, action.code, "frame script");
            break;
        case QueuedAction::Kind::Construct: {
            Function* constructor = action.function.object() ? action.function.object()->asFunction() : nullptr;
            if (!constructor) break;

            // the class's prototype again (it may have changed since the clip was made)
            action.clip->define("__proto__", constructor->get(runtime, "prototype"), kDontEnum | kDontDelete);
            if (runtime.traceLevel() >= kTraceActionsLevel && action.clip->display()) {
                Gear::trace(Gear::Channel::FireScript, "fire as: construct %s\n",
                            displayPath(*action.clip->display()).c_str());
            }

            constructor->constructOn(runtime, action.clip, {}, 1);

            break;
        }
        case QueuedAction::Kind::Method: {
            // [I] looked up without __resolve (Ruffle calls event methods as "special" calls)
            Value methodValue;
            u8 depth = 0;
            if (!action.clip->find(runtime, action.name, Value(action.clip), methodValue, depth, false)) break;

            Function* method = methodValue.object() ? methodValue.object()->asFunction() : nullptr;
            if (!method) break;

            if (runtime.traceLevel() >= kTraceActionsLevel && action.clip->display()) {
                Gear::trace(Gear::Channel::FireScript, "fire as: %s on %s\n", action.name.c_str(),
                            displayPath(*action.clip->display()).c_str());
            }

            method->call(runtime, Value(action.clip), {}, std::max<u8>(depth, 1));

            break;
        }
    }
}

void ActionQueue::trace(Tracer& tracer) {
    for (auto& bucket : buckets_) {
        for (QueuedAction& action : bucket) {
            tracer.mark(action.clip);
            tracer.mark(action.function);
        }
    }
}

// A clip or text field placed without an instance name gets "instance" and N, N counting from 1 in
// the player [V 0xADE670 (the display list's place): a node of type 6 (sprite), 9 (edit text), 2
// (button) or 0x61 with no name in the tag takes "instance" (0xD05C8C) and ++the display list's
// counter (+0x1AC), as decimal; shapes take none. Script-made clips have the script's names]
void TimelineScripts::created(DisplayObject& displayObject) {
    if (displayObject.kind() != DisplayObject::Kind::MovieClip &&
        displayObject.kind() != DisplayObject::Kind::TextField) {
        return;
    }

    if (displayObject.parent() && displayObject.name().empty()) {
        displayObject.setName("instance" + std::to_string(instanceCounter_++));
    }

    runtime_.objectFor(displayObject);
    if (displayObject.kind() == DisplayObject::Kind::MovieClip) {
        clips_[displayObject.serial()] = static_cast<MovieClip*>(&displayObject);
    }
}

// A timeline-placed clip's registered class: its constructor queued in the construct bucket,
// which runs before the frame's other actions (Ruffle's ActionType::Construct, MIT)
void TimelineScripts::queueConstructor(MovieClip& clip) {
    const std::string symbol = clip.movie().exportName(clip.characterId());
    if (symbol.empty()) return;

    Function* constructor = runtime_.registeredClass(symbol);
    if (!constructor) return;

    QueuedAction action;
    action.kind = QueuedAction::Kind::Construct;
    action.clip = runtime_.objectFor(clip);
    action.function = Value(static_cast<Object*>(constructor));
    runtime_.queue().push(ActionQueue::kConstruct, std::move(action));
}

void TimelineScripts::loaded(MovieClip& clip) {
    QueuedAction action;
    action.kind = QueuedAction::Kind::Method;
    action.clip = runtime_.objectFor(clip);
    action.name = "onLoad";
    runtime_.queue().push(ActionQueue::kDefault, std::move(action));
}

// Flash's unload (Ruffle's avm1_unload): the children's first, then the clip's onUnload, which
// runs although the clip is gone
void TimelineScripts::removing(DisplayObject& displayObject) {
    if (displayObject.kind() != DisplayObject::Kind::MovieClip) return;

    MovieClip& clip = static_cast<MovieClip&>(displayObject);
    for (const auto& [depth, child] : clip.children()) {
        removing(*child);
    }

    if (StageObject* scriptObject = displayObject.scriptObject()) {
        QueuedAction action;
        action.kind = QueuedAction::Kind::Method;
        action.clip = scriptObject;
        action.name = "onUnload";
        action.unload = true;
        runtime_.queue().push(ActionQueue::kDefault, std::move(action));
    }
}

void TimelineScripts::frameScript(MovieClip& clip, std::span<const u8> code) {
    QueuedAction action;
    action.kind = QueuedAction::Kind::Code;
    action.clip = runtime_.objectFor(clip);
    action.code = code;
    runtime_.queue().push(ActionQueue::kDefault, std::move(action));
}

// DoInitAction (0xAE4670): once per sprite (its flag +0xC), in the clip's context (the root's)
void TimelineScripts::initAction(MovieClip& clip, u16 spriteId, std::span<const u8> code) {
    if (!initsRun_.insert(spriteId).second) return;

    Activation::runClipCode(runtime_, runtime_.objectFor(clip), code, "init action");
}

void TimelineScripts::destroyed(MovieClip& clip) { clips_.erase(clip.serial()); }

void TimelineScripts::runFrame() {
    std::vector<u64> order;
    order.reserve(clips_.size());
    for (auto it = clips_.rbegin(); it != clips_.rend(); ++it) {
        order.push_back(it->first);
    }

    for (u64 serial : order) {
        auto it = clips_.find(serial);
        if (it == clips_.end()) continue;  // gone during the frame

        MovieClip* clip = it->second;
        if (!clip->loaded()) continue;

        // enterFrame (0xAE51E0 -> 0xB40BA0, event 2): its onEnterFrame queued if it has one, else
        // the clip's flag cleared until a script sets one
        StageObject* scriptObject = clip->scriptObject();
        if (scriptObject && clip->enterFrameFlag()) {
            Value handler;
            u8 depth = 0;
            if (scriptObject->find(runtime_, "onEnterFrame", Value(scriptObject), handler, depth, false) &&
                handler.object() && handler.object()->isFunction()) {
                QueuedAction action;
                action.kind = QueuedAction::Kind::Method;
                action.clip = scriptObject;
                action.name = "onEnterFrame";
                runtime_.queue().push(ActionQueue::kDefault, std::move(action));
            } else {
                clip->setEnterFrameFlag(false);
            }
        }

        clip->step();
    }

    runtime_.queue().run(runtime_);
}

// Ruffle's construct_as_avm1_object for a script-made clip: its first frame, the init object's
// properties (set in reverse of their enumeration), then the registered class's constructor
void TimelineScripts::constructByScript(MovieClip& clip, Object* initObject) {
    clip.firstFrame();

    StageObject* object = runtime_.objectFor(clip);
    if (initObject) {
        std::vector<std::string> keys = initObject->keys(runtime_);
        for (size_t i = keys.size(); i-- > 0;) {
            object->set(runtime_, keys[i], initObject->get(runtime_, keys[i]));
        }
    }

    const std::string symbol = clip.movie().exportName(clip.characterId());
    if (Function* constructor = symbol.empty() ? nullptr : runtime_.registeredClass(symbol)) {
        constructor->constructOn(runtime_, object, {}, 1);
    }
}

u32 Intervals::add(Value function, Value object, std::string method, u32 intervalMs, std::vector<Value> args,
                   u32 nowMs) {
    const u32 id = nextId_++;

    Timer timer;
    timer.function = std::move(function);
    timer.object = std::move(object);
    timer.method = std::move(method);
    timer.interval = std::max<u32>(intervalMs, 1);
    timer.next = nowMs + timer.interval;
    timer.args = std::move(args);
    timers_[id] = std::move(timer);

    return id;
}

bool Intervals::remove(u32 id) { return timers_.erase(id) > 0; }

void Intervals::run(Runtime& runtime, u32 nowMs) {
    std::vector<u32> due;
    for (const auto& [id, timer] : timers_) {
        // the clock's u32 wraps: the signed difference says whether the timer is due
        if (i32(nowMs - timer.next) >= 0) due.push_back(id);
    }

    for (u32 id : due) {
        auto it = timers_.find(id);
        if (it == timers_.end()) continue;  // cleared by an earlier one

        Timer timer = it->second;
        it->second.next = nowMs + timer.interval;
        if (Object* object = timer.object.object())
            object->callMethod(runtime, timer.method, timer.args);
        else
            runtime.call(timer.function, Value(), timer.args);
    }
}

void Intervals::trace(Tracer& tracer) {
    for (const auto& [id, timer] : timers_) {
        tracer.mark(timer.function);
        tracer.mark(timer.object);
        for (const Value& argument : timer.args) {
            tracer.mark(argument);
        }
    }
}

}  // namespace LyN::FIRe::ActionScript
