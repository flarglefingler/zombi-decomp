#include "Sound/SLib/System/system.h"
#include "Sound/SLib/System/SystemState.h"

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

}  // namespace LyN::Sound
