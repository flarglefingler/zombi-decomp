#include <algorithm>

#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SLib/System/SystemState.h"
#include "Objects/GameObject.h"

// SLibSystemProbes (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   SystemObjects.cpp                  (no class of its own)
//   SystemKeyedProbes.cpp              (no class of its own)

namespace LyN::Sound {

void System::trackObject(InstanceId id, const void* object) {
    // The instance's vt+0x2C (slib::ai's InstanceOwnerSet 0xC32AF0, the kits' start 0x6E0D70): the object it follows
    // is its +0x84 (the other arguments, the objects its position and orientation follow, are the caller's moving it)
    if (Instance* inst = find(id)) inst->trackedObject = object;
}

bool System::stopRequested(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && inst->stopping;
}

u32 System::instancePauseFlags(InstanceId id) const {
    u32 flags = 0;
    if (const Instance* inst = find(id))
        for (const SetPlay& sp : inst->sets) flags |= sp.pauseFlags;
    return flags;
}

// 0xC31AA0's cases 0xE .. 0x12, which the object system sends (0x630A10 before it hands the change to the modifiers,
// 0x6311A0 / 0x6CDCF0 for the deletion) with the object: 0x5E6C10, 0x5E6EA0, 0x5E7340, 0x5E7110 and 0x5E7570, each
// walking the four instance lists (here all the instances) for the ones whose +0x84 is that object. The flag bits are
// the set's (the resource's +0xA, us_Flags): 0x100 / 0x200 / 0x400 for the deactivation of the object by its apply
// control, 0x800 / 0x1000 by its sector. [I] An instance flagged 0x4000000 (+4: which no instance here is) is left alone.
void System::objectEvent(ObjectEvent code, const void* object) {
    if (!object) return;
    if (code == ObjectEvent::Destroyed) keyedDestroyObject(object);  // 0x5E6C10 -> 0x5D00C0
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (inst.ended || inst.trackedObject != object) continue;
        bool stopRequested = false;
        for (SetPlay& sp : inst.sets) {
            if (!sp.set || sp.finished) continue;
            const u16 flags = sp.set->flags;
            switch (code) {
                case ObjectEvent::Destroyed:  // 0x5E69D0 ..: the follow is dropped; flag 0x100 stops the sound
                    if (flags & 0x100) stopRequested = true;
                    break;
                case ObjectEvent::Deactivated:  // 0x5E6DA0 ..
                    if (flags & 0x400)
                        pauseFlagsSet(sp, 0x200);
                    else if (flags & 0x200)
                        stopRequested = true;

                    break;
                case ObjectEvent::Activated:  // 0x5E7260 ..
                    if (flags & 0x400) pauseFlagsClear(sp, 0x200);
                    break;
                case ObjectEvent::SectorInactive:  // 0x5E7010 ..
                    if (flags & 0x1000)
                        pauseFlagsSet(sp, 0x400);
                    else if (flags & 0x800)
                        stopRequested = true;

                    break;
                case ObjectEvent::SectorActive:  // 0x5E7490 ..
                    if (flags & 0x1000) pauseFlagsClear(sp, 0x400);
                    break;
            }
        }

        if (code == ObjectEvent::Destroyed) inst.trackedObject = nullptr;
        if (stopRequested) stop(inst.id);
    }
}

// SLib's propagation: the keyed probes (docs/formats/sound.md, Field cutoff and propagation, "The keyed probes"). A sound
// that follows an object (slib::ai's InstanceOwnerSet, every kit's start: the instance's vt+0x2C -> 0x5D01C0) does not
// run a probe of its own: it takes the cutoff of the probe of (object, bone), one probe for all the sounds of that
// object, which sits at the object (or its bone), steps like any other (0x5CE550) and outlives its last sound by a
// grace time. Zombies are objects that follow their voices (by the neck), steps and cloth, so what a wall does to one of
// them is decided once.
namespace {
constexpr size_t kMaxKeyed = 0x40;  // 0x5CFC50: 0x3F < the count (+0xCC) evicts
}

System::KeyedProbe* System::keyedFind(const void* object, u32 bone) {
    for (auto& k : keyed_)
        if (k->object == object && k->bone == bone) return k.get();  // 0x5CF5F0
    return nullptr;
}

size_t System::keyedGraceCount() const { return grace_.size(); }

bool System::keyedGraced(const void* object, u32 bone) const {
    return std::any_of(grace_.begin(), grace_.end(),
                       [&](const GraceEntry& g) { return g.object == object && g.bone == bone; });
}

bool System::probeFollowsKeyed(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && std::any_of(inst->sets.begin(), inst->sets.end(),
                               [](const SetPlay& sp) { return sp.propagation.keyObject != nullptr; });
}

