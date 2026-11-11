#pragma once

#include <memory>

#include "big/archive.h"
#include "obj/modifier.h"
#include "zde/zone.h"

// The ZDE modifier (component class 19, .zde): an object's zone at run time (the exe's 0x1B0-byte
// object, constructor 0x75C8A0). Its phantom body is in "Physics Zde World" while the zone is
// active: not disabled (flag 2), applied (flag 8: its object's apply is on, 0x75CA50) and not a
// navmesh zone (0x75E3B0). The gamecode tests it with the ZDE_* natives (zde/natives.h).
namespace zde {

class Modifier final : public obj::Modifier {
public:
    Modifier(Zone zone, u32 fileKey, u32 objectKey)
        : obj::Modifier(kComponent, fileKey, objectKey),
          zone_(zone),
          flags_(zone.flags),
          customBits_(zone.designFlags) {
        // 0x63EBC0, the first thing of the modifier's init (0x75CB80): the apply flag from the header's
        // bit 0 (the 208 zones whose files lack it, the resource spawners' among them, wait for
        // MDF_ControlApplySet), the render flag from its bit 2
        appliedSet((zone.headerFlags & 1) != 0);
        renderedSet((zone.headerFlags & 4) != 0);
    }
    Modifier(const Modifier& o) : obj::Modifier(o), zone_(o.zone_), flags_(o.flags_), customBits_(o.customBits_) {
        appliedSet((zone_.headerFlags & 1) != 0);
        renderedSet((zone_.headerFlags & 4) != 0);
    }
    ~Modifier() override;
    // Loads the .zde. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const big::Library& library, u32 zdeKey, u32 objectKey);

    // In the world: 0x75DB20, the init's last step: flag 8 follows the modifier's apply flag together
    // with its object's apply (+0x14 & 0x400), and its body goes in the Zde world (zde/world.h) when
    // active. The object's init (0x632250) recomputes 0x400 from 0x8 (0x632BA0) and hands the change
    // to the modifiers (0x630A10 -> vt+0x9C); [I] the engine's objects keep their file's 0x400
    // (T20 (4)): the zone takes that bit as the change would have handed it.
    void enterWorld() override;
    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    const Zone& zone() const { return zone_; }
    u8 flags() const { return flags_; }          // +0x34
    u32 customBits() const { return customBits_; }  // +0x38
    // ZDE_CustomBitsSet (0x809440): +0x38 |= set, then &= ~clear
    void customBitsSet(u32 set, u32 clear) { customBits_ = (customBits_ | set) & ~clear; }
    // ZDE_LayerSet (0x80A1C0): +0x30, then 0x75E5D0 (the body moved to the layer's collision group,
    // which the Zde world's pairs go by: zde/world.h)
    void layerSet(u8 layer) { zone_.layer = layer; }
    // 0x75E150 (ZDE_SizeSet): by the shape (+0x32): a sphere's radius (+0x44's +0xC) = size.x; a
    // box's (1..3) min (+0xC) and max (+0x18) = the centre −/+ size × 0.5; another nothing; then
    // its body's shape rebuilt (0x75E6E0: here the shape is read at each query)
    void sizeSet(core::Vec3 size) {
#pragma clang fp contract(off)
        if (zone_.shape == 0) {
            zone_.radius = size.x;
        } else if (zone_.shape <= 3) {
            const core::Vec3 h{size.x * 0.5f, size.y * 0.5f, size.z * 0.5f};
            zone_.min = {zone_.center.x - h.x, zone_.center.y - h.y, zone_.center.z - h.z};
            zone_.max = {zone_.center.x + h.x, zone_.center.y + h.y, zone_.center.z + h.z};
        }
    }
    // 0x75E5D0: the body's collision group by the layer (+0x30): 1 → 8, 2 → 9, 3 → 10, 4 → 17, any
    // other → 8 (its shapes' group, and their rules from the groups' table, motion/collision_group.h)
    u32 collisionGroup() const {
        switch (zone_.layer) {
            case 2: return 9;
            case 3: return 10;
            case 4: return 17;
            default: return 8;
        }
    }
    // ZDE_GlobalPosGet (0x809F00 -> 0x75CFA0): the shape's centre in the world
    core::Vec3 globalPos() const;
    // 0x75CA50: the object's apply switched on or off
    void controlApply(bool on) { flags_ = on ? u8(flags_ | 8) : u8(flags_ & ~8); }
    // vt+0x9C (0x75CA50): with `flag`, only while the object applies (0x400); without, unless its
    // run-time flags (+0x18) have 0x10000: flag 8 follows `applies` (its body in or out of the Zde
    // world, 0x75E3B0)
    void zd_ApplyChanged(bool applies, bool flag) override;
    // 0x775DE0: its body is in its world (0x75E3B0's rule)
    bool active() const { return !(flags_ & 2) && (flags_ & 8) && !zone_.affectsNavmesh; }
    // ZDE_OverlapBvPos (0x80A610 -> 0x775D90): active, and the point inside the body (vt+0x94)
    bool overlapPos(core::Vec3 point) const;

private:
    Zone zone_;
    u8 flags_ = 1;
    u32 customBits_ = 0;
};

}  // namespace zde
