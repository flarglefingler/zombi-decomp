#include "FIRe/ActionScript/TimelineScripts.h"

#include <vector>

#include "Gear/Logging/Log.h"
#include "FIRe/ActionScript/ActionQueue.h"
#include "FIRe/ActionScript/Activation.h"
#include "FIRe/ActionScript/ActionScriptRuntime.h"
#include "FIRe/ActionScript/StageObject.h"
#include "FIRe/Movie.h"
#include "FIRe/DisplayList/MovieClip.h"

namespace LyN::FIRe::ActionScript {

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

}  // namespace LyN::FIRe::ActionScript
