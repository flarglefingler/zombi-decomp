#pragma once

#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/reflx/reflection.h"

// sharedLib::SoftCol (0x24 bytes, constructor 0x100131B0; the puppets' m_SoftCol: the player's
// HumanPuppetFPS +0x548, a zombie's BaseEnemy_Puppet +0x508): how characters push each other apart.
// The DYN ignores other characters (its candidates are COBs only, 0x7B8F60: docs/formats/
// physics.md 2.3), so the contact between the player and a zombie, or two zombies, is this: each
// puppet's zone of ID 11 (a 0.5 m sphere at the feet + 0.5 m, its custom bits the SoftCol's
// i_CBits: 2 the player, 4 a zombie) is overlapped against the other zones of ID 11, and each
// overlapping one whose bits aren't excluded pushes the puppet away horizontally, by
// c_SpeedByPenetration of (distance − its size) / my size, 1.5 at its centre's distance; the
// steering adds the sum (clamped to the curve at 0), times its maximum speed, to the velocity.
// docs/gameplay/zombies.md 6.5.
namespace sharedLib {

class SoftCol {
public:
    // The reflected fields (0x100131E0..): i_CBits (+0xC), i_ExcludedCBits (+0x10),
    // c_SpeedByPenetration (+0x14). (mdf_Zde, +4, is null in the data: the init binds the zone.)
    void load(const reflx::View& view);

    // 0x100130E0(i_CBits, i_ExcludedCBits, c_SpeedByPenetration): the object's zone of ID 11
    // (OBJ_MDFGetByID class 0x13), its custom bits set to i_CBits (ZDE_CustomBitsSet) and its layer
    // to 3 (ZDE_LayerSet); the excluded bits, the curve; +0x1C and +0x20 cleared
    void init(zd_OBJ* object);

    // 0x10012C60: the zone applies (MDF_IsApply)
    bool applied() const;

    // 0x10012C80: the zone applied or not (MDF_ControlApplySet: off, its body leaves the Zde world);
    // off also clears +0x1C and +0x20 (a death's, docs/gameplay/zombies.md 6.5)
    void applySet(bool on);

    // 0x10012CC0: i_CBits &= ~clear, |= set, and the zone's custom bits the same (ZDE_CustomBitsSet)
    void bitsSet(u32 set, u32 clear);

    // 0x100130C0: the excluded bits &= ~clear, |= set
    void excludedSet(u32 set, u32 clear) { excluded_ = (excluded_ & ~clear) | set; }

    // The survivors' puppets' takeover (0x10072850): another's excluded bits (+0x10)
    void excludedCopy(const SoftCol& o) { excluded_ = o.excluded_; }

    // 0x10012D00(out, dt, scale): the push (a direction times the curve's speed, clamped to the
    // curve at 0; vertical (0, 0, 2) when a zone with custom bit 8 is within 45° in front)
    core::Vec3 compute(f32 scale);
    bool pushed() const { return pushed_; }  // +0x1C
    zd_MDF* zone() const { return zone_; }   // +4: the zone of ID 11
    u32 bitsMet() const { return met_; }     // +0x20: the custom bits of the zones that pushed

private:
    zd_OBJ* object_ = nullptr;           // +0 (a reference)
    zd_MDF* zone_ = nullptr;             // +4 mdf_Zde
    u32 bits_ = 0;                       // +0xC i_CBits
    u32 excluded_ = 0;                   // +0x10 i_ExcludedCBits
    zd_MTH_tt_Curve* curve_ = nullptr;   // +0x14 c_SpeedByPenetration
    bool pushed_ = false;                // +0x1C
    u32 met_ = 0;                        // +0x20
};

}  // namespace sharedLib