// 0x5CF550: onto the grace list for `keyedGrace` seconds, refused when `keyedGraceMax` are on it already
bool System::graceAdd(const void* object, u32 bone) {
    if (grace_.size() >= propagation_.config().keyedGraceMax) return false;
    grace_.push_back({object, bone, propagation_.config().keyedGrace});
    return true;
}

// 0x5CFF50
void System::graceRemove(const void* object, u32 bone) {
    const auto it = std::find_if(grace_.begin(), grace_.end(),
                                 [&](const GraceEntry& g) { return g.object == object && g.bone == bone; });
    if (it != grace_.end()) grace_.erase(it);
}

// 0x5CFC50 and 0x5CD200 make room the same way: at 0x40 live probes the one on the grace list with the least time left
// (the first of them, in the list's order) is freed (0x5CEE90); with none on it there is no room
bool System::keyedMakeRoom() {
    if (keyed_.size() < kMaxKeyed) return true;
    const GraceEntry* least = nullptr;
    f32 time = 1e+07f;
    for (const GraceEntry& g : grace_)
        if (g.time < time) {
            least = &g;
            time = g.time;
        }
    if (!least) return false;
    const GraceEntry entry = *least;
    keyedFree(entry.object, entry.bone);

    return true;
}

// The probe made at the object (the reset, 0x5E7860, then 0x5CD8E0 for its place, its perceived point the same), put on
// the list of the probes that step (0x5CF4D0), held by `refs` sets
System::KeyedProbe& System::keyedMake(const void* object, u32 bone, OBJRef* ref, i32 refs) {
    auto k = std::make_unique<KeyedProbe>();
    k->object = object;
    k->bone = bone;
    k->ref = ref;
    k->refs = refs;
    objectPoint(ref, bone, k->probe.source);
    k->probe.perceived = k->probe.source;
    probes_.push_back(&k->probe);
    keyed_.push_back(std::move(k));

    return *keyed_.back();
}

// 0x5CFC50: the keyed probe of (object, bone) counted one more, made when there is none. At 0x40 live ones the one on
// the grace list with the least time left is freed (0x5CEE90), none: refused, and the set keeps its own probe.
bool System::keyedAcquire(const void* object, u32 bone, OBJRef* ref) {
    if (KeyedProbe* k = keyedFind(object, bone)) {
        if (++k->refs == 1) graceRemove(object, bone);  // taken back from the grace list (0x5CFF50)
        return true;
    }

    if (!keyedMakeRoom()) return false;
    keyedMake(object, bone, ref, 1);
    return true;
}

// 0xC33640 -> 0x5CD200 (slib::ai vt+0x150; the DLL's door shake, once per door, passes bone 0xFF): the keyed probe of
// (object, bone) made with no sound holding it (its count 0, +0x1FC), straight onto the grace list (0x5CF550, which
// refuses when that list is full), where the first sound that follows the object takes it back already stepping. Done
// when the probe exists. [I] (T326) The exe does it only while SLib's environment part (+0x181C) exists and registers
// the object for SLib's events (0x5E6700); here the part always exists and every object's death event reaches
// keyedDestroyObject, which frees the probe.
void System::keyedWarm(const void* object, u32 bone, OBJRef* ref) {
    if (keyedFind(object, bone)) return;  // 0x5CF5F0
    if (!keyedMakeRoom()) return;
    if (!graceAdd(object, bone)) return;  // 0x5CF550
    keyedMake(object, bone, ref, 0);
}

// 0x5CEE90: the probe freed. The sets that followed it step again, in the order they were on the followers' list, and
// its grace entry, its place on the list of the probes that step and its query holder go.
void System::keyedFree(const void* object, u32 bone) {
    const auto it = std::find_if(keyed_.begin(), keyed_.end(),
                                 [&](const auto& k) { return k->object == object && k->bone == bone; });
    if (it == keyed_.end()) return;
    for (auto f = followers_.begin(); f != followers_.end();) {
        if ((*f)->keyObject == object && (*f)->keyBone == bone) {
            (*f)->keyObject = nullptr;
            (*f)->keyBone = 0xFF;
            probes_.push_back(*f);
            f = followers_.erase(f);
        } else {
            ++f;
        }
    }

    graceRemove(object, bone);
    probeStepsOff(&(*it)->probe);
    propagation_.release((*it)->probe);
    keyed_.erase(it);
}

// 0x5D06E0: a set let go of the probe. The last one's puts it on the grace list (up to `keyedGraceMax` of them,
// `keyedGrace` seconds), where it keeps stepping so that a new sound of the object finds it warm; when the time is
// out the same call frees it (the count goes under 0, 0x5CD310's loop), and so does a full grace list at once.
void System::keyedRelease(const void* object, u32 bone) {
    KeyedProbe* k = keyedFind(object, bone);
    if (!k) return;
    if (--k->refs == 0) {
        if (graceAdd(object, bone)) return;  // 0x5CF550
    } else if (k->refs > 0) {
        return;
    }

    keyedFree(object, bone);
}

