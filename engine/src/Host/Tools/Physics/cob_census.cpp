#include "Tools/Physics/cob_census.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <unordered_set>

#include "BigFile/Archive.h"
#include "CollisionObject/COB.h"
#include "Gear/Logging/Log.h"
#include "K3D/Visual/visual.h"
#include "Resource/ResourceContainer.h"

namespace Host::Tools {

int cobCensus(const LyN::BigFile::Library& lib) {
    std::unordered_set<u32> seen;
    std::unordered_set<u32> meshes;
    size_t files = 0;
    std::map<std::string, size_t> counts;

    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() < 4 || strcasecmp(e.name.c_str() + e.name.size() - 4, ".coi") != 0) continue;
            if (!seen.insert(e.key).second) continue;
            LyN::CollisionObject::CobFile c;
            try {
                c = LyN::CollisionObject::parseCob(LyN::Resource::Resource(archive->read(e)));
            } catch (const Gear::LoadError& err) {
                counts["unreadable"]++;
                continue;
            }

            files++;

            // mdf+0xC as the loader leaves it: the file's flags | 2 | 8
            if (c.mdfFlags & 0x20000) {
                counts["flag 0x20000 (the character on its ground is parented)"]++;
                std::printf("0x20000: %08X %s (flags %#x, type %u)\n", e.key, e.name.c_str(), c.mdfFlags, c.type);
            }

            if (c.mdfFlags & 1) counts["flag 0x1"]++;
            if (c.mdfFlags & 4) counts["flag 0x4 (applied from the file)"]++;
            if (c.mdfFlags & 0x400) counts["flag 0x400"]++;
            if (c.mdfFlags & 0x10000) counts["flag 0x10000"]++;
            if (c.mdfFlags & 0x20000000) counts["flag 0x20000000"]++;
            counts["type " + std::to_string(c.type)]++;

            // OT-0002: 0x7BA650 snaps a face normal's components under 1e-5 to 0 in place at its first
            // test; the mesh reaper reads a neighbour's normal, which may not have been tested yet. It
            // matters only for a normal with a component that is tiny and not zero.
            if (c.geoKey && meshes.insert(c.geoKey).second) {
                try {
                    auto geo = lib.read(c.geoKey);
                    if (!geo) continue;
                    const LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geo)));
                    if (visual.type != LyN::K3D::VisualType::Mesh) continue;
                    counts["collision meshes"]++;
                    bool tiny = false;
                    for (const LyN::K3D::Element& element : visual.mesh.elements)
                        for (const Gear::Vec3& n : element.faceNormals) {
                            counts["face normals"]++;
                            for (const f32 v : {n.x, n.y, n.z})
                                if (v != 0.0f && std::fabs(v) < 1e-5f) {
                                    counts["normal components in (0, 1e-5)"]++;
                                    tiny = true;
                                }
                        }
                    if (tiny) counts["collision meshes with such a component"]++;
                } catch (const std::exception&) {
                    counts["unreadable collision meshes"]++;
                }
            }
        }
    }

    std::printf("%zu .coi\n", files);
    for (const auto& [name, n] : counts) std::printf("  %-60s %zu\n", name.c_str(), n);
    return 0;
}

}  // namespace Host::Tools
