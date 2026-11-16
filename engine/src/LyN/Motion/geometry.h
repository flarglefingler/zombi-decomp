#pragma once

#include <memory>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::BigFile {
class Library;
}
namespace LyN::MotionLibrary {
class MeshData;
}

// A .geo as MOTION's mesh and hull shapes take it (0x4CC020, cached at the geo's +0xE0): its CPU
// points and, element by element, its triangles' point indices, as the library's shared mesh data
// (MotionLibrary/Shapes/mesh_data.h); and its triangles' game-material ids (the geo's +0x8C, layer 0, read by
// 0x511E00: 0 when the file has none). Loaded once per key; null (logged once) when the .geo can't
// be read.
namespace LyN::Motion {

struct MeshGeometry {
    std::shared_ptr<const LyN::MotionLibrary::MeshData> data;

    // Per element, per triangle: the game-material id
    std::vector<std::vector<u16>> materialIds;

    // Per element: its material's slot in the .mat (the element's u16 at +4), which a hit's surface
    // reads (0x6457C0); the element's triangle count is its materialIds' size (its +0, which the
    // walk 0x6456A0 adds up)
    std::vector<u16> elementMaterials;
};

std::shared_ptr<const MeshGeometry> loadMeshGeometry(const LyN::BigFile::Library& library, u32 geoKey);
std::shared_ptr<const LyN::MotionLibrary::MeshData> loadMeshData(const LyN::BigFile::Library& library, u32 geoKey);

}  // namespace LyN::Motion