// 0x5CFE20: a probe off the list of those that step. A leader's followers lose it (their leader pointers, +0x1E0, are
// cleared); [I] the exe leaves the leader list as it was, so that a freed leader may still be looked at until the next
// draw, which would read a probe the pool may have reused: here it leaves the list too.
void System::probeStepsOff(Propagation::Probe* probe) {
    if (probe->leading) {
        for (Propagation::Probe* q : probes_)
            if (q->leader == probe) q->leader = nullptr;
        for (Propagation::Probe* q : followers_)
            if (q->leader == probe) q->leader = nullptr;
        probeListRemove(probe, leaders_);
        probe->leading = false;
    }

    probeListRemove(probe, probes_);
}

void System::probeListRemove(Propagation::Probe* probe, std::vector<Propagation::Probe*>& list) {
    list.erase(std::remove(list.begin(), list.end(), probe), list.end());
}

// 0x5D01C0 (from 0x5C82B0 when the instance's position object or bone changes, and 0x5C8370 with none): the set's
// probe follows the keyed probe of (object, bone), none: runs its own again. A follower leaves the list of the
// probes that step for the followers' list and takes the keyed probe's place (plus its own offset) and cutoff.
void System::keyedFollow(SetPlay& sp, const void* object, u32 bone, OBJRef* ref) {
    Propagation::Probe& p = sp.propagation;
    const void* oldObject = p.keyObject;
    const u32 oldBone = p.keyBone;

    p.keyObject = object;
    p.keyBone = bone;
    if (!oldObject) {
        if (!object) {
            p.keyObject = nullptr;
            p.keyBone = 0xFF;
            return;
        }

        if (keyedAcquire(object, bone, ref)) {
            followers_.push_back(&p);  // 0x5CF510
            probeStepsOff(&p);         // 0x5CFE20
            if (const KeyedProbe* k = keyedFind(object, bone)) {
                p.perceived = k->probe.perceived + (p.source - k->probe.source);
                p.cutoff = k->probe.cutoff;  // the cutoff the keyed probe has, at once (0x5D01C0 copies +0x1D0)
            }

            return;
        }
    } else {
        keyedRelease(oldObject, oldBone);
        if (object && keyedAcquire(object, bone, ref)) return;
        probeListRemove(&p, followers_);  // 0x5CFEF0
        probes_.push_back(&p);            // 0x5CF4D0
    }

    p.keyObject = nullptr;
    p.keyBone = 0xFF;
}

// slib::ai's InstanceOwnerSet and every kit's start (the instance's vt+0x2C, 0x5C82B0): the instance's position follows the
// object's bone. A set that has a probe (the instance's flag 0x80000, which only a started instance has: a follow that
// comes before the start joins none) takes the keyed probe of the object and bone when they differ from what the instance
// followed; the position object and bone are the instance's from then on (0x5D5700).
void System::followObject(InstanceId id, const void* object, OBJRef* ref, u32 bone, bool position) {
    Instance* inst = find(id);
    if (!inst) return;
    const void* wantedObject = position ? object : nullptr;
    const u32 wantedBone = position ? bone : 0xFF;
    if (wantedObject != inst->positionObject || wantedBone != inst->positionBone)
        for (SetPlay& sp : inst->sets)
            if (sp.probeListed) keyedFollow(sp, wantedObject, wantedBone, ref);
    inst->positionObject = wantedObject;
    inst->positionBone = wantedBone;
}

// 0x5D0630 (the set instance's release, 0x5C72C9 / 0x5C74E8): its probe goes, a keyed one is let go of
void System::probeRelease(SetPlay& sp) {
    if (!sp.probeListed) return;
    Propagation::Probe& p = sp.propagation;
    if (!p.keyObject) {
        probeStepsOff(&p);
    } else {
        keyedRelease(p.keyObject, p.keyBone);
        probeListRemove(&p, followers_);
        p.keyObject = nullptr;
        p.keyBone = 0xFF;
    }

    propagation_.release(p);
    sp.probeListed = false;
    --instanceProbes_;
}

// 0x5D00C0 (from the object's death event, 0x5E6C10): the object's keyed probes freed (0x5CEE90); the sets that
// followed them step on their own again, with the cutoff they had. [I] The exe frees a probe that one set follows without
// giving that set back its own (0x5CEE90 does so only for a count still over 0 after the free); here every follower
// does, as the sets of an object that is gone are stopped or let go of by its event too.
void System::keyedDestroyObject(const void* object) {
    for (;;) {
        const auto it = std::find_if(keyed_.begin(), keyed_.end(), [&](const auto& k) { return k->object == object; });
        if (it == keyed_.end()) return;
        keyedFree((*it)->object, (*it)->bone);
    }
}

}  // namespace LyN::Sound
