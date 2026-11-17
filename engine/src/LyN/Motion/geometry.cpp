#include "Motion/geometry.h"

#include <unordered_map>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Visual/visual.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Motion {

std::shared_ptr<const MeshGeometry> loadMeshGeometry(const LyN::BigFile::Library& library, u32 geoKey) {
    static std::unordered_map<u32, std::shared_ptr<const MeshGeometry>> cache;
    if (auto it = cache.find(geoKey); it != cache.end()) return it->second;
    std::shared_ptr<MeshGeometry> out;
    try {
        auto bytes = library.read(geoKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        const LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*bytes)));
        if (visual.type != LyN::K3D::VisualType::Mesh) throw Gear::LoadError("not a mesh");
        out = std::make_shared<MeshGeometry>();
        std::vector<u16> indices;
        for (size_t e = 0; e < visual.mesh.elements.size(); e++) {
            const LyN::K3D::Element& element = visual.mesh.elements[e];
            std::vector<u16> ids;
            for (size_t t = 0; t < element.triangles.size(); t++) {
                for (u16 p : element.triangles[t].point) {
                    if (p >= visual.mesh.points.size()) throw Gear::LoadError("triangle index out of range");
                    indices.push_back(p);
                }

                // 0x511E00(0, element, triangle): 0 without the data or out of its range
                const auto& m = visual.mesh.triangleMaterials;
                ids.push_back(e < m.size() && t < m[e].size() ? m[e][t].first : 0);
            }

            out->materialIds.push_back(std::move(ids));
            out->elementMaterials.push_back(element.materialId);
        }

        out->data = std::make_shared<const LyN::MotionLibrary::MeshData>(visual.mesh.points, indices);
    } catch (const std::exception& e) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, 9001, "mesh $k%08X (%s): %s", geoKey,
                       library.nameOf(geoKey).c_str(), e.what());
        out.reset();
    }

    cache[geoKey] = out;
    return out;
}

std::shared_ptr<const LyN::MotionLibrary::MeshData> loadMeshData(const LyN::BigFile::Library& library, u32 geoKey) {
    std::shared_ptr<const MeshGeometry> g = loadMeshGeometry(library, geoKey);
    return g ? g->data : nullptr;
}

}  // namespace LyN::Motion
