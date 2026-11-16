#include "Rabbids/Behaviours/BehaviourManager.h"

#include <algorithm>
#include <cstdio>

#include "Rabbids/Behaviours/Behaviour.h"

// BehaviourManager (source): the scheduler declared in BehaviourManager.h. Was behaviour_manager.cpp; the map only renamed
// it. The passes of `update` are the original's four (0x1025DE30).
namespace Rabbids {

namespace {
// The flag groups that a change of state clears: pending and running (a record that ends), pending and ended (a record
// that starts running)
constexpr u32 kPendingOrRunning = BehaviourRecord::kPending | BehaviourRecord::kRunning;
constexpr u32 kPendingOrEnded = BehaviourRecord::kPending | BehaviourRecord::kEnded;

// Each pass walks its list with 0x1025E120: the next node read after the call, the node unlinked
// when the call returns true (records appended to the walked list are reached in the same pass)
template <typename F>
void walk(std::list<BehaviourRecord*>& list, F visit) {
    for (auto it = list.begin(); it != list.end();) {
        const bool remove = visit(*it);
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
    auto& handles = record_->handles;
    auto it = std::find(handles.begin(), handles.end(), this);
    if (it != handles.end()) {
        *it = handles.back();
        handles.pop_back();
    }

    record_ = nullptr;
}

BehaviourManager::~BehaviourManager() {
    // 0x1025DCB0
    for (List* list : {&pending_, &running_, &suspended_, &ended_}) {
        for (BehaviourRecord* record : *list) {
            for (BehaviourHandle* handle : record->handles) handle->record_ = nullptr;
            record->handles.clear();
            delete record;
        }

        list->clear();
    }
}

i32 BehaviourManager::priorityOf(const BehaviourRecord& record) { return record.behaviour->priority(); }  // vt+0x24
u32 BehaviourManager::channelsOf(const BehaviourRecord& record) { return record.behaviour->channels(); }  // vt+0x28
u32 BehaviourManager::blockedOf(const BehaviourRecord& record) { return record.behaviour->blocked(); }    // vt+0x2C

bool BehaviourManager::conflict(u32 channels, u32 blocked, const BehaviourRecord& record) {
    return (channelsOf(record) & blocked) != 0 || (blockedOf(record) & channels) != 0;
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
    for (List* list : {&pending_, &running_}) {
        for (BehaviourRecord* record : *list) {
            if (channelsOf(*record) & channels) record->flags |= BehaviourRecord::kKill;
        }
    }
}

bool BehaviourManager::canDo(i32 priority, u32 channels, u32 blocked, bool force) const {
    // 0x1025DA60 (priorities compared unsigned)
    if ((mask_ & channels) != channels) return false;
    u32 wanted = u32(priority) + (force ? 1u : 0u);

    for (const List* list : {&pending_, &running_}) {
        for (const BehaviourRecord* record : *list) {
            if (conflict(channels, blocked, *record) && wanted <= u32(priorityOf(*record))) return false;
        }
    }

    if (!force) wanted += 1;

    for (const BehaviourRecord* record : suspended_) {
        if ((record->flags & BehaviourRecord::kResumable) && conflict(channels, blocked, *record) &&
            wanted <= u32(priorityOf(*record)))
            return false;
    }

    return true;
}

bool BehaviourManager::isRunning(i32 id) const {
    // 0x1025DA10
    for (const List* list : {&pending_, &running_, &suspended_}) {
        for (const BehaviourRecord* record : *list) {
            if (record->behaviour->id() == id) return true;
        }
    }

    return false;
}

BehaviourRecord* BehaviourManager::first(i32 id) const {
    for (const List* list : {&pending_, &running_, &suspended_}) {
        for (BehaviourRecord* record : *list) {
            if (record->behaviour->id() == id) return record;
        }
    }

    return nullptr;
}

bool BehaviourManager::pendingNow(i32 id) const {
    for (const List* list : {&pending_, &running_, &suspended_}) {
        for (const BehaviourRecord* record : *list) {
            if (record->behaviour->id() == id)
                return (record->flags & BehaviourRecord::kStateMask) == BehaviourRecord::kPending;
        }
    }

    return false;
}

void BehaviourManager::displaceOne(BehaviourRecord& newcomer, BehaviourRecord& other) {
    // 0x1025D880
    if (&newcomer == &other) return;
    if ((blockedOf(newcomer) & channelsOf(other)) == 0 && (channelsOf(newcomer) & blockedOf(other)) == 0) return;

    const u32 newcomerPriority = u32(priorityOf(newcomer));
    const u32 otherPriority = u32(priorityOf(other));

    // A resumable newcomer cancels the other's resumption
    if (newcomer.flags & BehaviourRecord::kResumable) other.flags &= ~BehaviourRecord::kResumable;
    if (other.flags & BehaviourRecord::kKill) return;

    switch (other.flags & BehaviourRecord::kStateMask) {
        case BehaviourRecord::kPending:
            if (otherPriority <= newcomerPriority)
                other.flags |= BehaviourRecord::kKill;
            else
                newcomer.flags |= BehaviourRecord::kKill;

            break;
        case BehaviourRecord::kRunning:
            if (otherPriority < newcomerPriority)
                other.flags |= BehaviourRecord::kKill;  // no further update: stopped with 3
            else if (otherPriority == newcomerPriority)
                other.flags |= BehaviourRecord::kStopRequested;  // its update gets abort
            else
                newcomer.flags |= BehaviourRecord::kKill;  // the newcomer dies before entering

            break;
        default:
            break;
    }
}

void BehaviourManager::displace(BehaviourRecord& newcomer) {
    // 0x1025D830: against every pending, running and suspended record
    for (List* list : {&pending_, &running_, &suspended_}) {
        for (BehaviourRecord* other : *list) displaceOne(newcomer, *other);
    }
}

void BehaviourManager::schedule(BehaviourHandle& handle, std::unique_ptr<Behaviour> behaviour, bool resumable) {
    // 0x1025D770 (the behaviour's vt+8: nothing)
    auto* record = new BehaviourRecord;
    record->behaviour = std::move(behaviour);
    record->flags = resumable ? (BehaviourRecord::kPending | BehaviourRecord::kResumable) : BehaviourRecord::kPending;
    displace(*record);
    pending_.push_back(record);
    handle.assign(record);
}

void BehaviourManager::destroy(BehaviourRecord* record) {
    // The behaviour deleted (vt+0(1)), the handles nulled (0x1025D4E0: none left), the record freed
    for (BehaviourHandle* handle : record->handles) handle->record_ = nullptr;
    delete record;
}

void BehaviourManager::retire(BehaviourRecord* record) {
    // vt+0xC (nothing), then deleted when nothing holds it, else kept in the ended list
    if (record->handles.empty())
        destroy(record);
    else
        ended_.push_back(record);
}

bool BehaviourManager::run(BehaviourRecord* record, f32 dt, bool push) {
    // 0x1025E000
    i32 result;
    if ((record->flags & BehaviourRecord::kKill) == 0) {
        result = record->behaviour->update(dt, (record->flags & BehaviourRecord::kStopRequested) != 0);  // vt+0x14
        if (result == Behaviour::kRunning) {
            if (push) running_.push_back(record);

            return false;
        }
    } else {
        result = Behaviour::kAborted;
    }

    record->flags = (record->flags & ~kPendingOrRunning) | BehaviourRecord::kEnded;  // ended before its stop runs
    result = record->behaviour->stop(result);                                        // vt+0x18

    u32 outcome = 0;
    if (result == Behaviour::kDone) {
        outcome = BehaviourRecord::kSucceeded;
        record->flags &= ~BehaviourRecord::kResumable;
    } else if (result == Behaviour::kFailed) {
        outcome = BehaviourRecord::kFailed;
        record->flags &= ~BehaviourRecord::kResumable;
    } else if (result == Behaviour::kAborted) {
        outcome = BehaviourRecord::kAborted;
    }

    record->flags |= outcome;
    if (record->flags & BehaviourRecord::kResumable) {
        suspended_.push_back(record);  // aborted and resumable: waits to resume
        return true;
    }

    retire(record);
    return true;
}

void BehaviourManager::update(f32 dt) {
    // 0x1025DE30
    // 1. Ended (0x1025DFA0): deleted once nothing holds them
    walk(ended_, [&](BehaviourRecord* record) {
        if (!record->handles.empty()) return false;

        destroy(record);
        return true;
    });

    // 2. Suspended (0x1025DEB0): a resumable one back to pending when it may start again
    walk(suspended_, [&](BehaviourRecord* record) {
        if (record->flags & BehaviourRecord::kResumable) {
            if (!canDo(priorityOf(*record), channelsOf(*record), blockedOf(*record), false)) return false;

            record->flags = BehaviourRecord::kPending | BehaviourRecord::kResumed | BehaviourRecord::kResumable;
            displace(*record);
            pending_.push_back(record);

            return true;
        }

        retire(record);
        return true;
    });

    // 3. Running (0x1025E000)
    walk(running_, [&](BehaviourRecord* record) { return run(record, dt, false); });

    // 4. Pending (0x1025E190): entered and updated once, the same update, unless a running one
    // conflicts (it waits)
    walk(pending_, [&](BehaviourRecord* record) {
        if (record->flags & BehaviourRecord::kStopRequested) record->flags |= BehaviourRecord::kKill;

        if (record->flags & BehaviourRecord::kKill) {
            // Never entered: no stop, no exit
            record->flags = (record->flags & ~kPendingOrRunning) | BehaviourRecord::kEnded | BehaviourRecord::kAborted;
            if (record->flags & BehaviourRecord::kResumable)
                suspended_.push_back(record);
            else
                retire(record);

            return true;
        }

        const u32 channels = channelsOf(*record);
        const u32 blocked = blockedOf(*record);
        for (const BehaviourRecord* running : running_) {
            if ((blockedOf(*running) & channels) != 0 || (channelsOf(*running) & blocked) != 0) return false;
        }

        record->behaviour->enter((record->flags & BehaviourRecord::kResumed) != 0);  // vt+0x10
        record->flags = (record->flags & ~kPendingOrEnded) | BehaviourRecord::kRunning;
        run(record, dt, true);

        return true;
    });
}

std::string BehaviourManager::text() const {
    std::string text;
    auto add = [&](const BehaviourRecord* record, const char* suffix) {
        char buffer[16];
        std::snprintf(buffer, sizeof buffer, "%s%02X%s", text.empty() ? "" : " ", unsigned(record->behaviour->id()),
                      suffix);
        text += buffer;
    };

    for (const BehaviourRecord* record : running_) add(record, "");
    for (const BehaviourRecord* record : pending_) add(record, "p");
    for (const BehaviourRecord* record : suspended_) add(record, "s");

    return text;
}

}  // namespace Rabbids
