#pragma once

#include <map>
#include <unordered_set>

#include "fire/script_host.h"

// The timelines' scripts in a player (docs/formats/fire.md 8.5): every clip's script object (with
// its symbol's registered class), its constructor and load / unload events queued, its frames'
// actions queued, its classes' init actions run once; and a frame in Flash 8's order: every clip
// from the most recently made, its enterFrame (onEnterFrame queued) then its timeline's step,
// then the queue. [I] The order is Flash 8's as Ruffle (MIT) reproduces it (its AVM1 execution
// list, core/src/avm1/runtime.rs); FIRe's frame loop (0xAF5A7F) isn't traced that far.
namespace fire::as {

class Runtime;
class Object;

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
    u32 instanceCounter_ = 0;
};

}  // namespace fire::as
