#include <algorithm>

#include "obj/game_object.h"
#include "snd/slib/system.h"
#include "snd/slib/system_state.h"

// SLib's propagation: the keyed probes (docs/formats/sound.md, Field cutoff and propagation, "The keyed probes"). A sound
// that follows an object (slib::ai's InstanceOwnerSet, every kit's start: the instance's vt+0x2C -> 0x5D01C0) does not
// run a probe of its own: it takes the cutoff of the probe of (object, bone), one probe for all the sounds of that
// object, which sits at the object, steps like any other (0x5CE550) and outlives its last sound by a grace time. Zombies
// are objects that follow their voices, steps and cloth, so what a wall does to one of them is decided once.
namespace snd {

namespace {
constexpr size_t kMaxKeyed = 0x40;  // 0x5CFC50: 0x3F < the count (+0xCC) evicts
}

size_t System::keyedGraceCount() const {
    return size_t(std::count_if(keyed_.begin(), keyed_.end(), [](const KeyedProbe& k) { return k.graced; }));
}

bool System::probeFollowsKeyed(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && std::any_of(inst->sets.begin(), inst->sets.end(), [](const SetPlay& sp) { return sp.probeObject != nullptr; });
}

// 0x5CFC50: the keyed probe of (object, bone) counted one more, made when there is none. At 0x40 live ones the one on
// the grace list with the least time left is freed (0x5CEE90), none: refused, and the set keeps its own probe.
bool System::keyedAcquire(const void* object, u32 bone, zd_OBJRef* ref) {
    for (KeyedProbe& k : keyed_) {
        if (k.object != object || k.bone != bone) continue;
        if (++k.refs == 1) k.graced = false;  // taken back from the grace list (0x5CFF50)
        return true;
    }
    if (!keyedMakeRoom()) return false;
    KeyedProbe k;
    k.object = object;
    k.bone = bone;
    k.ref = ref;
    k.probe = Propagation::Probe{};  // the reset, 0x5E7860
    k.refs = 1;
    if (const obj::GameObject* o = obj::GameObject::resolve(ref)) k.position = o->zd_PosGet();
    keyed_.push_back(k);
    return true;
}

// The room for one more keyed probe (0x5CFC50, 0x5CD200): at 0x40 live ones the one on the grace list with the least
// time left is freed (0x5CEE90); false when there is none to free.
bool System::keyedMakeRoom() {
    if (keyed_.size() < kMaxKeyed) return true;
    auto least = keyed_.end();
    for (auto it = keyed_.begin(); it != keyed_.end(); ++it)
        if (it->graced && (least == keyed_.end() || it->grace < least->grace)) least = it;
    if (least == keyed_.end()) return false;
    keyed_.erase(least);
    return true;
}

// 0x5CD200 (slib::ai vt+0x150, 0xC33640 while SLib's propagation exists): a keyed probe of (object, bone) made on the
// grace list at once, with nobody following it: it sits at the object, steps like any other, and goes when its grace
// time (+0x94) runs out unless a set follows it first (keyedAcquire then takes it back off the list, 0x5CFF50). Nothing
// when the object already has one (0x5CF5F0), when no room can be made, or when the grace list is full (0x5CF550).
// [I] A bone other than 0xFF (a position through the skeleton, 0x5CD8E0) is not made, as keyedFollow keeps its own probe.
void System::keyedWarm(const void* object, u32 bone, zd_OBJRef* ref) {
    if (!object || bone != 0xFF) return;
    for (const KeyedProbe& k : keyed_)
        if (k.object == object && k.bone == bone) return;
    if (!keyedMakeRoom()) return;
    if (keyedGraceCount() >= propagation_.config().keyedGraceMax) return;
    KeyedProbe k;
    k.object = object;
    k.bone = bone;
    k.ref = ref;
    k.probe = Propagation::Probe{};  // the reset, 0x5E7860
    k.refs = 0;                      // +0x1FC := 0: nobody follows it yet
    k.graced = true;
    k.grace = propagation_.config().keyedGrace;
    if (const obj::GameObject* o = obj::GameObject::resolve(ref)) k.position = o->zd_PosGet();
    keyed_.push_back(k);
}

// 0x5D06E0: a set let go of the probe. The last one's puts it on the grace list (up to `keyedGraceMax` of them,
// `keyedGrace` seconds), where it keeps stepping so that a new sound of the object finds it warm; when the time is
// out the same call frees it (the count goes under 0, 0x5CD310's loop), and so does a full grace list at once.
void System::keyedRelease(const void* object, u32 bone) {
    const auto it = std::find_if(keyed_.begin(), keyed_.end(),
                                 [&](const KeyedProbe& k) { return k.object == object && k.bone == bone; });
    if (it == keyed_.end()) return;
    if (--it->refs == 0) {
        if (keyedGraceCount() < propagation_.config().keyedGraceMax) {  // 0x5CF550
            it->graced = true;
            it->grace = propagation_.config().keyedGrace;
            return;
        }
    } else if (it->refs > 0) {
        return;
    }
    keyed_.erase(it);
}

// 0x5D01C0: the set's probe follows the keyed probe of (object, bone), or, with none, runs its own again
void System::keyedFollow(SetPlay& sp, const void* object, u32 bone, zd_OBJRef* ref) {
    const void* oldObject = sp.probeObject;
    const u32 oldBone = sp.probeBone;
    sp.probeObject = object;
    sp.probeBone = bone;
    // [I] A bone's position (0x5CD8E0 through the skeleton) isn't mirrored: such a set keeps its own probe
    const bool wanted = object && bone == 0xFF;
    if (!oldObject) {
        if (!wanted) {
            sp.probeObject = nullptr;
            sp.probeBone = 0xFF;
            return;
        }
        if (keyedAcquire(object, bone, ref)) {
            // the cutoff the keyed probe has, at once (0x5D01C0 copies +0x1D0)
            for (const KeyedProbe& k : keyed_)
                if (k.object == object && k.bone == bone) sp.propagation.cutoff = k.probe.cutoff;
            return;
        }
    } else {
        keyedRelease(oldObject, oldBone);
        if (wanted && keyedAcquire(object, bone, ref)) return;
    }
    sp.probeObject = nullptr;
    sp.probeBone = 0xFF;
}

// 0x5D01C0 for each of the instance's sets that has a probe
void System::followObject(InstanceId id, const void* object, zd_OBJRef* ref, u32 bone, bool position) {
    Instance* inst = find(id);
    if (!inst) return;
    for (SetPlay& sp : inst->sets) {
        if (!sp.propagationRegistered || sp.finished) continue;
        keyedFollow(sp, position ? object : nullptr, position ? bone : 0xFF, ref);
    }
}

// 0x5D0630: the instance's probe is released, a keyed one let go of (the probe's own state goes with the set)
void System::probeLetGo(SetPlay& sp) {
    if (!sp.probeObject) return;
    keyedRelease(sp.probeObject, sp.probeBone);
    sp.probeObject = nullptr;
    sp.probeBone = 0xFF;
}

// 0x5D00C0 (from the object's death event, 0x5E6C10): the object's keyed probes freed (0x5CEE90); the sets that
// followed them go back to probes of their own, with the cutoff they had
void System::keyedDestroyObject(const void* object) {
    bool any = false;
    for (const KeyedProbe& k : keyed_) any = any || k.object == object;
    if (!any) return;
    for (auto& inst : instances_)
        for (SetPlay& sp : inst->sets)
            if (sp.probeObject == object) {
                sp.probeObject = nullptr;
                sp.probeBone = 0xFF;
            }
    keyed_.erase(std::remove_if(keyed_.begin(), keyed_.end(), [&](const KeyedProbe& k) { return k.object == object; }),
                 keyed_.end());
}

// The keyed probes' part of 0x5CD310: each one at its object steps, the sets that follow one take its cutoff, and the
// grace list counts down (a probe whose time is out is let go of once more, which frees it)
void System::keyedStep(f32 dt) {
    for (KeyedProbe& k : keyed_) {
        // 0x5CD8E0: the object's position (bone 0xFF); an object that is gone leaves the probe where it was
        if (const obj::GameObject* o = obj::GameObject::resolve(k.ref)) k.position = o->zd_PosGet();
        propagation_.step(k.probe, listener_.position, k.position, dt);
    }
    for (auto& inst : instances_) {
        if (inst->ended) continue;
        for (SetPlay& sp : inst->sets) {
            if (!sp.probeObject || sp.finished) continue;
            for (const KeyedProbe& k : keyed_)
                if (k.object == sp.probeObject && k.bone == sp.probeBone) sp.propagation.cutoff = k.probe.cutoff;
        }
    }
    for (size_t i = 0; i < keyed_.size();) {
        KeyedProbe& k = keyed_[i];
        if (k.graced) {
            k.grace -= dt;
            if (k.grace <= 0.0f) {
                keyed_.erase(keyed_.begin() + long(i));
                continue;
            }
        }
        ++i;
    }
}

}  // namespace snd
