#pragma once

#include "Gear/Types.h"

// CollisionFilter (header): whether two blocks of masks let their bodies collide (0x88B750). Apart from the narrowphase
// (Narrowphase.h) the broadphase's walks use it (the groups' rules filter of a query, 0x90F2B0, KdTree.h).
// Was: collision_filter.h, then part of Narrowphase.h.
// Specified in docs/formats/motion_library.md 8.2.

namespace LyN::MotionLibrary {

// A block of masks: a proxy's ORs or a shape entry's (group bit, rules, local group bit, local rules)
struct FilterMasks {
    u64 group = 0;
    u64 rules = 0;
    u32 localGroup = 0;
    u32 localRules = 0;
};

// 0x88B750: whether two blocks of masks (a proxy's ORs or a shape entry's: group bit, rules, local
// group bit, local rules) let their bodies collide (docs/formats/motion_library.md 8.2). Two bodies
// of different entities need a group in the other's rules; of one entity, their local groups and
// rules too, or those alone when `localOnly` (never set).
inline bool collisionFilter(const FilterMasks& a, const FilterMasks& b, bool sameEntity, bool localOnly) {
    const bool groupsAllow = (a.rules & b.group) != 0 || (b.rules & a.group) != 0;
    const bool localGroupsAllow = (a.localGroup & b.localRules) != 0 || (a.localRules & b.localGroup) != 0;
    if (!sameEntity) return groupsAllow;
    if (localOnly) return localGroupsAllow;

    return groupsAllow && localGroupsAllow;
}

}  // namespace LyN::MotionLibrary
