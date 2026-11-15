#include "rabbids/state_machine.h"

#include <algorithm>

namespace rabbids {

void zd_StateMachine::stateAdd(i32 id, i32 parent, Delegate enter, Delegate exit, Delegate update) {
    State s;
    s.id = id;
    s.parent = parent;
    s.enter = std::move(enter);
    s.exit = std::move(exit);
    s.update = std::move(update);
    states_[id] = std::move(s);
    if (parent < 0)
        root_ = id;
    else
        states_[parent].children.push_back(id);
}

void zd_StateMachine::transitionAdd(i32 from, i32 to, i32 event, Guard guard, Delegate action) {
    states_[from].transitions.push_back({event, to, std::move(guard), std::move(action)});
}

bool zd_StateMachine::active(i32 id) const { return std::find(active_.begin(), active_.end(), id) != active_.end(); }

void zd_StateMachine::start() {
    // 0x10014660: the root and its default children (the first, 0x10014060) entered
    if (started_ || root_ < 0) return;
    started_ = true;
    for (i32 s = root_;;) {
        active_.push_back(s);
        if (states_[s].enter) states_[s].enter(0.0f);
        if (states_[s].children.empty()) break;
        s = states_[s].children.front();
    }
}

bool zd_StateMachine::perform(i32 to, f32 dt, const Delegate& action) {
    // 0x10013890. A target that is the leaf or one of its active ancestors: its action only (the
    // next transition is tried)
    if (active(to)) {
        if (action) action(dt);
        return false;
    }

    // The common ancestor: the deepest active state above the target
    std::vector<i32> path;  // the target and its parents, the target first
    for (i32 s = to; s >= 0; s = states_[s].parent) path.push_back(s);
    i32 common = -1;
    for (i32 s : path)
        if (active(s)) {
            common = s;
            break;
        }
    transitioned_ = true;

    // Exits from the leaf up to the common ancestor (not included)
    while (!active_.empty() && active_.back() != common) {
        const i32 s = active_.back();
        active_.pop_back();
        if (states_[s].exit) states_[s].exit(dt);
    }

    // The action (0x100136F0)
    if (action) action(dt);

    // Enters from below the ancestor down to the target, then its default children
    std::vector<i32> down;
    for (i32 s : path) {
        if (s == common) break;
        down.push_back(s);
    }

    std::reverse(down.begin(), down.end());
    for (i32 c = states_[to].children.empty() ? -1 : states_[to].children.front(); c >= 0;
         c = states_[c].children.empty() ? -1 : states_[c].children.front())
        down.push_back(c);
    for (i32 s : down) {
        active_.push_back(s);
        if (states_[s].enter) states_[s].enter(dt);
    }

    return true;
}

void zd_StateMachine::process(i32 event, f32 dt) {
    // 0x100142A0 (the array's order: root first); 0x100137C0 per state
    event_ = event;
    for (size_t i = 0; i < active_.size(); i++) {
        const i32 s = active_[i];
        for (const State::Transition& t : states_[s].transitions) {
            if (t.event != event) continue;
            if (t.guard && !t.guard()) continue;
            if (perform(t.to, dt, t.action)) return;
        }
    }
}

void zd_StateMachine::drain() {
    // 0x10014560
    while (!queue_.empty()) {
        const Queued q = queue_.front();
        queue_.erase(queue_.begin());
        process(q.event, q.dt);
    }
}

void zd_StateMachine::dispatch(i32 event) {
    // 0x100144F0
    if (!started_) return;
    if (busy_) {
        queue_.push_back({event, 0.0f});
        return;
    }

    busy_ = true;
    process(event, 0.0f);
    drain();
    busy_ = false;
}

void zd_StateMachine::reset() {
    // 0x100147A0 -> 0x10013890(2): the exits from the leaf up (the current state +0 walked up its
    // parents), the active list emptied, the machine stopped (+0x24); then the queue (+0x1C) emptied
    if (!started_) return;
    while (!active_.empty()) {
        const i32 s = active_.back();
        active_.pop_back();
        if (states_[s].exit) states_[s].exit(0.0f);
    }

    started_ = false;
    queue_.clear();
}

void zd_StateMachine::tick(f32 dt) {
    // 0x10014800
    transitioned_ = false;
    if (started_) {
        if (busy_) {
            queue_.push_back({kTick, dt});
        } else {
            busy_ = true;
            process(kTick, dt);
            drain();
            busy_ = false;
        }
    }

    if (transitioned_) return;  // a tick transition: no updates
    for (size_t i = 0; i < active_.size(); i++) {
        if (transitioned_) return;  // an earlier update made a transition
        const i32 s = active_[i];
        if (states_[s].update) states_[s].update(dt);
    }
}

}  // namespace rabbids
