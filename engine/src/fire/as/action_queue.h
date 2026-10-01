#pragma once

#include <deque>
#include <span>
#include <string>
#include <vector>

#include "fire/as/value.h"

// The actions a frame queues and runs once the timelines have moved (docs/formats/fire.md 8.5):
// frame scripts (DoAction), the constructors of the clips the timelines placed (their registered
// class) and event methods (onLoad, onEnterFrame, onUnload), in three buckets run in order:
// initialize, construct, then the rest, each first in first out. FIRe keeps such lists (DoAction
// 0xAEB520, a clip event 0xB40BA0 and DoInitAction 0xAE4670 append to them through 0xADF070; the
// init list goes ahead of the rest, 0xADF030); [I] the construct bucket is Flash 8's as Ruffle
// (MIT) reproduces it (core/src/context.rs, ActionQueue).
namespace fire::as {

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

    void push(Bucket bucket, QueuedAction action) { buckets_[bucket].push_back(std::move(action)); }
    bool empty() const;
    // Runs until every bucket is empty (actions can queue more)
    void run(Runtime& rt);
    void trace(Tracer& t);

private:
    void runOne(Runtime& rt, QueuedAction& action);
    std::deque<QueuedAction> buckets_[kBuckets];
};

}  // namespace fire::as
