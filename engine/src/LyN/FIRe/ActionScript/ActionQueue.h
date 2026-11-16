#pragma once

#include <deque>
#include <span>
#include <string>
#include <vector>

#include "FIRe/ActionScript/Value.h"

// The actions a frame queues and runs once the timelines have moved (docs/formats/fire.md 8.5):
// frame scripts (DoAction), the constructors of the clips the timelines placed (their registered
// class) and event methods (onLoad, onEnterFrame, onUnload). FIRe keeps two lists: DoAction
// (0xAEB520), a clip event (0xB40BA0) and a placed clip's construction (0xADE670 -> 0xADF2D0 ->
// 0xADF070, traced 2026-11-12) append to the action list in the order they happen, DoInitAction
// (0xAE4670) to the init list, which goes ahead of the rest (0xADF030): the init bucket first, then
// everything else in one first-in-first-out list. The construct bucket of Flash 8 (as Ruffle (MIT)
// reproduces it, core/src/context.rs) ran the constructors ahead of the frame's actions;
// ZD_FIRE_QUEUE_BUCKETS=1 brings that order back to compare.
namespace LyN::FIRe::ActionScript {

class Runtime;
class StageObject;
class Tracer;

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

}  // namespace LyN::FIRe::ActionScript
