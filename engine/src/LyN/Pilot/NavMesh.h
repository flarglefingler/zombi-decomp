#pragma once

#include <array>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "Pilot/nav_index.h"
#include "Pilot/Vec4.h"

namespace LyN::Resource {
class Reader;
}

// Pilot::NavMesh (Pilot 3.18.01, linked into the exe; constructor 0x426B80, vtable 0xD247D8): one
// navmesh, the triangles of one generated layer of a .nav (docs/formats/nav.md 2.1). Loaded from the
// .nav's Pilot blob (0x427570), registered with the NavMeshManager, which gives it its index.
namespace LyN::Pilot {

class NavMeshManager;
class ActorManager;

// A triangle (0x30 bytes in memory, 0x4342D0).
struct Triangle {
    std::array<u32, 3> v{};          // +0: vertex indices, counter-clockwise from +Z in the data
    std::array<u32, 3> neighbour{};  // +0xC: across the edge (v[i], v[i+1]), (mesh index << 16) |
                                     // triangle, 0xFFFFFFFF none (0x4066A0)
    u8 areaType = 0;                 // +0x18: an index into the .nav's area names
    u8 mask = 0;                     // +0x19 [I name]: tested against a request's mask byte
    u8 flags = 0;                    // +0x1A: bits 0..2 the file's edge flags; bit 3 impassable,
                                     // bit 4 the area type is tested (0x436CE0)
    Vec4 centre;                     // +0x20: the vertices' mean (the file's)
};

// What the box shape of NavMeshManager vt+0xC4 / NavMesh vt+0x8C asks for (0x42DB60; the request
// 0x44D2F0 builds): the triangles of the layer's meshes that meet an oriented box, passable by the
// request's area bytes.
struct BoxQuery {
    u32 surface = 0xFFFFFFFF;  // +4: tested against a mesh's kind (+0x11C)
    u8 layer = 0;              // +9
    u8 patchType = 0xFF;       // +0x1C: compared with an area-tested triangle's area type
    u8 areaMask = 0xFF;        // +0x1D: a mask the triangles' mask byte must share
    Vec4 centre;               // the box: its centre, its axes (the rows of the matrix 0x402ED0 builds)
    Vec4 axis[3];
    Vec4 half;                 // and its half extents along them
};

class NavMesh {
public:
    // The load (0x427570) through the Pilot stream adapter (vtable 0xD1C758: bools are u32 on disk).
    // The manager gives the mesh's id its index (vt+0x30, +0xB0). Throws core::LoadError where the
    // exe refuses the mesh: a version below 0x82, an id the manager holds, an area type size other
    // than 1.
    static std::unique_ptr<NavMesh> load(LyN::Resource::Reader& r, NavMeshManager& manager);

    u64 id() const { return id_; }                // +0xB8 (vt+4)
    u16 index() const { return index_; }          // +0xB0 (vt+8, 0x426750)
    u8 layer() const { return layer_; }           // +0x1F8
    i32 actorId() const { return actorId_; }      // +0x114 (vt+0x18)
    i32 kind() const { return kind_; }            // +0x11C (vt+0x20)

    // vt+0x10 (0x42B170): it moves with an actor (or its kind is 2 or 4).
    void actorsSet(const ActorManager* actors) { actors_ = actors; }
    Gear::Mat4 frame() const;  // vt+0x14, 0x42ADE0: actor frame, then kind-2/4 local frame
    Vec4 toWorld(Vec4 point) const;
    Vec4 toLocal(Vec4 point) const;
    Vec4 directionToWorld(Vec4 direction) const;
    Vec4 directionToLocal(Vec4 direction) const;
    std::pair<Vec4, Vec4> worldBounds() const;
    bool isMoving() const { return actorId_ != -1 || kind_ == 2 || kind_ == 4; }
    f32 agentRadius() const { return agentRadius_; }  // +0x1E8
    f32 agentHeight() const { return agentHeight_; }  // +0x1EC

    // vt+0x60 (0x426AA0): the agent's radius in whole voxel cells, and one more
    f32 erosion() const;

