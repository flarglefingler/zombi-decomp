#pragma once

#include <cstddef>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"
#include "Abi/Handles.h"

// Zone (header): World.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Zone.h                            (no class of its own)
//   ZoneWorld.h                       World

namespace LyN::Zones {

class Modifier;

}  // namespace LyN::Zones

namespace LyN::Math {
struct TrMatrix;
}

// ZDE zones (.zde, tag ZDE, version 7; object component class 19): a sphere or a box in the
// object's space, a phantom body of "Physics Zde World" that the gamecode tests points and
// objects against (ZDE_OverlapBvPos, ZDE_OverlapSnPBv*), sound kits test their activator against
// (SNK play mode 1), and scripts use as triggers. Loader 0x80B220; the runtime object is 0x1B0
// bytes (constructor 0x75C8A0). docs/formats/physics.md 3.3, A.4.
namespace LyN::Zones {

constexpr u32 kComponent = 19;

struct Zone {
    u32 headerFlags = 5;  // the modifier header's mu32_Flags: bit 0 applied from the load, bit 2 rendered (0x63EBC0)
    u8 layer = 1;  // +0x30: the lowest set bit of the bitfield's low byte (above 4: 1)
    u8 shape = 0xFF;  // +0x32: 0 sphere, 1..3 box (0x75DBD0)
    u8 flags = 1;  // +0x34: 1 the object's scale not applied [I], 2 disabled, 8 applied (active)
    u8 byte35 = 1;  // +0x35 (version 4 and up)
    u32 designFlags = 0;  // +0x3C m_designFlagsInit, the custom bits' start (+0x38)
    u32 configIndex = 0;  // m_configIndex, read and discarded on PC (default.cfg's ZDE_Config_*)

    // The shape (+0x44): a sphere's centre and radius (0x548850), or a box's corners around its
    // centre (0x548740: t_Min, t_Max relative to t_Center)
    Gear::Vec3 center;  // t_Center
    f32 radius = 0;  // sphere
    Gear::Vec3 min, max;  // box
    bool affectsNavmesh = false;  // +0x1AC m_doesAffectNavmesh: such a zone never enters the physics world

    // Whether a world-space point is inside the zone carried by an object at `objectWorld` (its
    // body's point test, vt+0x94). The body's shape (0x75EC10, 0x75E6E0): a sphere of the radius
    // at the centre; a box of half-extents (max − min) / 2 at centre + (min + max) / 2. [I] The
    // body sits at the object's matrix, scaled by it unless flag 1 is set; the library's test is
    // taken as inclusive.
    bool contains(const Gear::Mat4& objectWorld, Gear::Vec3 point) const;

    // 0x775940: a point of the zone in the world for three draws of [0, 1) (physics/zde/zone_point.cpp): a sphere's
    // by angles and a fraction of its radius, a box's between its two corners, through the object's matrix. The sound
    // kits' localizer mode 1 places a sound at one (0x6E0D70).
    Gear::Vec3 randomPoint(const Gear::Mat4& objectWorld, Gear::Vec3 draw) const;
    Gear::Vec3 randomPoint(const LyN::Math::TrMatrix& block,
                           Gear::Vec3 draw) const;  // from the object's transform block

    // ZDE_GlobalPosGet (0x75CFA0): the shape's centre (0x75D090: t_Center for both shapes) through
    // the object's matrix (0x75CEA0's: with its scale unless flag 1 is set, as `contains`)
    Gear::Vec3 worldCenter(const Gear::Mat4& objectWorld) const;

    // ZDE_SizeGet (0x75D390): a sphere's radius; a box's largest extent (max − min), unscaled; 0
    // without a shape
    f32 size() const;
};

// Reads a .zde (0x80B220). Throws core::LoadError.
Zone parse(const LyN::Resource::Resource& resource);

}  // namespace LyN::Zones

namespace LyN::Zones {

// The zones' overlap queries (ZDE_OverlapSnPBv*, 0x7752E0): the pairs the physics library's step made for
// the zone's body in "Physics Zde World" (docs/formats/physics.md 3.3). Each zone is an entity of its own
// there (Zones/ZoneModifier.h); the step after the frame's object pass pairs the keyframed phantom bodies by their
// shapes' overlap (the library's broadphase and narrow phase, [motion_library.md](../../../../docs/formats/
// motion_library.md) 8.5), and the post-frame remakes each zone's overlap reports (0x799780). The queries
// read them as they stand: the pairs of the last step, however the objects have moved since.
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
