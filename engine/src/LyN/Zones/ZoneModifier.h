#pragma once

#include <array>
#include <memory>

#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"
#include "Zones/Zone.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// ZoneModifier (header): the ZDE zone modifier and the ZDE_* natives that read it.
//   Modifier   the ZDE modifier (component class 19, .zde): an object's zone at run time, with its phantom body in
//              the physics manager's "Physics Zde World" while the zone is active.
//   ZDE_*      the natives of the AI function table on ZDE modifiers: overlap queries, size, layer, custom bits
//              and the shape's positions.
// Was: modifier.h (the modifier), natives.h (the ZDE_* natives).
// Docs: docs/formats/physics.md 3.3 and A.4 (the .zde and the Zde world), docs/deviations.md T26 (the overlap pairs).

// Own forward declaration first, then the foreign ones, then the code block.
namespace LyN::Zones {
class Modifier;
}  // namespace LyN::Zones
namespace LyN::Motion {
class PhysicsEntity;
}  // namespace LyN::Motion

// The ZDE modifier (component class 19, .zde): an object's zone at run time (the exe's 0x1B0-byte
// object, constructor 0x75C8A0). Its phantom body, a keyframed rigid body with the zone's sphere or
// box (an entity of its own in the physics manager's "Physics Zde World", 0x75CC90), is in that world
// while the zone is active: not disabled (flag 2), applied (flag 8: its object's apply is on,
// 0x75CA50) and not a navmesh zone (0x75E3B0). The world's pre-frame carries the body to the object's
// transform (0x75E4E0), the library's step pairs it with the other zones' bodies and the gamecode's
// ZDE_* natives (Zones/ZoneModifier.h) read those pairs (Zones/Zone.h).
namespace LyN::Zones {

class Modifier final : public LyN::Objects::Modifier {
public:
    // The modifier's flag byte (+0x34, copied from the zone's flags): bit 1 is "the object's scale not applied"
    // [I] (Zones/Zone.h)
    static constexpr u8 kFlagDisabled = 2;  // the zone is switched off
    static constexpr u8 kFlagApplied = 8;   // the zone's apply is on (controlApply)

    // The shape type (+0x32, +0x33) of a modifier whose body has no shape yet: 0 is a sphere, 1 to 3 a box
    static constexpr u8 kShapeNone = 0xFF;

    // The floats 0x75E6E0 compares to see whether the shape needs fitting again (+0x68): the centre (3), then a
    // sphere's radius with zeros or a box's min (3) and max (3)
    static constexpr size_t kPlacedFloats = 9;

    // 0x63EBC0, the first thing of the modifier's init (0x75CB80): the apply flag from the header's bit 0
    // (the 208 zones whose files lack it, the resource spawners' among them, wait for
    // MDF_ControlApplySet), the render flag from its bit 2
    Modifier(Zone zone, u32 fileKey, u32 objectKey);
    Modifier(const Modifier& other);  // OBJ_Duplicate: the copy makes its own body when it enters its world
    ~Modifier() override;

    // Loads the .zde. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 zdeKey, u32 objectKey);

    // In the world: 0x75DB20, the init's last step: flag 8 follows the modifier's apply flag together
    // with its object's apply (+0x14 & 0x400), and its body goes in the Zde world (Zones/Zone.h) when
    // active. The object's init (0x632250) recomputes 0x400 from 0x8 (0x632BA0) and hands the change
    // to the modifiers (0x630A10 -> vt+0x9C); [I] the engine's objects keep their file's 0x400
    // (T20 (4)): the zone takes that bit as the change would have handed it.
    void enterWorld() override;
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    const Zone& zone() const { return zone_; }
    u8 flags() const { return flags_; }          // +0x34
    u32 customBits() const { return customBits_; }  // +0x38

    // ZDE_CustomBitsSet (0x809440): +0x38 |= set, then &= ~clear
    void customBitsSet(u32 set, u32 clear) { customBits_ = (customBits_ | set) & ~clear; }

