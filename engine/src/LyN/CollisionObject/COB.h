#pragma once

// COB (header): the collision object, the engine's .coi modifier (object reference role 20) and the collision meshes
// the DYN character controller sweeps against.
//   CobFile / parseCob     the .coi (COB v27, loader 0x74CF40): flags, mesh key, two material-list keys, type,
//                          crossable
//   Geometry / buildGeometry  a collision mesh (the .geo parts collision reads): points, elements, face normals
//                             (0x7BA650 snaps them in place at the first test), per-triangle game materials,
//                             bounding volume (0x6B3CB0), edge adjacency (0x52A5D0, geo+0x88)
//   Instance / World / buildWorld  one COB placed in a level and the set of them with the box query that stands in
//                             for the game's sweep-and-prune broadphase (SnP_Manager)
//   transformBox           the world box of a mesh-space box through a transform
// Specified by docs/formats/physics.md, sections 1-3.

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "CollisionObject/CollisionModifier.h"
#include "K3D/Visibility.h"
#include "K3D/Visual/Visual.h"
#include "Math/Vectors.h"
#include "Resource/ResourceContainer.h"
#include "SweepAndPrune/Body.h"
#include "SweepAndPrune/Manager.h"

// Forward declarations: the archive library the loader reads through and the scene's collision-object list.
namespace LyN::BigFile {
class Library;
}
namespace LyN::K3D {
struct SceneCollisionObject;
}

// COB: collision objects (Jade's COB, JD4 COB_*.cpp). A COB is a modifier (object reference role 20,
// .coi) naming a collision mesh (.geo) and two game-material lists. The DYN character controller
// sweeps its spheres against them. Format and behaviour: docs/formats/physics.md, sections 1-3.
namespace LyN::CollisionObject {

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

CobFile parseCob(const LyN::Resource::Resource& resource);  // throws core::LoadError

// A collision mesh: the parts of the .geo (K3D_geometric) that collision reads.
struct Geometry {
    std::vector<Gear::Vec3> points;  // geo+0x30
    struct Element {                 // geo+0x6C, 0x1C bytes each
        u16 materialId = 0;          // +4: the visual material (RAY_MatIdGet)
        u16 flags = 0;               // +6
        std::vector<std::array<u16, 3>> triangles;  // +8: the point indices (the first 3 of 15 u16)

        // +0xC: face normals as the file has them; empty: the element is skipped. 0x7BA650 snaps a
        // triangle's in place (components under 1e-5 become 0) at its first test, so a neighbour the
        // mesh reaper reads before then is unsnapped: `snapped` marks the tested ones
        std::vector<Gear::Vec3> normals;
        mutable std::vector<u8> snapped;
    };

    std::vector<Element> elements;
    std::vector<u32> firstTriangle;  // per element, the global index of its first triangle
    u32 triangleCount = 0;           // 0x512040

    // Per-triangle game-material ids (geo+0x8C): per element, per triangle, {layer 0, layer 1}.
    // Empty when the file has none (then every id is 0 and the crossable filter is off).
    std::vector<std::vector<std::pair<u16, u16>>> materials;
    LyN::K3D::Octree octree;  // no nodes: the triangles are tested one by one

    // The visual's bounding volume (geo+0x10), mesh space: the broadphase box (0x6B3CB0).
    Gear::Vec3 boundsMin, boundsMax;

    // 0x7BA650's first lines: the triangle's normal with its components under 1e-5 set to 0, in
    // place (the mesh is shared by every COB that names it), as the exe does at each test
    const Gear::Vec3& normalSnapped(u32 element, u32 triangle) const;

    // 0x511E00: a triangle's id in a layer (0 or 1), 0 when absent.
    u16 materialId(int layer, u32 element, u32 triangle) const;

    // Edge adjacency (geo+0x88, 0x52A5D0), built on first use: for each triangle and each edge k
    // (points k and (k+1) % 3), the last other triangle in element and triangle order that has both
    // points; tri −1 / element 0xFFFF when there's none. The mesh reaper walks it.
    struct Adjacent {
        static constexpr u32 kNoTriangle = 0xFFFFFFFF;  // tri[k] when edge k has no neighbour (−1)
        static constexpr u16 kNoElement = 0xFFFF;       // elem[k] when edge k has no neighbour

        u32 tri[3] = {kNoTriangle, kNoTriangle, kNoTriangle};
        u16 elem[3] = {kNoElement, kNoElement, kNoElement};
    };

