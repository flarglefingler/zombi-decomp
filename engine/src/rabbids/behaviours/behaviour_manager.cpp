#include "rabbids/behaviours/behaviour_manager.h"

#include <algorithm>
#include <cstdio>

#include "rabbids/behaviours/behaviour_table.h"

namespace rabbids {

namespace {
// Each pass walks its list with 0x1025E120: the next node read after the call, the node unlinked
// when the call returns true (records appended to the walked list are reached in the same pass)
template <typename F>
void walk(std::list<BehaviourRecord*>& list, F f) {
    for (auto it = list.begin(); it != list.end();) {
        const bool remove = f(*it);
        auto next = std::next(it);
        if (remove) list.erase(it);
        it = next;
    }
}
}  // namespace

void BehaviourHandle::assign(BehaviourRecord* record) {
    // 0x100942F0: the old one released, the new one registered
    if (record == record_) return;
    release();
    record_ = record;
    if (record_) record_->handles.push_back(this);
}

void BehaviourHandle::release() {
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

BehaviourManager::~BehaviourManager() {
    // 0x1025DCB0
    for (List* l : {&pending_, &running_, &suspended_, &ended_}) {
        for (BehaviourRecord* r : *l) {
            for (BehaviourHandle* h : r->handles) h->record_ = nullptr;
            r->handles.clear();
            delete r;
        }

        l->clear();
    }
}

i32 BehaviourManager::priorityOf(const BehaviourRecord& r) { return r.behaviour->priority(); }  // vt+0x24
u32 BehaviourManager::channelsOf(const BehaviourRecord& r) { return r.behaviour->channels(); }  // vt+0x28
u32 BehaviourManager::blockedOf(const BehaviourRecord& r) { return r.behaviour->blocked(); }    // vt+0x2C

bool BehaviourManager::conflict(u32 ch, u32 bl, const BehaviourRecord& r) {
    return (channelsOf(r) & bl) != 0 || (blockedOf(r) & ch) != 0;
}

void BehaviourManager::maskSet(u32 mask) {
    // 0x1025DE10 (-> 0x1025DB70 for the channels taken out)
    const u32 removed = mask_ & ~mask;
    mask_ = mask;
    if (removed == 0) return;
    kill(removed);
}

void BehaviourManager::kill(u32 channels) {
    // 0x1025DB70: the pending (+4) and running (+0xC) records whose behaviour's channels (vt+0x28)
    // share one (through a handle the loop takes on each and lets go: no lasting change)
    for (List* l : {&pending_, &running_})
        for (BehaviourRecord* r : *l)
            if (channelsOf(*r) & channels) r->flags |= BehaviourRecord::kKill;
}

bool BehaviourManager::canDo(i32 priority, u32 channels, u32 blocked, bool force) const {
    // 0x1025DA60 (priorities compared unsigned)
    if ((mask_ & channels) != channels) return false;
    u32 p = u32(priority) + (force ? 1u : 0u);
    for (const List* l : {&pending_, &running_})
        for (const BehaviourRecord* r : *l)
            if (conflict(channels, blocked, *r) && p <= u32(priorityOf(*r))) return false;
    if (!force) p += 1;
    for (const BehaviourRecord* r : suspended_)
        if ((r->flags & BehaviourRecord::kResumable) && conflict(channels, blocked, *r) && p <= u32(priorityOf(*r)))
            return false;

    return true;
}

bool BehaviourManager::isRunning(i32 id) const {
    // 0x1025DA10
    for (const List* l : {&pending_, &running_, &suspended_})
        for (const BehaviourRecord* r : *l)
            if (r->behaviour->id() == id) return true;

    return false;
}

BehaviourRecord* BehaviourManager::first(i32 id) const {
    for (const List* l : {&pending_, &running_, &suspended_})
        for (BehaviourRecord* r : *l)
            if (r->behaviour->id() == id) return r;
    return nullptr;
}

bool BehaviourManager::pendingNow(i32 id) const {
    for (const List* l : {&pending_, &running_, &suspended_})
        for (const BehaviourRecord* r : *l)
            if (r->behaviour->id() == id) return (r->flags & 7u) == BehaviourRecord::kPending;
    return false;
}

void BehaviourManager::displaceOne(BehaviourRecord& n, BehaviourRecord& o) {
    // 0x1025D880
    if (&n == &o) return;
    if ((blockedOf(n) & channelsOf(o)) == 0 && (channelsOf(n) & blockedOf(o)) == 0) return;
    const u32 pn = u32(priorityOf(n)), po = u32(priorityOf(o));

    // A resumable newcomer cancels the other's resumption
    if (n.flags & BehaviourRecord::kResumable) o.flags &= ~BehaviourRecord::kResumable;
    if (o.flags & BehaviourRecord::kKill) return;
    switch (o.flags & 7u) {
        case BehaviourRecord::kPending:
            if (po <= pn)
                o.flags |= BehaviourRecord::kKill;
            else
                n.flags |= BehaviourRecord::kKill;

            break;
        case BehaviourRecord::kRunning:
            if (po < pn)
                o.flags |= BehaviourRecord::kKill;  // no further update: stopped with 3
            else if (po == pn)
                o.flags |= BehaviourRecord::kStopRequested;  // its update gets abort
            else
                n.flags |= BehaviourRecord::kKill;  // the newcomer dies before entering

            break;
        default:
            break;
    }
}

void BehaviourManager::displace(BehaviourRecord& n) {
    // 0x1025D830: against every pending, running and suspended record
    for (List* l : {&pending_, &running_, &suspended_})
        for (BehaviourRecord* o : *l) displaceOne(n, *o);
}

void BehaviourManager::schedule(BehaviourHandle& handle, std::unique_ptr<Behaviour> behaviour, bool resumable) {
    // 0x1025D770 (the behaviour's vt+8: nothing)
    auto* r = new BehaviourRecord;
    r->behaviour = std::move(behaviour);
    r->flags = resumable ? (BehaviourRecord::kPending | BehaviourRecord::kResumable) : BehaviourRecord::kPending;
    displace(*r);
    pending_.push_back(r);
    handle.assign(r);
}

void BehaviourManager::destroy(BehaviourRecord* r) {
    // The behaviour deleted (vt+0(1)), the handles nulled (0x1025D4E0: none left), the record freed
    for (BehaviourHandle* h : r->handles) h->record_ = nullptr;
    delete r;
}

void BehaviourManager::retire(BehaviourRecord* r) {
    // vt+0xC (nothing), then deleted when nothing holds it, else kept in the ended list
    if (r->handles.empty())
        destroy(r);
    else
        ended_.push_back(r);
}

bool BehaviourManager::run(BehaviourRecord* r, f32 dt, bool push) {
    // 0x1025E000
    i32 result;
    if ((r->flags & BehaviourRecord::kKill) == 0) {
        result = r->behaviour->update(dt, (r->flags & BehaviourRecord::kStopRequested) != 0);  // vt+0x14
        if (result == Behaviour::kRunning) {
            if (push) running_.push_back(r);
            return false;
        }
    } else {
        result = Behaviour::kAborted;
    }

    r->flags = (r->flags & ~3u) | BehaviourRecord::kEnded;  // ended before its stop runs
    result = r->behaviour->stop(result);                         // vt+0x18
    u32 outcome = 0;
    if (result == 1) {
        outcome = BehaviourRecord::kSucceeded;
        r->flags &= ~BehaviourRecord::kResumable;
    } else if (result == 2) {
        outcome = BehaviourRecord::kFailed;
        r->flags &= ~BehaviourRecord::kResumable;
    } else if (result == 3) {
        outcome = BehaviourRecord::kAborted;
    }

    r->flags |= outcome;
    if (r->flags & BehaviourRecord::kResumable) {
        suspended_.push_back(r);  // aborted and resumable: waits to resume
        return true;
    }

    retire(r);
    return true;
}

void BehaviourManager::update(f32 dt) {
    // 0x1025DE30
    // 1. Ended (0x1025DFA0): deleted once nothing holds them
    walk(ended_, [&](BehaviourRecord* r) {
        if (!r->handles.empty()) return false;
        destroy(r);
        return true;
    });

    // 2. Suspended (0x1025DEB0): a resumable one back to pending when it may start again
    walk(suspended_, [&](BehaviourRecord* r) {
        if (r->flags & BehaviourRecord::kResumable) {
            if (!canDo(priorityOf(*r), channelsOf(*r), blockedOf(*r), false)) return false;
            r->flags = BehaviourRecord::kPending | BehaviourRecord::kResumed | BehaviourRecord::kResumable;
            displace(*r);
            pending_.push_back(r);

            return true;
        }

        retire(r);
        return true;
    });

    // 3. Running (0x1025E000)
    walk(running_, [&](BehaviourRecord* r) { return run(r, dt, false); });

    // 4. Pending (0x1025E190): entered and updated once, the same update, unless a running one
    // conflicts (it waits)
    walk(pending_, [&](BehaviourRecord* r) {
        if (r->flags & BehaviourRecord::kStopRequested) r->flags |= BehaviourRecord::kKill;
        if (r->flags & BehaviourRecord::kKill) {
            // Never entered: no stop, no exit
            r->flags = (r->flags & ~3u) | BehaviourRecord::kEnded | BehaviourRecord::kAborted;
            if (r->flags & BehaviourRecord::kResumable)
                suspended_.push_back(r);
            else
                retire(r);

            return true;
        }

        const u32 ch = channelsOf(*r), bl = blockedOf(*r);
        for (const BehaviourRecord* o : running_)
            if ((blockedOf(*o) & ch) != 0 || (channelsOf(*o) & bl) != 0) return false;
        r->behaviour->enter((r->flags & BehaviourRecord::kResumed) != 0);  // vt+0x10
        r->flags = (r->flags & ~5u) | BehaviourRecord::kRunning;
        run(r, dt, true);

        return true;
    });
}

std::string BehaviourManager::text() const {
    std::string s;
    auto add = [&](const BehaviourRecord* r, const char* suffix) {
        char b[16];
        std::snprintf(b, sizeof b, "%s%02X%s", s.empty() ? "" : " ", unsigned(r->behaviour->id()), suffix);
        s += b;
    };

    for (const BehaviourRecord* r : running_) add(r, "");
    for (const BehaviourRecord* r : pending_) add(r, "p");
    for (const BehaviourRecord* r : suspended_) add(r, "s");
    return s;
}

}  // namespace rabbids