    // ZDE_LayerSet (0x80A1C0): +0x30, then 0x75E5D0 (the body's shape moved to the layer's collision
    // group, which the Zde world's pairs go by)
    void layerSet(u8 layer);

    // 0x75E150 (ZDE_SizeSet): by the shape (+0x32): a sphere's radius (+0x44's +0xC) = size.x; a
    // box's (1..3) min (+0xC) and max (+0x18) = the centre −/+ size × 0.5; another nothing; then
    // its body's shape refitted (0x75E6E0)
    void sizeSet(Gear::Vec3 size);

    // 0x75E5D0: the body's collision group by the layer (+0x30): 1 → 8, 2 → 9, 3 → 10, 4 → 17, any
    // other → 8 (its shapes' group, and their rules from the groups' table, Motion/HitSurface.h)
    u32 collisionGroup() const {
        switch (zone_.layer) {
            case kLayer2:
                return kGroupLayer2;
            case kLayer3:
                return kGroupLayer3;
            case kLayer4:
                return kGroupLayer4;
            default:
                return kGroupLayer1;
        }
    }

    // ZDE_GlobalPosGet (0x809F00 -> 0x75CFA0): the shape's centre in the world
    Gear::Vec3 globalPos() const;

    // 0x75CA50: the object's apply switched on or off (flag 8), then the body in or out of its world
    void controlApply(bool on);

    // vt+0x9C (0x75CA50): with `flag`, only while the object applies (0x400); without, unless its
    // run-time flags (+0x18) have 0x10000: flag 8 follows `applies` (its body in or out of the Zde
    // world, 0x75E3B0)
    void applyChanged(bool applies, bool flag) override;

    // 0x775DE0: its body is in its world (0x75E3B0's rule)
    bool active() const { return !(flags_ & kFlagDisabled) && (flags_ & kFlagApplied) && !zone_.affectsNavmesh; }

    // ZDE_OverlapBvPos (0x80A610 -> 0x775D90): active, and the point inside the body (vt+0x94: the library's
    // test against the body where the last pre-frame left it)
    bool overlapPos(Gear::Vec3 point) const;

    // The zone's physics entity (0x75CC90, +0x40): null without a physics manager (the tools that don't run
    // MOTION) or before its object enters the world
    LyN::Motion::PhysicsEntity* entity() const { return entity_.get(); }

    // 0x75E4E0 (the Zde world's pre-frame, entity vt+8): the body carried to the object's transform when it
    // changed since the last time
    void prePhysics();

private:
    // The zone's layers (+0x30) the collision group goes by (0x75E5D0; a layer above 4 reads as 1), and the groups
    // 0x75E5D0 puts the body's shape in (Motion/HitSurface.h has their rules)
    static constexpr u8 kLayer2 = 2;
    static constexpr u8 kLayer3 = 3;
    static constexpr u8 kLayer4 = 4;
    static constexpr u32 kGroupLayer1 = 8;
    static constexpr u32 kGroupLayer2 = 9;
    static constexpr u32 kGroupLayer3 = 10;
    static constexpr u32 kGroupLayer4 = 17;

    void physicsCreate();   // 0x75CC90 and the shape's (0x75EC10)
    void shapeCreate();     // 0x75EC10: the library shape by the zone's shape (+0x32)
    void shapePlace();      // 0x75E6E0: its size and offset from the zone's data
    void groupApply();      // 0x75E5D0: its collision group and query flags from the layer
    void worldUpdate();     // 0x75E3B0: the body in its world when active, else out

    // 0x75CEA0: the transform block the body follows (the object's for a sphere or a box of shape 0 or 1; for
    // shapes 2 and 3 only its translation joins the block's, whose rotation stays the identity)
    Gear::Mat4 block() const;

