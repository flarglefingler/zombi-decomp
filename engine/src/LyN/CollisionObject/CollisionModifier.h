#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Objects/modifier.h"
#include "Resource/ResourceContainer.h"

// CollisionModifier (header): Modifier, GameMaterial, GameMaterialList.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   CollisionModifier.h                Modifier
//   Gmat.h                             GameMaterial, GameMaterialList

namespace LyN::CollisionObject {

struct Instance;

// The collision object modifier (component class 20, .coi) of a run-time object. The DYNs collide
// with the COB world's instances (CollisionObject/COB.h), which the scene collected from the level's objects;
// a level object the engine's world runs (wor::Objects::loadLevel: a door) has its modifier linked
// to its instance, which then follows the object: the DYN collides in the COB's space from its
// owner's matrix (0x7BB470), so the COB is wherever its object is when a character applies. The
// object keeps no old transform (no control flag 0x100: 0x633B20 returns its current one), so the
// moving-COB carry of the DYN's pre-pass (0x7BAD20) is zero. docs/formats/physics.md, Moving COBs;
// docs/gpe/doors.md 8.
constexpr u32 kComponent = 20;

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

// Game materials (GMAT): what a collision triangle is made of. A list is a .gml (or .gms, the same
// format) that a COB names; each triangle of its mesh carries an id per layer. Format and tables:
// docs/formats/physics.md, 1.4 and A.1.8.
// One material, in memory (0x2C bytes; disk record 0x70 bytes, loader 0x736F70).
struct GameMaterial {
    u32 id = 0xFFFFFFFF;       // +0x00 m_id
    u32 soundId = 0;           // +0x04 m_soundId
    u32 param1 = 0, param2 = 0;  // +0x08, +0x0C
    u32 crossable = 0;         // +0x10 m_crossable: a mask tested against the DYN's (DYN_CrossableSet)
    f32 friction = 0;          // +0x14 (MOTION)
    f32 restitution = 0;       // +0x18 (MOTION)
    u32 queriesFlags = 0;      // +0x1C
    f32 slide = 1;             // +0x24 m_slideFactor (DYN)
    f32 bounce = 0;            // +0x28 m_bounceFactor (DYN)
    std::string name;          // on disk only
};

// The record every failed lookup returns (DAT_00D33B78): id −1, slide 1, everything else 0.
const GameMaterial& defaultMaterial();

struct GameMaterialList {
    std::vector<GameMaterial> materials;  // in file order, as the loader keeps them
};

// GML_ / GMS_ (0x736F70). Throws core::LoadError.
GameMaterialList parseGameMaterialList(const LyN::Resource::Resource& resource);

// 0x737480: the exe's binary search by id (the list is expected sorted); the default record for a
// null or empty list, id −1, or an id not found.
const GameMaterial& findMaterial(const GameMaterialList* list, u32 id);

}  // namespace LyN::CollisionObject
