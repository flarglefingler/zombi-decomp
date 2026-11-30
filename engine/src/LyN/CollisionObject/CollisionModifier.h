#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Objects/ObjectModifier.h"
#include "Resource/ResourceContainer.h"

// CollisionModifier (header): the collision object modifier and the game materials.
//   Modifier           the COB modifier (component class 20, .coi) of a run-time object: it links the
//                      object to its COB-world instance and keeps that instance's matrix, activity and
//                      apply flag in step with it (0x6B9830, 0x6B9A50, 0x6B9D60, 0x74F610)
//   GameMaterial(List) the game materials, what a collision triangle is made of: the .gml / .gms list a
//                      COB names (loader 0x736F70), and the exe's search by id (0x737480)
// Was: CollisionModifier.h / CollisionModifier.cpp (the COB modifier), Gmat.h / Gmat.cpp (the
// game-materials list parser: GameMaterialList, parseGameMaterialList, findMaterial).
// Docs: docs/formats/physics.md (COB, Moving COBs; GMAT 1.4 and A.1.8), docs/gpe/doors.md 8.

namespace LyN::SweepAndPrune {
class Manager;
}

namespace LyN::CollisionObject {

struct Instance;

// The component class of the modifier (class 20, .coi)
constexpr u32 kComponent = 20;

// The collision object modifier (component class 20, .coi) of a run-time object. The DYNs collide
// with the COB world's instances (CollisionObject/COB.h), which the scene collected from the level's objects;
// a level object the engine's world runs (wor::Objects::loadLevel: a door) has its modifier linked
// to its instance, which then follows the object: the DYN collides in the COB's space from its
// owner's matrix (0x7BB470), so the COB is wherever its object is when a character applies. The
// object keeps no old transform (no control flag 0x100: 0x633B20 returns its current one), so the
// moving-COB carry of the DYN's pre-pass (0x7BAD20) is zero. docs/formats/physics.md, Moving COBs;
// docs/gpe/doors.md 8.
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

    // vt+0x64's trigger (0x6316D0): the object's matrix was set; the instance's reference takes its box again at the
    // next query
    void matrixSet() override;

    // The object's deletion: the modifier's destructor (0x6B9A50) frees the reference, so the
    // instance stops being a candidate. wor::Objects::flush calls it for a destroyed object.
    void release();

    // vt+0x40 with flag 2 (its object's matrix changed, handed on at the flush, 0x610AE0): the
    // instance's matrix and old matrix are its object's, its world box the mesh's bounds through it.
    void stateChange(u32 flags) override;

private:
    void activeUpdate();

    // The instance's manager while the instance is still in it: the modifier may outlive the world that held the
    // instance (the instance_ pointer is then only compared)
    std::shared_ptr<LyN::SweepAndPrune::Manager> liveManager() const;

    Instance* instance_ = nullptr;
    std::weak_ptr<LyN::SweepAndPrune::Manager> manager_;
    bool released_ = false;  // the reference (+0x2C) freed by the destructor
};

// The id of no game material (0xFFFFFFFF, −1): findMaterial answers the default record for it (0x737480)
constexpr u32 kNoMaterialId = 0xFFFFFFFF;

// Game materials (GMAT): what a collision triangle is made of. A list is a .gml (or .gms, the same
// format) that a COB names; each triangle of its mesh carries an id per layer. Format and tables:
// docs/formats/physics.md, 1.4 and A.1.8.
// One material, in memory (0x2C bytes; disk record 0x70 bytes, loader 0x736F70).
struct GameMaterial {
    u32 id = kNoMaterialId;  // +0x00 m_id
    u32 soundId = 0;         // +0x04 m_soundId
    u32 param1 = 0;          // +0x08
    u32 param2 = 0;          // +0x0C
    u32 crossable = 0;       // +0x10 m_crossable: a mask tested against the DYN's (DYN_CrossableSet)
    f32 friction = 0;        // +0x14 (MOTION)
    f32 restitution = 0;     // +0x18 (MOTION)
    u32 queriesFlags = 0;    // +0x1C
    f32 slide = 1;           // +0x24 m_slideFactor (DYN)
    f32 bounce = 0;          // +0x28 m_bounceFactor (DYN)
    std::string name;        // on disk only
};

// The record every failed lookup returns (DAT_00D33B78): id −1, slide 1, everything else 0.
const GameMaterial& defaultMaterial();

// A game-material list (.gml / .gms): the records of the file, as the loader keeps them.
struct GameMaterialList {
    std::vector<GameMaterial> materials;  // in file order, as the loader keeps them
};

// GML_ / GMS_ (0x736F70). Throws core::LoadError.
GameMaterialList parseGameMaterialList(const LyN::Resource::Resource& resource);

// 0x737480: the exe's binary search by id (the list is expected sorted); the default record for a
// null or empty list, id −1, or an id not found.
const GameMaterial& findMaterial(const GameMaterialList* list, u32 id);

}  // namespace LyN::CollisionObject