    Zone zone_;
    u8 flags_ = 1;
    u32 customBits_ = 0;
    std::unique_ptr<LyN::Motion::PhysicsEntity> entity_;  // +0x40
    u8 shapeMade_ = kShapeNone;  // +0x33: the shape type the body's shape was made for
    u8 layerApplied_ = 0;    // +0x31: the layer its group was last set for

    // +0x68: the data 0x75E6E0 last fitted the shape to (the centre, the min or radius, the max)
    std::array<f32, kPlacedFloats> placed_{};
    Gear::Mat4 followed_ = Gear::Mat4::identity();  // +0x11C: the block the body was last carried to
};

}  // namespace LyN::Zones

namespace LyN::Zones {

// The ZDE_* natives of the AI function table (Abi/AiFunctionTable.h), on ZDE modifiers
// (Zones/ZoneModifier.h). A null or non-ZDE modifier reads as outside.
// 2406, 0x80A610 -> 0x775D90: the zone is active and the point is inside it (0 or 1; EDX cleared)
i64 ZDE_OverlapBvPos(MDF* zde, const Gear::Vec3* position);

// 2402, 0x80A9F0 -> 0x7752E0: the objects whose bodies the zone's body overlaps in the physics
// library's sweep-and-prune pairs (each once, of an active object, through the filters SCR_AddFilter
// queued, then cleared, 0x63C8C0), at most `max` into `out`; how many. [I] The pairs are the
// overlapping boxes of the zones' bodies (Zones/Zone.h, docs/deviations.md T26).
i64 ZDE_OverlapSnPBvBvGetAllObj(MDF* zde, OBJ** out, i64 max);

// 2401, 0x80ABF0 -> 0x7752E0 with its point test: the same objects, only those whose position the zone
// holds, then the filters cleared
i64 ZDE_OverlapSnPBvPosGetAllObj(MDF* zde, OBJ** out, i64 max);

// 2404, 0x80A7F0 -> 0x7752E0 (its modifiers' flag): the same pairs, the zone modifiers rather than
// their objects (each once), then the filters cleared
i64 ZDE_OverlapSnPBvBvGetAllMdf(MDF* zde, MDF** out, i64 max);

// 1838, 0x809F00 -> 0x75CFA0: the zone's centre in the world (its object's matrix applied)
void ZDE_GlobalPosGet(MDF* zde, Gear::Vec3* out);

// 1842, 0x80AEE0 -> 0x75D390: a sphere's radius, a box's largest extent (unscaled)
f32 ZDE_SizeGet(MDF* zde);

// 1848 (0x80B1A0): the zone's shape (+0x32: 0 a sphere, 1..3 a box). [I] 0 without a zone, which
// the exe reads through
i64 ZDE_TypeGet(MDF* zde);

// 1843 (0x80B030 -> 0x75E150): the zone's size (a sphere's radius size.x; a box's corners the centre
// -/+ size / 2), then the modifier's vt+0x64 ([I] not mirrored: the stand-in world reads the shape
// at each query)
void ZDE_SizeSet(MDF* zde, const Gear::Vec3* size);

// 1829, 0x7E1490 (the same code as NET_GetNodeCount's: +0x38): the zone's custom bits
i64 ZDE_CustomBitsGet(MDF* zde);

// 1830, 0x809440: the custom bits |= set, then &= ~clear
void ZDE_CustomBitsSet(MDF* zde, i64 set, i64 clear);

// 1845, 0x80A1C0: the zone's layer (+0x30), its body moved to it (0x75E5D0)
void ZDE_LayerSet(MDF* zde, i64 layer);

// The zone's shape in its object's space: its centre (1839, 0x80A300), and a box's min and max from
// the centre (1834 / 1833, 0x809DC0 / 0x809C80; a sphere's: its radius, 0, 0)
void ZDE_LocalPosGet(MDF* zde, Gear::Vec3* out);
void ZDE_GetMin(MDF* zde, Gear::Vec3* out);
void ZDE_GetMax(MDF* zde, Gear::Vec3* out);

}  // namespace LyN::Zones
