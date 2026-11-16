#include "Tools/Physics/gmat_census.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>

#include "BigFile/Archive.h"
#include "CollisionObject/COB.h"
#include "CollisionObject/Gmat.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Motion/collision_group.h"
#include "Motion/geometry.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"

namespace Host::Tools {

namespace {

bool wanted(const std::vector<u32>& ids, u32 id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// The player's ground ray (0x102A8CF0: the query mask 0x801) answers for a shape whose query flags
// share a bit with it (Motion/collision_group.h)
constexpr u64 kGroundRayMask = 0x801;

}  // namespace

void gmatCensus(const LyN::BigFile::Library& lib, const LyN::CollisionObject::World& world,
                const std::vector<LyN::K3D::SceneMotionObject>& objects, const std::vector<u32>& ids) {
    // The collision meshes: a DYN contact's report carries the triangle's id only when its COB's .gml
    // holds it (0x737480: the list's search, else the default record, id −1)
    std::map<u32, size_t> cobTotal;
    size_t cobObjects = 0;
    for (const LyN::CollisionObject::Instance& inst : world.instances) {
        const LyN::CollisionObject::Geometry& g = *inst.geometry;
        std::map<u32, size_t> n;
        for (u32 e = 0; e < g.elements.size(); e++) {
            for (u32 t = 0; t < g.elements[e].triangles.size(); t++) {
                const u32 id = LyN::CollisionObject::findMaterial(inst.gml.get(), g.materialId(0, e, t)).id;
                if (wanted(ids, id)) n[id]++;
            }
        }

        if (n.empty()) continue;
        cobObjects++;
        std::string line;
        for (const auto& [id, count] : n) {
            line += " gmat " + std::to_string(id) + " x" + std::to_string(count);
            cobTotal[id] += count;
        }

        std::printf("cob    %-52s %08X%s\n", inst.name.c_str(), inst.objectKey, line.c_str());
    }

    std::printf("cob    totals:");
    for (u32 id : ids) std::printf(" gmat %u: %zu triangles", id, cobTotal[id]);
    std::printf(" in %zu of %zu collision objects\n", cobObjects, world.instances.size());

    // The MOTION shapes: a ray's hit reads a mesh shape's triangle's id (the .geo's, 0x645280), another
    // shape's own (+0x10, 0xFFFFFFFF for none)
    std::map<u32, size_t> mtnTotal, mtnHit;
    size_t mtnObjects = 0;
    for (const LyN::K3D::SceneMotionObject& o : objects) {
        std::unique_ptr<LyN::Motion::Modifier> m;
        try {
            m = LyN::Motion::Modifier::load(lib, o.mtnKey, o.objectKey);
        } catch (const Gear::LoadError& e) {
            LOG_WARN("motion: %08X of %s: %s", o.mtnKey, lib.nameOf(o.objectKey).c_str(), e.what());
            continue;
        }

        std::map<u32, size_t> n, hit;
        for (const LyN::Motion::Body& b : m->file().bodies) {
            for (const LyN::Motion::Shape& s : b.shapes) {
                const bool meets = (LyN::Motion::queryFlags(s) & kGroundRayMask) != 0;
                if (s.type == LyN::Motion::Shape::kMesh) {
                    const std::shared_ptr<const LyN::Motion::MeshGeometry> g = m->meshGeometry(s.geoKey);
                    if (!g) continue;
                    for (const auto& element : g->materialIds) {
                        for (u16 id : element) {
                            if (!wanted(ids, id)) continue;
                            n[id]++;
                            if (meets) hit[id]++;
                        }
                    }
                } else if (wanted(ids, s.gameMaterialId)) {
                    n[s.gameMaterialId]++;
                    if (meets) hit[s.gameMaterialId]++;
                }
            }
        }

        if (n.empty()) continue;
        mtnObjects++;
        std::string line;
        for (const auto& [id, count] : n) {
            line +=
                " gmat " + std::to_string(id) + " x" + std::to_string(count) + " (ray " + std::to_string(hit[id]) + ")";
            mtnTotal[id] += count;
            mtnHit[id] += hit[id];
        }

        std::printf("motion %-52s %08X%s\n", lib.nameOf(o.objectKey).c_str(), o.objectKey, line.c_str());
    }

    std::printf("motion totals:");
    for (u32 id : ids)
        std::printf(" gmat %u: %zu triangles or shapes, %zu the ground ray meets", id, mtnTotal[id], mtnHit[id]);
    std::printf(" in %zu of %zu MOTION components\n", mtnObjects, objects.size());
}

}  // namespace Host::Tools
