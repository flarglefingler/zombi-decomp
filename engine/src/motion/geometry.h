#pragma once

#include <memory>

#include "core/types.h"

namespace big {
class Library;
}
namespace mot {
class MeshData;
}

// A .geo as MOTION's mesh and hull shapes take it (0x4CC020, cached at the geo's +0xE0): its CPU
// points and, element by element, its triangles' point indices, as the library's shared mesh data
// (mot/mesh_data.h). Loaded once per key; null (logged once) when the .geo can't be read.
namespace motion {

std::shared_ptr<const mot::MeshData> loadMeshData(const big::Library& library, u32 geoKey);

}  // namespace motion
