#include "motion/geometry.h"

#include <unordered_map>

#include "big/archive.h"
#include "core/log.h"
#include "k3d/visual.h"
#include "mot/mesh_data.h"
#include "res/resource.h"

namespace motion {

std::shared_ptr<const mot::MeshData> loadMeshData(const big::Library& library, u32 geoKey) {
    static std::unordered_map<u32, std::shared_ptr<const mot::MeshData>> cache;
    if (auto it = cache.find(geoKey); it != cache.end()) return it->second;
    std::shared_ptr<const mot::MeshData> data;
    try {
        auto bytes = library.read(geoKey);
        if (!bytes) throw core::LoadError("not in any archive");
        const k3d::Visual visual = k3d::parseVisual(res::Resource(std::move(*bytes)));
        if (visual.type != k3d::VisualType::Mesh) throw core::LoadError("not a mesh");
        std::vector<u16> indices;
        for (const k3d::Element& e : visual.mesh.elements)
            for (const k3d::Triangle& t : e.triangles)
                for (u16 p : t.point) {
                    if (p >= visual.mesh.points.size()) throw core::LoadError("triangle index out of range");
                    indices.push_back(p);
                }
        data = std::make_shared<const mot::MeshData>(visual.mesh.points, indices);
    } catch (const std::exception& e) {
        LOG_WARN("motion: mesh %08X (%s): %s", geoKey, library.nameOf(geoKey).c_str(), e.what());
    }
    cache[geoKey] = data;
    return data;
}

}  // namespace motion
