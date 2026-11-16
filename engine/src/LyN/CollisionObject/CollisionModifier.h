#pragma once

#include <memory>

#include "Objects/modifier.h"

// The collision object modifier (component class 20, .coi) of a run-time object. The DYNs collide
// with the COB world's instances (CollisionObject/COB.h), which the scene collected from the level's objects;
// a level object the engine's world runs (wor::Objects::loadLevel: a door) has its modifier linked
// to its instance, which then follows the object: the DYN collides in the COB's space from its
// owner's matrix (0x7BB470), so the COB is wherever its object is when a character applies. The
// object keeps no old transform (no control flag 0x100: 0x633B20 returns its current one), so the
// moving-COB carry of the DYN's pre-pass (0x7BAD20) is zero. docs/formats/physics.md, Moving COBs;
// docs/gpe/doors.md 8.
namespace LyN::CollisionObject {

constexpr u32 kComponent = 20;

struct Instance;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey) : LyN::Objects::Modifier(kComponent, fileKey, objectKey) {}

    // A copy isn't linked to an instance (the run-time copies' collision isn't implemented).
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // The COB world's instance of this component, null for none.
    void link(Instance* instance);
    Instance* instance() const { return instance_; }
    void init() override;

    // The modifier's apply flag (+0xC & 2, MDF_ControlApplySet) is the instance's (cob::CobFile::
    // mdfFlags), which the DYN's candidates test (0x74F610).
    void appliedSet(bool on) override;

    // vt+0x9C (0x6B9830, from 0x630A10 when the object's run-time applied bit 0x400 changes): the
    // COB's sweep-and-prune reference (+0x2C) made or freed. The DYN's pairs also need the object
    // active (0x7B8F60 → 0x602FE0: 0x400 without 0x20000000), so the linked instance's activity
    // follows its object's run-time flags: here, at the link and when the modifier's own apply
    // flag is set. [I] The reference itself isn't modelled (deviations.md #5).
    void applyChanged(bool applies, bool flag) override;

    // The object's deletion: the modifier's destructor (0x6B9A50) frees the reference, so the
    // instance stops being a candidate. wor::Objects::flush calls it for a destroyed object.
    void release();

    // vt+0x40 with flag 2 (its object's matrix changed, handed on at the flush, 0x610AE0): the
    // instance's matrix and old matrix are its object's, its world box the mesh's bounds through it.
    void stateChange(u32 flags) override;

private:
    void activeUpdate();
    Instance* instance_ = nullptr;
    bool released_ = false;  // the reference (+0x2C) freed by the destructor
};

}  // namespace LyN::CollisionObject
