#include <algorithm>

#include "Objects/GameObject.h"
#include "Objects/modifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/system.h"
#include "Sound/SLib/System/SystemState.h"

// SLib's propagation update (0x5CD310, docs/formats/sound.md, Field cutoff and propagation): the probes' places taken, the
// probes that step themselves stepped (or, following a leader, moved by it), the followers of a keyed probe given its place
// and cutoff, the leaders drawn every few seconds and the grace list counted down.
namespace LyN::Sound {

// The position a set instance has (+0x3C, 0x5D5CE0): once the filter insert gave it a probe (the instance's flag
// 0x80000) the probe's perceived point (0x5CF260), else the instance's own
Gear::Vec3 System::soundPosition(const Instance& inst, const SetPlay& sp) const {
    return sp.probeListed ? sp.propagation.perceived : inst.params.position;
}

// 0x5CD8E0: where an object is, or its bone: bone 0xFF the object's position (the transform block's +0x80); another the
// translation of that bone's world matrix when the object has a skeleton modifier (the first of class 6 that applies,
// 0x6338D0) that knows the bone (0x635660, 0x6379F0). False, and `out` left as it was, otherwise.
bool System::objectPoint(OBJRef* ref, u32 bone, Gear::Vec3& out) const {
    const LyN::Objects::GameObject* object = LyN::Objects::GameObject::resolve(ref);
    if (!object) return false;
    if (bone == 0xFF) {
        out = object->posGet();
        return true;
    }

    LyN::Skeleton::Modifier* skeleton = nullptr;
    for (size_t i = 0; LyN::Objects::Modifier* m = object->modifier(LyN::Skeleton::kComponent, i); i++) {
        if (m->applied()) {
            skeleton = static_cast<LyN::Skeleton::Modifier*>(m);
            break;
        }
    }

    if (!skeleton || skeleton->skeleton().find(bone) == -1) return false;
    const Gear::Mat4 g = object->matrix * skeleton->bone(bone);
    out = {g.at(0, 3), g.at(1, 3), g.at(2, 3)};
    return true;
}

// 0x5D0790: each instance probe's source is its instance's place and each keyed probe's its object's (or bone's), taken
// every update; a probe that has not completed a cycle is heard where its source is
void System::probeSources() {
    for (auto& inst : instances_) {
        if (inst->ended) continue;
        for (SetPlay& sp : inst->sets) {
            if (!sp.probeListed) continue;
            sp.propagation.source = inst->params.position;
            if (!sp.propagation.completed) sp.propagation.perceived = sp.propagation.source;
        }
    }

    for (auto& k : keyed_) {
        objectPoint(k->ref, k->bone, k->probe.source);
        if (!k->probe.completed) k->probe.perceived = k->probe.source;
    }
}

// 0x5CDCA0: every probe that steps is let go of its leader, the leader list emptied, and each one that has completed a
// cycle since it last followed (0x5CE550's state 6) draws a leader again, in the order of the list
void System::probeFollowers() {
    leaders_.clear();
    for (Propagation::Probe* p : probes_) {
        p->leader = nullptr;
        p->leading = false;
        if (p->completed && !p->fresh) propagation_.join(*p, leaders_);
    }
}

void System::propagationUpdate(f32 dt) {
    if (instanceProbes_ == 0 && keyed_.empty()) return;  // 0x5CD310's first test: no probe, no step, no timers
    probeSources();

    // The listener (0x5CD310: its object's position, the environment listener, plus the config's height)
    Gear::Vec3 listener = listener_.position;
    listener.z += propagation_.config().listenerHeight;

    // The probes that step: those without a leader step themselves, those with one are moved by it
    for (Propagation::Probe* p : probes_) {
        if (!p->leader)
            propagation_.step(*p, listener, dt, leaders_);
        else
            propagation_.follow(*p, *p->leader, dt);
    }

    // The followers of a keyed probe sit where it does, plus their own offset from its source, and share its cutoff
    for (Propagation::Probe* f : followers_) {
        const KeyedProbe* k = keyedFind(f->keyObject, f->keyBone);
        if (!k) continue;
        f->perceived = k->probe.perceived + (f->source - k->probe.source);
        f->cutoff = k->probe.cutoff;
    }

    leaderTimer_ -= dt;
    if (leaderTimer_ <= 0.0f) {
        leaderTimer_ = propagation_.config().followInterval;
        probeFollowers();
    }

    // The grace list: a probe whose time is out is let go of once more, which frees it
    for (size_t i = 0; i < grace_.size();) {
        const f32 left = grace_[i].time - dt;
        if (0.0f < left) {
            grace_[i].time = left;
            ++i;
            continue;
        }

        const GraceEntry entry = grace_[i];
        grace_.erase(grace_.begin() + long(i));
        keyedRelease(entry.object, entry.bone);
    }
}

}  // namespace LyN::Sound