    u32 triangleCount() const { return u32(triangles_.size()); }

    // vt+0x6C (0x426A80): null past the end
    const Triangle* triangle(u32 i) const { return i < triangles_.size() ? &triangles_[i] : nullptr; }

    // vt+0xF0 (0x426820): a vertex's position (w 0)
    const Vec4& vertex(u32 i) const { return vertices_[i].pos; }
    u32 vertexCount() const { return u32(vertices_.size()); }
    u32 valence(u32 i) const { return vertices_[i].valence; }

    // vt+0x70 (0x42A0E0): the neighbour across edge `edge` of triangle `tri` (mesh index, triangle)
    void neighbour(u16 tri, u32 edge, u16* meshIndex, u16* triOut) const {
        const u32 n = triangles_[tri].neighbour[edge];
        *triOut = u16(n);
        *meshIndex = u16(n >> 16);
    }

    // vt+0x74 (0x429C60): the triangle's unit normal, (v2 − v1) × (v0 − v1) normalised (0x40A230)
    Vec4 normal(u16 tri) const;

    // The bounding box of the vertices (the partitioner's, NavMeshOrganizer: [I] its tree isn't
    // traced, the box stands in for its cells).
    const Vec4& boundsMin() const { return min_; }
    const Vec4& boundsMax() const { return max_; }

    // The .nav owner's matrix applied by 0x833CC0 through EditorInterface vt+0x3C/+0x58.
    // The host stores static vertices in world space after placement.
    void place(const Gear::Mat4& owner);

    // vt+0x8C (0x42DB60, the box shape): the triangles meeting the box, as (mesh index << 16) |
    // triangle, appended in index order (nav_mesh_query.cpp). [I] The partitioner's quadtree isn't
    // reproduced (T31): every triangle is tested.
    void queryBox(const BoxQuery& q, std::vector<u32>* hits) const;

    // The mesh as a candidate of that query: the layer, the kind against the surface, the box's
    // bounds meeting the mesh's (0x424340)
    bool meetsBox(const BoxQuery& q) const;

    // +0x118 (vt+0x24, 0x4268C0): a word the loader reads after the matrix (version 0x83 and up);
    // the navlinks' ids hash it
    u32 word118() const { return word118_; }

    // vt+0x84 (0x428110): the endpoint located on this mesh (nav_mesh_locate.cpp).
    bool locate(const PathEndpoint& endpoint, NavIndex* out, bool allowNear) const;

    // 0x4282A0: the near search alone (the manager's hint mesh, tried last)
    bool locateNear(const PathEndpoint& endpoint, NavIndex* out) const;

private:
    struct Vertex {
        Vec4 pos;
        u32 valence = 0;  // +0x10, the low 7 bits
    };

    // nav_mesh_locate.cpp
    bool locateVertical(const PathEndpoint& e, NavIndex* out, std::vector<u16>* candidates) const;
    bool locateHint(const PathEndpoint& e, NavIndex* out, u32 tried[3]) const;
    bool locateNearest(const PathEndpoint& e, NavIndex* out, const std::vector<u16>* candidates) const;
    void gatherCandidates(const PathEndpoint& e, std::vector<u16>* out) const;
    bool passable(const Triangle& t, const PathEndpoint& e) const;
    bool hitTriangle(bool vertical, u16 tri, const PathEndpoint& e, NavIndex* out) const;

    const ActorManager* actors_ = nullptr;
    u32 version_ = 0;
    u64 id_ = 0;
    u16 index_ = 0xFFFF;
    std::vector<Vertex> vertices_;
    std::vector<Triangle> triangles_;
    i32 actorId_ = -1;
    i32 kind_ = 0;
    u32 word118_ = 0;
    std::array<f32, 16> matrix_{};
    f32 agentRadius_ = 0, agentHeight_ = 0, cellSize_ = 0, cellHeight_ = 0;
    u8 layer_ = 0;
    Vec4 min_, max_;
};

}  // namespace LyN::Pilot
