#pragma once

#include <memory>
#include <vector>

#include "CollisionObject/Gmat.h"
#include "Gear/Core/Types.h"
#include "MotionLibrary/material.h"

namespace LyN::BigFile {
class Library;
}

// A .gml as MOTION takes it: the game materials (CollisionObject/Gmat.h, loader 0x736F70) and, for each, the
// library material the loader makes through physics::Interface vt+0x78 (0x736EE0 -> 0x72BAC0 ->
// 0x87BD10: its name, friction, restitution and query flags), the record's +0x20 handle.
namespace LyN::Motion {

struct GameMaterials {
    LyN::CollisionObject::GameMaterialList list;
    std::vector<LyN::MotionLibrary::Material> physics;  // by the list's index

    // 0x737480 then the record's handle: the library material of game material `id`; null for the
    // default record (an id the list lacks), whose handle is 0
    const LyN::MotionLibrary::Material* find(u32 id) const;
};

// Loaded once per key; null (logged once) when the .gml can't be read
std::shared_ptr<const GameMaterials> loadGameMaterials(const LyN::BigFile::Library& library, u32 gmlKey);

}  // namespace LyN::Motion
