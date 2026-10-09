#pragma once

#include <cstddef>
#include <vector>

#include "abi/handles.h"

// "Physics Zde World" (the physics library's world 1) as the zones' queries need it: the run-time
// zones whose body is in it, and the overlap pairs its sweep-and-prune keeps between their bodies
// (the reference's pairs at +0x6C, count +0x70, that 0x7752E0 walks). [I] The physics library isn't
// implemented: the world is the list of the zone modifiers in the engine's world, a body is in it
// while its zone is active (0x75E3B0's rule), and two bodies are paired while their collision
// groups pass the pair filter (the layer's group, 0x75E5D0, and the groups' rules: a zone pairs
// only with zones of its own layer, 1 to 3, and a layer-4 zone with none) and their world boxes
// overlap (the sweep-and-prune's boxes, [I] the bodies' bounding boxes, inclusive), in the zones'
// order. The COBs' and DYNs' references, which share the sweep-and-prune in the exe, aren't in it.
namespace zde {

class Modifier;

class World {
public:
    // A zone modifier in the engine's world (its enterWorld) / gone
    static void add(Modifier* zone);
    static void remove(Modifier* zone);

    // 0x7752E0 (ZDE_OverlapSnPBvBvGetAllObj's, without the point test or the modifiers' list): the
    // objects whose bodies `zone`'s body is paired with, each once, at most `max` (none when the
    // zone isn't active), of an active object (0x602FE0: [I] control flag 0x400 and not 0x20000000,
    // deviations.md #5) that passes the world's object and modifier filters (wor/query_filters.h)
    static size_t overlapObjects(const Modifier& zone, zd_OBJ** out, size_t max);
    // 0x7752E0 with its point test (ZDE_OverlapSnPBvPosGetAllObj's): the same objects, only those whose
    // position (the transform's translation, +0x74 +0x80) the zone's shape holds (its body vt+0x94)
    static size_t overlapObjectsAt(const Modifier& zone, zd_OBJ** out, size_t max);
    // 0x7752E0 with its last argument set (ZDE_OverlapSnPBvBvGetAllMdf's): the same pairs, each
    // paired zone modifier once (the pair's vt+0x20) rather than its object
    static size_t overlapModifiers(const Modifier& zone, zd_MDF** out, size_t max);

private:
    static std::vector<Modifier*>& zones();
    // 0x7752E0's walk: each paired zone that passes the tests, in the zones' order
    template <typename F>
    static void pairs(const Modifier& zone, F f);
};

}  // namespace zde
