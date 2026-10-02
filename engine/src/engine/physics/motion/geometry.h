#pragma once

#include <memory>
#include <vector>

#include "core/types.h"

namespace big {
class Library;
}
namespace mot {
class MeshData;
}

// A .geo as MOTION's mesh and hull shapes take it (0x4CC020, cached at the geo's +0xE0): its CPU
// points and, element by element, its triangles' point indices, as the library's shared mesh data
// (mot/shapes/mesh_data.h); and its triangles' game-material ids (the geo's +0x8C, layer 0, read by
// 0x511E00: 0 when the file has none). Loaded once per key; null (logged once) when the .geo can't
// be read.
namespace motion {

struct MeshGeometry {
    std::shared_ptr<const mot::MeshData> data;
    // Per element, per triangle: the game-material id
    std::vector<std::vector<u16>> materialIds;
};

std::shared_ptr<const MeshGeometry> loadMeshGeometry(const big::Library& library, u32 geoKey);
std::shared_ptr<const mot::MeshData> loadMeshData(const big::Library& library, u32 geoKey);

}  // namespace motion
