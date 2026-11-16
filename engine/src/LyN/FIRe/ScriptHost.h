#pragma once

#include <span>

#include "Gear/Core/Types.h"

// What a timeline asks of the ActionScript of the player it runs in (docs/formats/fire.md 8.5;
// as::TimelineScripts implements it). A player without scripts (the static views of stages 1-2)
// gives its clips none, and their timelines only place and remove.
namespace LyN::FIRe {

class DisplayObject;
class MovieClip;

class ScriptHost {
public:
    virtual ~ScriptHost() = default;

    // A display object was made (by a timeline, a script or the player for its root): its script
    // object, with its symbol's registered class as prototype
    virtual void created(DisplayObject& d) = 0;

    // A clip a timeline placed: its registered class's constructor queued (before the frame's
    // actions, Flash's construct bucket)
    virtual void queueConstructor(MovieClip& clip) = 0;

    // A clip enters its first frame: its load event (onLoad) queued
    virtual void loaded(MovieClip& clip) = 0;

    // A display object leaves the display list (RemoveObject, a goto, removeMovieClip): its
    // unload event (onUnload), its script object detached
    virtual void removing(DisplayObject& d) = 0;

    // A frame's DoAction: queued
    virtual void frameScript(MovieClip& clip, std::span<const u8> code) = 0;

    // A frame's DoInitAction: run once per sprite, before the frame's other tags
    virtual void initAction(MovieClip& clip, u16 spriteId, std::span<const u8> code) = 0;

    // A clip is destroyed
    virtual void destroyed(MovieClip& clip) = 0;
};

}  // namespace LyN::FIRe
