#pragma once

#include <functional>
#include <map>
#include <vector>

#include "Gear/Math/Math.h"

// The gamecode's hierarchical state machine (the controllers' machine, 0x18 bytes, constructor
// 0x100134A0; its states 0x10013500, vtable 0x1031B064; its transitions 0x10013F90): states with a
// parent and enter / exit / update delegates, transitions on events with guards. The active states
// form a chain from the root to a leaf. Each tick (0x10014800) sends event 2 to the active states,
// root first; when it makes no transition, each active state is updated, root to leaf, until an
// update makes one. A transition may carry an action, run between the exits and the enters, or
// alone when its target is already active (0x10013890). docs/player.md, The controller;
// docs/gameplay/zombies.md 4.2.
namespace Rabbids {

class StateMachine {
public:
    using Delegate = std::function<void(f32 dt)>;
    using Guard = std::function<bool()>;
    static constexpr i32 kTick = 2;  // the tick's event (0x1031B074, its data the dt)

    // 0x10013500: a state under `parent` (−1 for the root); a child makes its parent a non-leaf,
    // its first child its default
    void stateAdd(i32 id, i32 parent, Delegate enter = {}, Delegate exit = {}, Delegate update = {});

    // 0x10013F00: a transition from `from` to `to` on `event`, tried in the order added; its
    // action (the transition's delegate) runs between the exits and the enters
    void transitionAdd(i32 from, i32 to, i32 event, Guard guard = {}, Delegate action = {});

    // 0x10014660: the root entered, then its default children down to a leaf
    void start();

    // 0x10014800
    void tick(f32 dt);

    // 0x100144F0: an event processed now (queued while one is being processed)
    void dispatch(i32 event);

    // 0x100144C0 -> 0x10014440: an event queued (when started), processed by the next drain: the
    // next tick's, after its own event, or a dispatch's
    void post(i32 event) {
        if (started_) queue_.push_back({event, 0.0f});
    }

    // 0x100147A0: when started, every active state exited, leaf first (0x10013890 with the target
    // id 2), and the machine stopped (start() runs it again); the queued events dropped
    void reset();

    // The context's +0x24: started and not reset since (0x1014E5A0 gates its tick on it)
    bool started() const { return started_; }
    bool active(i32 id) const;
    i32 leaf() const { return active_.empty() ? -1 : active_.back(); }

    // 0x10013B30: started, and the current (leaf) state is `id`
    bool currentIs(i32 id) const { return started_ && leaf() == id; }

    // The event being processed: what the enter, exit and update delegates and the actions get
    // with their dt in the DLL (the event object; the punch state's enter reads its id, 0x100B8640)
    i32 event() const { return event_; }

    // The active states, root first (tools)
    const std::vector<i32>& activeStates() const { return active_; }

private:
    struct State {
        i32 id = -1;
        i32 parent = -1;
        std::vector<i32> children;
        Delegate enter;
        Delegate exit;
        Delegate update;

        struct Transition {
            i32 event = 0;
            i32 to = -1;
            Guard guard;
            Delegate action;
        };

        std::vector<Transition> transitions;
    };

    // 0x100142A0: the active states tried root first, the first one that transitions stops it
    void process(i32 event, f32 dt);

    // 0x10013890: a transition to `to` with its action; false when `to` is active (then only the
    // action runs)
    bool perform(i32 to, f32 dt, const Delegate& action);
    void drain();  // 0x10014560

    std::map<i32, State> states_;
    i32 root_ = -1;
    std::vector<i32> active_;  // the context's +8, root first
    struct Queued {
        i32 event;
        f32 dt;
    };

    std::vector<Queued> queue_;  // the context's +0x18
    bool started_ = false;       // +0x24
    bool busy_ = false;          // +0x25
    bool transitioned_ = false;  // the machine's +0x14
    i32 event_ = 0;              // the event being processed
};

}  // namespace Rabbids
