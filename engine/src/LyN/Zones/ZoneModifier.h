#pragma once

#include <array>
#include <memory>

#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"
#include "Zones/Zone.h"

// The ZDE modifier (component class 19, .zde): an object's zone at run time (the exe's 0x1B0-byte
// object, constructor 0x75C8A0). Its phantom body, a keyframed rigid body with the zone's sphere or
// box (an entity of its own in the physics manager's "Physics Zde World", 0x75CC90), is in that world
// while the zone is active: not disabled (flag 2), applied (flag 8: its object's apply is on,
// 0x75CA50) and not a navmesh zone (0x75E3B0). The world's pre-frame carries the body to the object's
// transform (0x75E4E0), the library's step pairs it with the other zones' bodies and the gamecode's
// ZDE_* natives (Zones/ZoneNatives.h) read those pairs (Zones/ZoneWorld.h).
namespace LyN::Motion {
class PhysicsEntity;
}

namespace LyN::Zones {

class Modifier final : public LyN::Objects::Modifier {
public:
    // 0x63EBC0, the first thing of the modifier's init (0x75CB80): the apply flag from the header's bit 0
    // (the 208 zones whose files lack it, the resource spawners' among them, wait for
    // MDF_ControlApplySet), the render flag from its bit 2
    Modifier(Zone zone, u32 fileKey, u32 objectKey);
    Modifier(const Modifier& o);  // OBJ_Duplicate: the copy makes its own body when it enters its world
    ~Modifier() override;

    // Loads the .zde. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 zdeKey, u32 objectKey);

    // In the world: 0x75DB20, the init's last step: flag 8 follows the modifier's apply flag together
    // with its object's apply (+0x14 & 0x400), and its body goes in the Zde world (Zones/ZoneWorld.h) when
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
            case 2:
                return 9;
            case 3:
                return 10;
            case 4:
                return 17;
            default:
                return 8;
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
    bool active() const { return !(flags_ & 2) && (flags_ & 8) && !zone_.affectsNavmesh; }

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
    u8 shapeMade_ = 0xFF;    // +0x33: the shape type the body's shape was made for
    u8 layerApplied_ = 0;    // +0x31: the layer its group was last set for

    // +0x68: the data 0x75E6E0 last fitted the shape to (the centre, the min or radius, the max)
    std::array<f32, 9> placed_{};
    Gear::Mat4 followed_ = Gear::Mat4::identity();  // +0x11C: the block the body was last carried to
};

}  // namespace LyN::Zones
