#include "rabbids/behaviour_manager.h"

#include <algorithm>
#include <cstdio>

#include "rabbids/behaviour_table.h"

namespace rabbids {

namespace {
// Each pass walks its list with 0x1025E120: the next node read after the call, the node unlinked
// when the call returns true (records appended to the walked list are reached in the same pass)
template <typename F>
void walk(std::list<zd_BehaviourRecord*>& list, F f) {
    for (auto it = list.begin(); it != list.end();) {
        const bool remove = f(*it);
        auto next = std::next(it);
        if (remove) list.erase(it);
        it = next;
    }
}
}  // namespace

void zd_BehaviourHandle::assign(zd_BehaviourRecord* record) {
    // 0x100942F0: the old one released, the new one registered
    if (record == record_) return;
    release();
    record_ = record;
    if (record_) record_->handles.push_back(this);
}

void zd_BehaviourHandle::release() {
    // 0x10024360: swapped out of the record's list
    if (!record_) return;
    auto& h = record_->handles;
    auto it = std::find(h.begin(), h.end(), this);
    if (it != h.end()) {
        *it = h.back();
        h.pop_back();
    }
    record_ = nullptr;
}

zd_BehaviourManager::~zd_BehaviourManager() {
    // 0x1025DCB0
    for (List* l : {&pending_, &running_, &suspended_, &ended_}) {
        for (zd_BehaviourRecord* r : *l) {
            for (zd_BehaviourHandle* h : r->handles) h->record_ = nullptr;
            r->handles.clear();
            delete r;
        }
        l->clear();
    }
}

i32 zd_BehaviourManager::priorityOf(const zd_BehaviourRecord& r) {
    const zd_BehaviourSlot* s = zd_BehaviourSlotGet(r.behaviour->id());  // vt+0x24
    return s ? s->priority : 0;
}
u32 zd_BehaviourManager::channelsOf(const zd_BehaviourRecord& r) {
    const zd_BehaviourSlot* s = zd_BehaviourSlotGet(r.behaviour->id());  // vt+0x28
    return s ? s->channels : 0;
}
u32 zd_BehaviourManager::blockedOf(const zd_BehaviourRecord& r) {
    const zd_BehaviourSlot* s = zd_BehaviourSlotGet(r.behaviour->id());  // vt+0x2C
    return s ? s->blocked : 0;
}

bool zd_BehaviourManager::conflict(u32 ch, u32 bl, const zd_BehaviourRecord& r) {
    return (channelsOf(r) & bl) != 0 || (blockedOf(r) & ch) != 0;
}

void zd_BehaviourManager::maskSet(u32 mask) {
    // 0x1025DE10 (-> 0x1025DB70 for the channels taken out)
    const u32 removed = mask_ & ~mask;
    mask_ = mask;
    if (removed == 0) return;
    kill(removed);
}

void zd_BehaviourManager::kill(u32 channels) {
    // 0x1025DB70: the pending (+4) and running (+0xC) records whose behaviour's channels (vt+0x28)
    // share one (through a handle the loop takes on each and lets go: no lasting change)
    for (List* l : {&pending_, &running_})
        for (zd_BehaviourRecord* r : *l)
            if (channelsOf(*r) & channels) r->flags |= zd_BehaviourRecord::kKill;
}

bool zd_BehaviourManager::canDo(i32 id, bool force) const {
    // 0x10255190: false without a slot
    const zd_BehaviourSlot* s = zd_BehaviourSlotGet(id);
    if (!s) return false;
    return canDo(s->priority, s->channels, s->blocked, force);
}

bool zd_BehaviourManager::canDo(i32 priority, u32 channels, u32 blocked, bool force) const {
    // 0x1025DA60 (priorities compared unsigned)
    if ((mask_ & channels) != channels) return false;
    u32 p = u32(priority) + (force ? 1u : 0u);
    for (const List* l : {&pending_, &running_})
        for (const zd_BehaviourRecord* r : *l)
            if (conflict(channels, blocked, *r) && p <= u32(priorityOf(*r))) return false;
    if (!force) p += 1;
    for (const zd_BehaviourRecord* r : suspended_)
        if ((r->flags & zd_BehaviourRecord::kResumable) && conflict(channels, blocked, *r) && p <= u32(priorityOf(*r)))
            return false;
    return true;
}

bool zd_BehaviourManager::isRunning(i32 id) const {
    // 0x1025DA10
    for (const List* l : {&pending_, &running_, &suspended_})
        for (const zd_BehaviourRecord* r : *l)
            if (r->behaviour->id() == id) return true;
    return false;
}

zd_BehaviourRecord* zd_BehaviourManager::first(i32 id) const {
    for (const List* l : {&pending_, &running_, &suspended_})
        for (zd_BehaviourRecord* r : *l)
            if (r->behaviour->id() == id) return r;
    return nullptr;
}

bool zd_BehaviourManager::pendingNow(i32 id) const {
    for (const List* l : {&pending_, &running_, &suspended_})
        for (const zd_BehaviourRecord* r : *l)
            if (r->behaviour->id() == id) return (r->flags & 7u) == zd_BehaviourRecord::kPending;
    return false;
}

void zd_BehaviourManager::displaceOne(zd_BehaviourRecord& n, zd_BehaviourRecord& o) {
    // 0x1025D880
    if (&n == &o) return;
    if ((blockedOf(n) & channelsOf(o)) == 0 && (channelsOf(n) & blockedOf(o)) == 0) return;
    const u32 pn = u32(priorityOf(n)), po = u32(priorityOf(o));
    // A resumable newcomer cancels the other's resumption
    if (n.flags & zd_BehaviourRecord::kResumable) o.flags &= ~zd_BehaviourRecord::kResumable;
    if (o.flags & zd_BehaviourRecord::kKill) return;
    switch (o.flags & 7u) {
        case zd_BehaviourRecord::kPending:
            if (po <= pn)
                o.flags |= zd_BehaviourRecord::kKill;
            else
                n.flags |= zd_BehaviourRecord::kKill;
            break;
        case zd_BehaviourRecord::kRunning:
            if (po < pn)
                o.flags |= zd_BehaviourRecord::kKill;  // no further update: stopped with 3
            else if (po == pn)
                o.flags |= zd_BehaviourRecord::kStopRequested;  // its update gets abort
            else
                n.flags |= zd_BehaviourRecord::kKill;  // the newcomer dies before entering
            break;
        default: break;
    }
}

void zd_BehaviourManager::displace(zd_BehaviourRecord& n) {
    // 0x1025D830: against every pending, running and suspended record
    for (List* l : {&pending_, &running_, &suspended_})
        for (zd_BehaviourRecord* o : *l) displaceOne(n, *o);
}

void zd_BehaviourManager::schedule(zd_BehaviourHandle& handle, std::unique_ptr<zd_Behaviour> behaviour, bool resumable) {
    // 0x1025D770 (the behaviour's vt+8: nothing)
    auto* r = new zd_BehaviourRecord;
    r->behaviour = std::move(behaviour);
    r->flags = resumable ? (zd_BehaviourRecord::kPending | zd_BehaviourRecord::kResumable) : zd_BehaviourRecord::kPending;
    displace(*r);
    pending_.push_back(r);
    handle.assign(r);
}

void zd_BehaviourManager::destroy(zd_BehaviourRecord* r) {
    // The behaviour deleted (vt+0(1)), the handles nulled (0x1025D4E0: none left), the record freed
    for (zd_BehaviourHandle* h : r->handles) h->record_ = nullptr;
    delete r;
}

void zd_BehaviourManager::retire(zd_BehaviourRecord* r) {
    // vt+0xC (nothing), then deleted when nothing holds it, else kept in the ended list
    if (r->handles.empty())
        destroy(r);
    else
        ended_.push_back(r);
}

bool zd_BehaviourManager::run(zd_BehaviourRecord* r, f32 dt, bool push) {
    // 0x1025E000
    i32 result;
    if ((r->flags & zd_BehaviourRecord::kKill) == 0) {
        result = r->behaviour->update(dt, (r->flags & zd_BehaviourRecord::kStopRequested) != 0);  // vt+0x14
        if (result == zd_Behaviour::kRunning) {
            if (push) running_.push_back(r);
            return false;
        }
    } else {
        result = zd_Behaviour::kAborted;
    }
    r->flags = (r->flags & ~3u) | zd_BehaviourRecord::kEnded;  // ended before its stop runs
    result = r->behaviour->stop(result);                         // vt+0x18
    u32 outcome = 0;
    if (result == 1) {
        outcome = zd_BehaviourRecord::kSucceeded;
        r->flags &= ~zd_BehaviourRecord::kResumable;
    } else if (result == 2) {
        outcome = zd_BehaviourRecord::kFailed;
        r->flags &= ~zd_BehaviourRecord::kResumable;
    } else if (result == 3) {
        outcome = zd_BehaviourRecord::kAborted;
    }
    r->flags |= outcome;
    if (r->flags & zd_BehaviourRecord::kResumable) {
        suspended_.push_back(r);  // aborted and resumable: waits to resume
        return true;
    }
    retire(r);
    return true;
}

void zd_BehaviourManager::update(f32 dt) {
    // 0x1025DE30
    // 1. Ended (0x1025DFA0): deleted once nothing holds them
    walk(ended_, [&](zd_BehaviourRecord* r) {
        if (!r->handles.empty()) return false;
        destroy(r);
        return true;
    });
    // 2. Suspended (0x1025DEB0): a resumable one back to pending when it may start again
    walk(suspended_, [&](zd_BehaviourRecord* r) {
        if (r->flags & zd_BehaviourRecord::kResumable) {
            if (!canDo(priorityOf(*r), channelsOf(*r), blockedOf(*r), false)) return false;
            r->flags = zd_BehaviourRecord::kPending | zd_BehaviourRecord::kResumed | zd_BehaviourRecord::kResumable;
            displace(*r);
            pending_.push_back(r);
            return true;
        }
        retire(r);
        return true;
    });
    // 3. Running (0x1025E000)
    walk(running_, [&](zd_BehaviourRecord* r) { return run(r, dt, false); });
    // 4. Pending (0x1025E190): entered and updated once, the same update, unless a running one
    // conflicts (it waits)
    walk(pending_, [&](zd_BehaviourRecord* r) {
        if (r->flags & zd_BehaviourRecord::kStopRequested) r->flags |= zd_BehaviourRecord::kKill;
        if (r->flags & zd_BehaviourRecord::kKill) {
            // Never entered: no stop, no exit
            r->flags = (r->flags & ~3u) | zd_BehaviourRecord::kEnded | zd_BehaviourRecord::kAborted;
            if (r->flags & zd_BehaviourRecord::kResumable)
                suspended_.push_back(r);
            else
                retire(r);
            return true;
        }
        const u32 ch = channelsOf(*r), bl = blockedOf(*r);
        for (const zd_BehaviourRecord* o : running_)
            if ((blockedOf(*o) & ch) != 0 || (channelsOf(*o) & bl) != 0) return false;
        r->behaviour->enter((r->flags & zd_BehaviourRecord::kResumed) != 0);  // vt+0x10
        r->flags = (r->flags & ~5u) | zd_BehaviourRecord::kRunning;
        run(r, dt, true);
        return true;
    });
}

std::string zd_BehaviourManager::text() const {
    std::string s;
    auto add = [&](const zd_BehaviourRecord* r, const char* suffix) {
        char b[16];
        std::snprintf(b, sizeof b, "%s%02X%s", s.empty() ? "" : " ", unsigned(r->behaviour->id()), suffix);
        s += b;
    };
    for (const zd_BehaviourRecord* r : running_) add(r, "");
    for (const zd_BehaviourRecord* r : pending_) add(r, "p");
    for (const zd_BehaviourRecord* r : suspended_) add(r, "s");
    return s;
}

}  // namespace rabbids
