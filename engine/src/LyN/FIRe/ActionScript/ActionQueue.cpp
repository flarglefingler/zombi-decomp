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

// ActionQueue (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ActionQueue.cpp                   (no class of its own)
//   TimelineScripts.cpp               (no class of its own)
//   Intervals.cpp                     (no class of its own)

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

// A clip or text field placed without an instance name gets "instance" and N, N counting from 1 in
// the player [V 0xADE670 (the display list's place): a node of type 6 (sprite), 9 (edit text), 2
// (button) or 0x61 with no name in the tag takes "instance" (0xD05C8C) and ++the display list's
// counter (+0x1AC), as decimal; shapes take none. Script-made clips have the script's names]
void TimelineScripts::created(DisplayObject& d) {
    if (d.kind() != DisplayObject::Kind::MovieClip && d.kind() != DisplayObject::Kind::TextField) return;
    if (d.parent() && d.name().empty()) d.setName("instance" + std::to_string(instanceCounter_++));
    rt_.objectFor(d);
    if (d.kind() == DisplayObject::Kind::MovieClip) clips_[d.serial()] = static_cast<MovieClip*>(&d);
}

// A timeline-placed clip's registered class: its constructor queued in the construct bucket,
// which runs before the frame's other actions (Ruffle's ActionType::Construct, MIT)
void TimelineScripts::queueConstructor(MovieClip& clip) {
    const std::string symbol = clip.movie().exportName(clip.characterId());
    if (symbol.empty()) return;
    Function* ctor = rt_.registeredClass(symbol);
    if (!ctor) return;
    QueuedAction a;
    a.kind = QueuedAction::Kind::Construct;
    a.clip = rt_.objectFor(clip);
    a.function = Value(static_cast<Object*>(ctor));
    rt_.queue().push(ActionQueue::kConstruct, std::move(a));
}

void TimelineScripts::loaded(MovieClip& clip) {
    QueuedAction a;
    a.kind = QueuedAction::Kind::Method;
    a.clip = rt_.objectFor(clip);
    a.name = "onLoad";
    rt_.queue().push(ActionQueue::kDefault, std::move(a));
}

// Flash's unload (Ruffle's avm1_unload): the children's first, then the clip's onUnload, which
// runs although the clip is gone
void TimelineScripts::removing(DisplayObject& d) {
    if (d.kind() != DisplayObject::Kind::MovieClip) return;
    MovieClip& clip = static_cast<MovieClip&>(d);
    for (const auto& [depth, child] : clip.children()) removing(*child);
    if (StageObject* o = d.scriptObject()) {
        QueuedAction a;
        a.kind = QueuedAction::Kind::Method;
        a.clip = o;
        a.name = "onUnload";
        a.unload = true;
        rt_.queue().push(ActionQueue::kDefault, std::move(a));
    }
}

void TimelineScripts::frameScript(MovieClip& clip, std::span<const u8> code) {
    QueuedAction a;
    a.kind = QueuedAction::Kind::Code;
    a.clip = rt_.objectFor(clip);
    a.code = code;
    rt_.queue().push(ActionQueue::kDefault, std::move(a));
}

// DoInitAction (0xAE4670): once per sprite (its flag +0xC), in the clip's context (the root's)
void TimelineScripts::initAction(MovieClip& clip, u16 spriteId, std::span<const u8> code) {
    if (!initsRun_.insert(spriteId).second) return;
    Activation::runClipCode(rt_, rt_.objectFor(clip), code, "init action");
}

void TimelineScripts::destroyed(MovieClip& clip) { clips_.erase(clip.serial()); }

void TimelineScripts::runFrame() {
    std::vector<u64> order;
    order.reserve(clips_.size());
    for (auto it = clips_.rbegin(); it != clips_.rend(); ++it) order.push_back(it->first);
    for (u64 serial : order) {
        auto it = clips_.find(serial);
        if (it == clips_.end()) continue;  // gone during the frame
        MovieClip* clip = it->second;
        if (!clip->loaded()) continue;

        // enterFrame (0xAE51E0 -> 0xB40BA0, event 2): its onEnterFrame queued if it has one, else
        // the clip's flag cleared until a script sets one
        StageObject* o = clip->scriptObject();
        if (o && clip->enterFrameFlag()) {
            Value fn;
            u8 depth = 0;
            if (o->find(rt_, "onEnterFrame", Value(o), fn, depth, false) && fn.object() && fn.object()->isFunction()) {
                QueuedAction a;
                a.kind = QueuedAction::Kind::Method;
                a.clip = o;
                a.name = "onEnterFrame";
                rt_.queue().push(ActionQueue::kDefault, std::move(a));
            } else {
                clip->setEnterFrameFlag(false);
            }
        }

        clip->step();
    }

    rt_.queue().run(rt_);
}

// Ruffle's construct_as_avm1_object for a script-made clip: its first frame, the init object's
// properties (set in reverse of their enumeration), then the registered class's constructor
void TimelineScripts::constructByScript(MovieClip& clip, Object* initObject) {
    clip.firstFrame();
    StageObject* object = rt_.objectFor(clip);
    if (initObject) {
        std::vector<std::string> keys = initObject->keys(rt_);
        for (size_t i = keys.size(); i-- > 0;) object->set(rt_, keys[i], initObject->get(rt_, keys[i]));
    }

    const std::string symbol = clip.movie().exportName(clip.characterId());
    if (Function* ctor = symbol.empty() ? nullptr : rt_.registeredClass(symbol)) ctor->constructOn(rt_, object, {}, 1);
}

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
