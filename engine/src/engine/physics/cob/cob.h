#pragma once

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "cob/gmat.h"
#include "k3d/visual/visual.h"
#include "mth/trmatrix.h"
#include "res/resource.h"

namespace big {
class Library;
}
namespace k3d {
struct SceneCollisionObject;
}

// COB: collision objects (Jade's COB, JD4 COB_*.cpp). A COB is a modifier (object reference role 20,
// .coi) naming a collision mesh (.geo) and two game-material lists. The DYN character controller
// sweeps its spheres against them. Format and behaviour: docs/formats/physics.md, sections 1-3.
namespace cob {

// The .coi (COB v27, loader 0x74CF40).
struct CobFile {
    u32 mdfFlags = 0;   // the modifier header's flags, | 2 | 8 as the loader sets them (mdf+0xC);
                        // 2 applied, 0x20000 a character on its ground is parented to it (lifts)
    u32 geoKey = 0;     // cob+0x30: the collision mesh
    u32 gmlKey = 0;     // cob+0x34: layer-0 materials (.gml; 0 none)
    u32 gml2Key = 0;    // cob+0x38: layer-1 (sound) materials (.gms)
    u16 type = 0;       // cob+0x3C mu16_Cob_Type: DYN only collides with type 0
    u32 crossable = 0;  // cob+0x40 mu32_Crossable: a DYN whose mask shares a bit goes through
};
CobFile parseCob(const res::Resource& resource);  // throws core::LoadError

// A collision mesh: the parts of the .geo (K3D_geometric) that collision reads.
struct Geometry {
    std::vector<core::Vec3> points;  // geo+0x30
    struct Element {                 // geo+0x6C, 0x1C bytes each
        u16 materialId = 0;          // +4: the visual material (RAY_MatIdGet)
        u16 flags = 0;               // +6
        std::vector<std::array<u16, 3>> triangles;  // +8: the point indices (the first 3 of 15 u16)
        std::vector<core::Vec3> normals;  // +0xC: face normals, snapped (components under 1e-5 are 0,
                                          // what 0x7BA650 does in place); empty: the element is skipped
    };
    std::vector<Element> elements;
    std::vector<u32> firstTriangle;  // per element, the global index of its first triangle
    u32 triangleCount = 0;           // 0x512040
    // Per-triangle game-material ids (geo+0x8C): per element, per triangle, {layer 0, layer 1}.
    // Empty when the file has none (then every id is 0 and the crossable filter is off).
    std::vector<std::vector<std::pair<u16, u16>>> materials;
    k3d::Octree octree;  // no nodes: the triangles are tested one by one
    // The visual's bounding volume (geo+0x10), mesh space: the broadphase box (0x6B3CB0).
    core::Vec3 boundsMin, boundsMax;

    // 0x511E00: a triangle's id in a layer (0 or 1), 0 when absent.
    u16 materialId(int layer, u32 element, u32 triangle) const;

    // Edge adjacency (geo+0x88, 0x52A5D0), built on first use: for each triangle and each edge k
    // (points k and (k+1) % 3), the last other triangle in element and triangle order that has both
    // points; tri −1 / element 0xFFFF when there's none. The mesh reaper walks it.
    struct Adjacent {
        u32 tri[3] = {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
        u16 elem[3] = {0xFFFF, 0xFFFF, 0xFFFF};
    };
    const std::vector<std::vector<Adjacent>>& adjacency() const;

private:
    mutable std::vector<std::vector<Adjacent>> adjacency_;
    mutable bool adjacencyBuilt_ = false;
};

// Builds a collision mesh from a parsed .geo. Throws core::LoadError when it has no triangles.
Geometry buildGeometry(const k3d::GeometricMesh& mesh);

// A COB placed in the level: one object's role-20 component.
struct Instance {
    u32 objectKey = 0;
    u32 coiKey = 0;
    std::string name;  // the object's file name, for logs and tools
    CobFile cob;
    std::shared_ptr<const Geometry> geometry;
    std::shared_ptr<const GameMaterialList> gml, gml2;  // null: none (the default material)
    mth::TrMatrix matrix;     // the object's transform (obj+0x74)
    mth::TrMatrix oldMatrix;  // its old transform (0x633B20): the same while nothing moves it
    u32 controlFlags = 0;     // the object's mu32_ControlFlags
    bool active = true;       // 0x602FE0 (see World)
    // Linked to a run-time object's collision modifier (cob/modifier.h): it follows that object
    bool zd_followsObject = false;
    core::Vec3 boxMin, boxMax;  // world box: the bounding volume through the matrix
};

// Every COB of the loaded worlds. The DYN takes its candidates here (the game uses a
// sweep-and-prune broadphase, SnP_Manager, whose pairs are a subset of the boxes that overlap).
class World {
public:
    std::vector<Instance> instances;

    // The instances whose world box overlaps [lo, hi], in the order they were added.
    void query(core::Vec3 lo, core::Vec3 hi, std::vector<const Instance*>& out) const;
    size_t triangleCount() const;

    // A ray hit: the point, the triangle's world normal, the fraction of the segment, the instance
    // and its triangle (element, index in it).
    struct RayHit {
        core::Vec3 point, normal;
        f32 fraction = 1;
        const Instance* cob = nullptr;
        u32 element = 0, triangle = 0;
    };
    // [I] A stand-in for the gamecode's ray against "Physics Main World" (physics::Interface
    // vt+0x84, 0x7336A0; the cast hit keeps the point at +0x1C and the normal at +0x28): MOTION
    // isn't implemented, and the level's MOTION bodies are built from the same .geo meshes as its
    // COBs (DEC_TOPO_Subway_Stairs.mtn and .coi name the same mesh). For each of the COBs the DYN
    // collides with, those of the objects in `ignored` (keys) left out, its nearest triangle whose
    // front the segment origin → origin + delta crosses (of equal ones the last), into `hits` in the
    // instances' order. deviations.md T8.
    void rayCastEach(core::Vec3 origin, core::Vec3 delta, std::vector<RayHit>& hits,
                     const std::vector<u32>* ignored = nullptr) const;
    // [I] The same stand-in for a sphere sweep (physics::Interface vt+0x8C): the first contact of a
    // sphere of `radius` moving from origin along delta with those COBs' triangles (Wml's moving
    // sphere against a triangle, mth/wml.h; a sphere already touching one at the start hits at 0).
    // hit.fraction: the contact's fraction of delta.
    bool sphereCast(core::Vec3 origin, core::Vec3 delta, f32 radius, RayHit& hit,
                    const std::vector<u32>* ignored = nullptr) const;
};

// Loads the .coi, meshes and material lists of the scene's collision objects. An object is active
// when its control flags have 0x400 and not 0x20000000 (0x602FE0; the sector activity it also
// tests isn't modelled: every sector counts as active).
World buildWorld(const big::Library& lib, const std::vector<k3d::SceneCollisionObject>& objects);

// World box of a mesh-space box through a transform.
void transformBox(const mth::TrMatrix& m, core::Vec3 lo, core::Vec3 hi, core::Vec3& outLo, core::Vec3& outHi);

}  // namespace cob
