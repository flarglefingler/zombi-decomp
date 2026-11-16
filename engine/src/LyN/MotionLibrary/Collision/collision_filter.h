#pragma once

#include "Gear/Core/Types.h"

// 0x88B750: whether two blocks of masks (a proxy's ORs or a shape entry's: group bit, rules, local
// group bit, local rules) let their bodies collide (docs/formats/motion_library.md 8.2). Two bodies
// of different entities need a group in the other's rules; of one entity, their local groups and
// rules too, or those alone when `localOnly` (never set).
namespace LyN::MotionLibrary {

struct FilterMasks {
    u64 group = 0, rules = 0;
    u32 localGroup = 0, localRules = 0;
};

inline bool collisionFilter(const FilterMasks& a, const FilterMasks& b, bool sameEntity, bool localOnly) {
    const bool grp = (a.rules & b.group) != 0 || (b.rules & a.group) != 0;
    const bool loc = (a.localGroup & b.localRules) != 0 || (a.localRules & b.localGroup) != 0;
    if (!sameEntity) return grp;
    if (localOnly) return loc;

    return grp && loc;
}

}  // namespace LyN::MotionLibrary
