#pragma once

#include <map>
#include <unordered_set>

#include "FIRe/ScriptHost.h"

// The timelines' scripts in a player (docs/formats/fire.md 8.5): every clip's script object (with
// its symbol's registered class), its constructor and load / unload events queued, its frames'
// actions queued, its classes' init actions run once; and a frame as FIRe runs it (0xAF5620): each
// timeline's enterFrame (0xAE51E0 -> 0xB40BA0, event 2: onEnterFrame queued) then its next frame
// (0xAE5E30), then the queued actions (the init list ahead, 0xADF030; 0xB22D00 -> 0xB201F0).
// [I] The timelines' order, from the most recently made clip, is Flash 8's as Ruffle (MIT)
// reproduces it (its AVM1 execution list, core/src/avm1/runtime.rs).
namespace LyN::FIRe::ActionScript {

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
    u32 instanceCounter_ = 1;
};

}  // namespace LyN::FIRe::ActionScript
