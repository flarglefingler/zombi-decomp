#pragma once

#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// Game materials (GMAT): what a collision triangle is made of. A list is a .gml (or .gms, the same
// format) that a COB names; each triangle of its mesh carries an id per layer. Format and tables:
// docs/formats/physics.md, 1.4 and A.1.8.
namespace LyN::CollisionObject {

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