    const std::vector<std::vector<Adjacent>>& adjacency() const;

private:
    mutable std::vector<std::vector<Adjacent>> adjacency_;
    mutable bool adjacencyBuilt_ = false;
};

// Builds a collision mesh from a parsed .geo. Throws core::LoadError when it has no triangles.
Geometry buildGeometry(const LyN::K3D::GeometricMesh& mesh);

// A COB placed in the level: one object's role-20 component. It is also the body of the sweep-and-prune reference the
// exe's COB modifier holds (+0x2C, SweepAndPrune/Body.h): its box from the mesh's bounds turned by the object's
// transform (0x6B3CB0), its positions the object's.
struct Instance final : public LyN::SweepAndPrune::Body {
    u32 objectKey = 0;
    u32 coiKey = 0;
    std::string name;  // the object's file name, for logs and tools
    CobFile cob;
    std::shared_ptr<const Geometry> geometry;
    std::shared_ptr<const GameMaterialList> gml, gml2;  // null: none (the default material)
    LyN::Math::TrMatrix matrix;     // the object's transform (obj+0x74)
    LyN::Math::TrMatrix oldMatrix;  // its old transform (0x633B20): the same while nothing moves it
    u32 controlFlags = 0;     // the object's mu32_ControlFlags

    // 0x602FE0's flags (see World); a run-time object's follow it (CollisionObject/CollisionModifier.h)
    bool active = true;

    // The object's sectors (obj+0x3C, count +0x4C), which 0x602FE0 tests against the sectors' update
    // counters; a linked run-time object's own are read instead (Dynamics/DynamicsModifier.cpp)
    LyN::K3D::SectorList sectors;

    // Linked to a run-time object's collision modifier (CollisionObject/CollisionModifier.h): it follows that object
    bool followsObject = false;

    // [I] The collision modifier it's linked to (a DYN report's COB, DYN_ReportGetI field 206 is that
    // modifier in the exe: MDF_OwnerGet gives its object); null for a level's COB no object runs
    void* modifier = nullptr;
    Gear::Vec3 boxMin, boxMax;  // world box: the bounding volume through the matrix

    // The run-time applied bit the object's initialisation gave it (0x632250 / 0x632BA0), whatever the inactive bit
    // says: the reference exists (is not suspended) while it holds and the modifier applies
    bool applies = false;

    // The matrix of the object this instance follows (the linked modifier's owner), null for a level COB no object
    // runs: its position is the reference's, read when the endpoints take their values (0xB7FCC0 links the
    // pointer of the object's transform)
    const Gear::Mat4* objectMatrix = nullptr;

    // Body
    void boxUpdate() override;  // 0x6B3CB0
    u32 modifierType() const override { return LyN::SweepAndPrune::kModifierCollisionObject; }
    Gear::Vec3 position() const override;
    Gear::Vec3 oldPosition() const override;
};

// Every COB of the loaded worlds. The DYN takes its candidates here (the game uses a
// sweep-and-prune broadphase, SnP_Manager, whose pairs are a subset of the boxes that overlap).
class World {
public:
    World() = default;
    World(World&&) = default;
    World& operator=(World&&) = default;
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // The instances' references leave the manager before the instances go (a DYN may keep the manager alive)
    ~World();

    std::vector<Instance> instances;

    // The sweep-and-prune manager the instances' references (and the DYNs') live in: the exe has one, sized by
    // default.cfg's SNP_SizeColmapZDM (3600 references). Shared with the DYNs that hold a reference in it, so that it
    // outlives the world when a character does.
    std::shared_ptr<LyN::SweepAndPrune::Manager> snp;

    // The instances whose world box overlaps [lo, hi], in the order they were added.
    void query(Gear::Vec3 lo, Gear::Vec3 hi, std::vector<const Instance*>& out) const;
    size_t triangleCount() const;
};

// Loads the .coi, meshes and material lists of the scene's collision objects. An object is active
// when its run-time control flags have 0x400 and not 0x20000000 (0x602FE0; the sector activity it
// also tests isn't modelled: every sector counts as active). The run-time 0x400 is the object
// initialisation's (k3d::SceneCollisionObject::applied: from the file's 0x4, 0x632250 → 0x632BA0),
// not the file's 0x400, which 22 never-applied objects carry (docs/formats/physics.md 2.4).
World buildWorld(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneCollisionObject>& objects);

// World box of a mesh-space box through a transform.
void transformBox(const LyN::Math::TrMatrix& matrix, Gear::Vec3 lo, Gear::Vec3 hi, Gear::Vec3& outLo,
                  Gear::Vec3& outHi);

}  // namespace LyN::CollisionObject
