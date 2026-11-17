#pragma once

#include <cstddef>

#include "Abi/Handles.h"

// The zones' overlap queries (ZDE_OverlapSnPBv*, 0x7752E0): the pairs the physics library's step made for
// the zone's body in "Physics Zde World" (docs/formats/physics.md 3.3). Each zone is an entity of its own
// there (Zones/ZoneModifier.h); the step after the frame's object pass pairs the keyframed phantom bodies by their
// shapes' overlap (the library's broadphase and narrow phase, [motion_library.md](../../../../docs/formats/
// motion_library.md) 8.5), and the post-frame remakes each zone's overlap reports (0x799780). The queries
// read them as they stand: the pairs of the last step, however the objects have moved since.
namespace LyN::Zones {

class Modifier;

class World {
public:
    // 0x7752E0 (ZDE_OverlapSnPBvBvGetAllObj's, without the point test or the modifiers' list): the
    // objects whose bodies `zone`'s body is paired with, each once, at most `max` (none when the
    // zone isn't active), of an active object (0x602FE0: [I] control flag 0x400 and not 0x20000000,
    // deviations.md #5) that passes the world's object and modifier filters (World/WorldNatives.h)
    static size_t overlapObjects(const Modifier& zone, OBJ** out, size_t max);

    // 0x7752E0 with its point test (ZDE_OverlapSnPBvPosGetAllObj's): the same objects, only those whose
    // position (the transform's translation, +0x74 +0x80) the zone's shape holds (its body vt+0x94)
    static size_t overlapObjectsAt(const Modifier& zone, OBJ** out, size_t max);

    // 0x7752E0 with its last argument set (ZDE_OverlapSnPBvBvGetAllMdf's): the same pairs, each
    // paired zone modifier once (the pair's vt+0x20) rather than its object
    static size_t overlapModifiers(const Modifier& zone, MDF** out, size_t max);

private:
    // 0x7752E0's walk: each of the zone body's overlap reports (+0x6C, count +0x70) but those of state 3 (the
    // other body was deactivated) whose object passes the tests, in the reports' order; `f` returns false
    // to stop
    template <typename F>
    static void pairs(const Modifier& zone, F f);
};

}  // namespace LyN::Zones
