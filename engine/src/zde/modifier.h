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
        : obj::Modifier(kComponent, fileKey, objectKey), zone_(zone), flags_(zone.flags), customBits_(zone.designFlags) {}
    // Loads the .zde. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const big::Library& library, u32 zdeKey, u32 objectKey);

    // In the world: 0x75CA50 with its object's apply state (control flag 8). [I] That the load
    // calls it with the object's apply bit isn't traced; the zones' files carry flag 8 already.
    void enterWorld() override;
    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    const Zone& zone() const { return zone_; }
    u8 flags() const { return flags_; }          // +0x34
    u32 customBits() const { return customBits_; }  // +0x38
    // 0x75CA50: the object's apply switched on or off
    void controlApply(bool on) { flags_ = on ? u8(flags_ | 8) : u8(flags_ & ~8); }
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
