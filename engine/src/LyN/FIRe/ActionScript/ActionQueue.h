#pragma once

#include <deque>
#include <span>
#include <string>
#include <vector>
#include <map>
#include <unordered_set>

#include "FIRe/ActionScript/Value.h"
#include "FIRe/FIRePlayer.h"

// ActionQueue (header): QueuedAction, ActionQueue, TimelineScripts, Intervals.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ActionQueue.h                     QueuedAction, ActionQueue
//   TimelineScripts.h                 TimelineScripts
//   Intervals.h                       Intervals

namespace LyN::FIRe::ActionScript {

class Runtime;
class StageObject;
class Tracer;
class Object;

// The actions a frame queues and runs once the timelines have moved (docs/formats/fire.md 8.5):
// frame scripts (DoAction), the constructors of the clips the timelines placed (their registered
// class) and event methods (onLoad, onEnterFrame, onUnload). FIRe keeps two lists: DoAction
// (0xAEB520), a clip event (0xB40BA0) and a placed clip's construction (0xADE670 -> 0xADF2D0 ->
// 0xADF070, traced 2026-11-12) append to the action list in the order they happen, DoInitAction
// (0xAE4670) to the init list, which goes ahead of the rest (0xADF030): the init bucket first, then
// everything else in one first-in-first-out list. The construct bucket of Flash 8 (as Ruffle (MIT)
// reproduces it, core/src/context.rs) ran the constructors ahead of the frame's actions;
// ZD_FIRE_QUEUE_BUCKETS=1 brings that order back to compare.
struct QueuedAction {
    enum class Kind : u8 { Code, Construct, Method };
    Kind kind = Kind::Code;
    StageObject* clip = nullptr;  // whose action it is (skipped once the clip is gone, but unloads)
    std::span<const u8> code;     // Code
    std::string name;             // Method: the method's name on the clip
    Value function;               // Construct: the registered class
    bool unload = false;
};

class ActionQueue {
public:
    enum Bucket : u8 { kInitialize, kConstruct, kDefault, kBuckets };

    void push(Bucket bucket, QueuedAction action) {
        buckets_[bucket == kConstruct && !flash8Buckets() ? kDefault : bucket].push_back(std::move(action));
    }

    // ZD_FIRE_QUEUE_BUCKETS=1: Flash 8's separate construct bucket, run ahead of the frame's other
    // actions (docs/formats/fire.md 8.5; open trace OT-0245): not the exe's order
    static bool flash8Buckets();
    bool empty() const;

    // Runs until every bucket is empty (actions can queue more)
    void run(Runtime& rt);
    void trace(Tracer& t);

private:
    void runOne(Runtime& rt, QueuedAction& action);
    std::deque<QueuedAction> buckets_[kBuckets];
};

// The timelines' scripts in a player (docs/formats/fire.md 8.5): every clip's script object (with
// its symbol's registered class), its constructor and load / unload events queued, its frames'
// actions queued, its classes' init actions run once; and a frame as FIRe runs it (0xAF5620): each
// timeline's enterFrame (0xAE51E0 -> 0xB40BA0, event 2: onEnterFrame queued) then its next frame
// (0xAE5E30), then the queued actions (the init list ahead, 0xADF030; 0xB22D00 -> 0xB201F0).
// [I] The timelines' order, from the most recently made clip, is Flash 8's as Ruffle (MIT)
// reproduces it (its AVM1 execution list, core/src/avm1/runtime.rs).
class TimelineScripts : public ScriptHost {
public:
    explicit TimelineScripts(Runtime& rt) : rt_(rt) {}

    void created(DisplayObject& d) override;
    void queueConstructor(MovieClip& clip) override;
    void loaded(MovieClip& clip) override;
    void removing(DisplayObject& d) override;
    void frameScript(MovieClip& clip, std::span<const u8> code) override;
    void initAction(MovieClip& clip, u16 spriteId, std::span<const u8> code) override;
    void destroyed(MovieClip& clip) override;

    // A frame: each clip's enterFrame and step, newest first, then the actions they queued
    void runFrame();

    // A clip made by a script (attachMovie, createEmptyMovieClip, duplicateMovieClip): its first
    // frame, then its class's constructor at once (Flash runs a script-made clip's constructor
    // immediately, a timeline-made one's from the queue)
    void constructByScript(MovieClip& clip, Object* initObject);

private:
    Runtime& rt_;
    std::map<u64, MovieClip*> clips_;  // by serial: the execution order is the reverse
    std::unordered_set<u16> initsRun_;
    u32 instanceCounter_ = 1;
};

// setInterval / clearInterval (ASnative 250; only the credits use them): a function, or an
// object's method by name, called every so many milliseconds of getTimer's clock. [I] FIRe's
// timers aren't traced: they're run at the start of a frame, each once when it's due (a late
// one doesn't catch up), as Flash's run between frames.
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
