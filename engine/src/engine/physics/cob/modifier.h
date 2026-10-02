#pragma once

#include <memory>

#include "obj/modifier.h"

// The collision object modifier (component class 20, .coi) of a run-time object. The DYNs collide
// with the COB world's instances (cob/cob.h), which the scene collected from the level's objects;
// a level object the engine's world runs (wor::Objects::loadLevel: a door) has its modifier linked
// to its instance, which then follows the object: the DYN collides in the COB's space from its
// owner's matrix (0x7BB470), so the COB is wherever its object is when a character applies. The
// object keeps no old transform (no control flag 0x100: 0x633B20 returns its current one), so the
// moving-COB carry of the DYN's pre-pass (0x7BAD20) is zero. docs/formats/physics.md, Moving COBs;
// docs/gpe/doors.md 8.
namespace cob {

constexpr u32 kComponent = 20;

struct Instance;

class Modifier final : public obj::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey) : obj::Modifier(kComponent, fileKey, objectKey) {}
    // A copy isn't linked to an instance (the run-time copies' collision isn't implemented).
    std::unique_ptr<obj::Modifier> copy() const override;

    // The COB world's instance of this component, null for none.
    void link(Instance* instance);
    Instance* instance() const { return instance_; }

    // The modifier's apply flag (+0xC & 2, MDF_ControlApplySet) is the instance's (cob::CobFile::
    // mdfFlags), which the DYN's candidates test (0x74F610).
    void appliedSet(bool on) override;
    // vt+0x40 with flag 2 (its object's matrix changed, handed on at the flush, 0x610AE0): the
    // instance's matrix and old matrix are its object's, its world box the mesh's bounds through it.
    void stateChange(u32 flags) override;

private:
    Instance* instance_ = nullptr;
};

}  // namespace cob
