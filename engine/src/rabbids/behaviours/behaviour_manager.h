#pragma once

#include <list>
#include <memory>
#include <string>
#include <vector>

#include "rabbids/behaviours/behaviour.h"

// The behaviour manager of a rabbids::Entity (the actor's +0x320, 0x24 bytes, constructor
// 0x1025D480): a channel mask and four lists of records, pending (+4), running (+0xC), suspended
// (+0x14) and ended (+0x1C). A start schedules a record and decides at once what it displaces
// (0x1025D770 / 0x1025D880); the manager's update (0x1025DE30, after the controller each frame)
// carries it out in four passes. docs/player.md, Behaviours.
namespace rabbids {

class zd_BehaviourHandle;

// A record (0x18 bytes): the behaviour, its flags, the handles that refer to it.
struct zd_BehaviourRecord {
    // The flags: the state (1 pending, 2 running, 4 ended), the outcome (0x10 succeeded, 0x20
    // failed, 0x40 aborted), 0x100 asked to stop (its update gets abort), 0x200 killed, 0x400
    // resumed, 0x800 resumable.
    enum : u32 {
        kPending = 1,
        kRunning = 2,
        kEnded = 4,
        kSucceeded = 0x10,
        kFailed = 0x20,
        kAborted = 0x40,
        kStopRequested = 0x100,
        kKill = 0x200,
        kResumed = 0x400,
        kResumable = 0x800,
    };

    std::unique_ptr<zd_Behaviour> behaviour;  // +0
    u32 flags = 0;                            // +4
    std::vector<zd_BehaviourHandle*> handles;  // +0xC: the handles that hold it (its count)
};

// A handle on a record (the null record's queries all say no). 0x100942F0 assigns, 0x10024360
// releases.
class zd_BehaviourHandle {
public:
    zd_BehaviourHandle() = default;
    ~zd_BehaviourHandle() { release(); }
    zd_BehaviourHandle(const zd_BehaviourHandle&) = delete;
    zd_BehaviourHandle& operator=(const zd_BehaviourHandle&) = delete;

    void assign(zd_BehaviourRecord* record);
    void release();
    zd_BehaviourRecord* record() const { return record_; }
    bool null() const { return record_ == nullptr; }

    // 0x1025D660: ended (flags & 7 == 4)
    bool ended() const { return record_ && (record_->flags & 7u) == zd_BehaviourRecord::kEnded; }

    // 0x1025D620: its update returned 1 (flags & 0x70 == 0x10)
    bool succeeded() const { return record_ && (record_->flags & 0x70u) == zd_BehaviourRecord::kSucceeded; }

    // 0x1025D5E0: it failed (flags & 0x70 == 0x20)
    bool failed() const { return record_ && (record_->flags & 0x70u) == zd_BehaviourRecord::kFailed; }

    // 0x1025D5A0: it was aborted (flags & 0x70 == 0x40)
    bool aborted() const { return record_ && (record_->flags & 0x70u) == zd_BehaviourRecord::kAborted; }

    // 0x1025DC70 (through 0x10097990): the behaviour killed (0x200), with `clearResumable` not to be
    // resumed (0x800 cleared); nothing on the null record
    void kill(bool clearResumable) {
        if (!record_) return;
        if (clearResumable) record_->flags &= ~u32(zd_BehaviourRecord::kResumable);
        record_->flags |= zd_BehaviourRecord::kKill;
    }

    // 0x1025D6A0: ended, and not aborted to resume
    bool endedForGood() const {
        if (!ended()) return false;
        return (record_->flags & 0x70u) != zd_BehaviourRecord::kAborted ||
               (record_->flags & zd_BehaviourRecord::kResumable) == 0;
    }

private:
    friend class zd_BehaviourManager;
    zd_BehaviourRecord* record_ = nullptr;
};

class zd_BehaviourManager {
public:
    zd_BehaviourManager() = default;
    ~zd_BehaviourManager();  // 0x1025DCB0: every behaviour deleted, the handles nulled

    // 0x1025DE10: the channel mask (the actor's vt+0x104 sets 0xBF); the pending and running
    // behaviours using a channel that's taken out are killed
    void maskSet(u32 mask);
    u32 mask() const { return mask_; }

    // 0x1025DB70: the pending and running behaviours using one of the channels killed (0x200)
    void kill(u32 channels);

    // 0x1025DA60 (from the actor's CanDo, 0x10255190, with a slot of its table): a behaviour may
    // start: its channels are in the mask, and every conflicting pending or running one has a lower
    // priority (or the same, with `force`), every conflicting suspended resumable one a lower one
    bool canDo(i32 priority, u32 channels, u32 blocked, bool force) const;

    // 0x1025DA10: a behaviour of `id` is pending, running or suspended
    bool isRunning(i32 id) const;

    // 0x1025D940: the first record of `id` (pending, running, suspended), null when none
    zd_BehaviourRecord* first(i32 id) const;

    // 0x1025D940 then 0x1025D730: the first record of `id` (pending, running, suspended) is pending
    bool pendingNow(i32 id) const;

    // 0x1025D770: the record scheduled (pending; resumable or not), what it conflicts with flagged
    // (0x1025D830 / 0x1025D880), `handle` on it
    void schedule(zd_BehaviourHandle& handle, std::unique_ptr<zd_Behaviour> behaviour, bool resumable);

    // 0x1025DE30: the four passes, ended, suspended, running, pending
    void update(f32 dt);

    // 0x1025DA00: the records in the four lists (a corpse is cheap only with its death alone)
    size_t count() const { return ended_.size() + suspended_.size() + running_.size() + pending_.size(); }

    // Tools: the ids of the pending, running and suspended behaviours ("12 3C 34p")
    std::string text() const;

private:
    using List = std::list<zd_BehaviourRecord*>;
    static i32 priorityOf(const zd_BehaviourRecord& r);
    static u32 channelsOf(const zd_BehaviourRecord& r);
    static u32 blockedOf(const zd_BehaviourRecord& r);
    static bool conflict(u32 ch1, u32 bl1, const zd_BehaviourRecord& r);
    void displace(zd_BehaviourRecord& n);                      // 0x1025D830
    void displaceOne(zd_BehaviourRecord& n, zd_BehaviourRecord& o);  // 0x1025D880

    // 0x1025E000: one update of a running record; true when it left the running list
    bool run(zd_BehaviourRecord* r, f32 dt, bool push);
    void retire(zd_BehaviourRecord* r);  // vt+0xC, then deleted without handles or kept in ended
    static void destroy(zd_BehaviourRecord* r);

    u32 mask_ = 0;      // +0
    List pending_;      // +4
    List running_;      // +0xC
    List suspended_;    // +0x14
    List ended_;        // +0x1C
};

}  // namespace rabbids
