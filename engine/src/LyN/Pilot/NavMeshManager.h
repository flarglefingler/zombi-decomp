#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "Pilot/NavLinks.h"
#include "Pilot/NavMesh.h"
#include "Gear/Math/Math.h"

// NavMeshManager (header): the two registries of Pilot's navmeshes. ActorManager holds the frames of the actors that
// carry a moving navmesh, by actor id, with a revision that counts every change. NavMeshManager holds the registered
// navmeshes by id and by index, puts a request's endpoint on them, answers the box query and keeps the navlinks.
// Was: ActorManager.h (ActorManager, now the first block) and NavMeshManager.h (NavMeshManager).

// (`LyN::Resource::Reader` is declared by NavMesh.h above; the file opens with its own namespace, which the symbol
// census scopes it by.)

namespace LyN::Pilot {

// ActorManager (0x403980, vtable 0xD23B78): navmesh frames indexed by actor id.
class ActorManager {
public:
    bool add(u16 id, const void* owner, const Gear::Mat4& frame);
    void remove(u16 id, const void* owner);
    void place(u16 id, const void* owner, const Gear::Mat4& frame);
    const Gear::Mat4* frame(i32 id) const;
    u64 revision() const { return revision_; }

private:
    struct Actor {
        const void* owner;
        Gear::Mat4 frame;
    };

    std::unordered_map<u16, Actor> actors_;
    u64 revision_ = 0;
};

// Pilot::NavMeshManager (0x9C bytes, constructor 0x40A8C0, vtable 0xD238F8; the exe's singleton
// DAT_00DF8320, made by navigation::Implementation's constructor through 0x403980): the registered
// navmeshes by id and by index, the locate of a request's endpoint on them, and the edges the
// pathfinder's portals are.
class NavMeshManager {
public:
    NavMeshManager();
    void actorsSet(const ActorManager* actors) { actors_ = actors; }
    u64 actorRevision() const;
    ~NavMeshManager();

    // vt+8 (0x40B8D0): a navmesh read from a .nav's Pilot blob and registered. Its id, or ~0 when
    // it's refused (an id already registered: "Try to load a NavMesh with an already registered
    // MeshID…", 0x427605) or can't be read, the rest of the blob then unread (0xBC6340).
    u64 load(LyN::Resource::Reader& reader);

    // vt+0x10 (0x40B2F0 → 0x40B3E0): the mesh of that id destroyed; false when there's none
    bool destroy(u64 id);

    // vt+0x2C: the index of an id, 0xFFFF if it never had one; vt+0x30 (0x40CD50): the index,
    // the next slot when the id is new
    u16 indexOf(u64 id) const;
    u16 indexFor(u64 id);

    // vt+0x28 (0x40FF50) / 0x40C480: a mesh by id, by index (null when destroyed or unknown)
    const NavMesh* mesh(u64 id) const;
    NavMesh* meshMutable(u64 id);
    const NavMesh* meshByIndex(u16 index) const;

    // 0x40FDD0: the mesh of a triangle id; 0x40DFF0 / vt+0xC0 (0x40DF40): the triangle
    const NavMesh* meshOf(u32 triangleId) const { return meshByIndex(u16(triangleId >> NavMesh::kMeshIndexShift)); }
    const Triangle* triangle(u32 triangleId) const;

    // Every registered mesh, by index.
    std::vector<const NavMesh*> meshes() const;

    // vt+0xB8 (0x40D810): `endpoint` located on the meshes of its layer, into `out`; with
    // `allowNear`, the nearest point within the endpoint's radius when no triangle is under it.
    bool locate(const PathEndpoint& endpoint, NavIndex* out, bool allowNear) const;

    // 0x40F9B0 → 0x423590: the meshes of the endpoint's layer met by its segment, by index
    void nearMeshes(const PathEndpoint& endpoint, std::vector<const NavMesh*>* out) const { query(endpoint, out); }

    // vt+0xC4 (0x4112D0): the triangles that meet a box, from the meshes of the layer that do
    // (NavMesh.cpp)
    void queryBox(const BoxQuery& boxQuery, std::vector<u32>* hits) const;

    // vt+0xCC (0x40E620): the edge triangle `triangleA` shares with `triangleB`, its two vertices in A's winding;
    // false when they aren't neighbours.
    bool portal(u32 triangleA, u32 triangleB, Vec4* left, Vec4* right) const;

    // --- The navlinks (NavLinks.cpp), held by the GlobalNavLinksManager ---
    void linksSet(GlobalNavLinksManager* links) { links_ = links; }
    GlobalNavLinksManager* links() const { return links_; }

    // vt+0x7C (0x40E910): a link made from its descriptor: a point link's two ends located on the
    // meshes of its layer (with the near search when `allowNear`; false, "Navlink [...] not found",
    // when one isn't), its Pilot id computed, and registered. True once its ends are located, even
    // when the id is refused as already registered (0x40E9A6, known-bugs.md #69)
    bool linkAdd(const NavLinkDesc& desc, bool allowNear);

    // vt+0x84 (0x40EE00): every link of a client on a layer removed
    bool linkRemove(u8 layer, u64 clientId);

    // vt+0x94 (0x40F140): the state of every link of a client on a layer; false without any
    bool linkStateSet(u8 layer, u64 clientId, u32 state);

    // vt+0x98 (0x40E0B0): a link by its Pilot id
    const NavLink* linkFind(u64 id) const;

    // vt+0xA0 (0x40E190): a client's links on a layer
    const std::vector<NavLink*>* linksOf(u8 layer, u64 clientId) const;

private:
    // 0x40F9B0 → NavMeshOrganizer (0x423590): the meshes of the endpoint's layer near it.
    void query(const PathEndpoint& endpoint, std::vector<const NavMesh*>* out) const;

    std::vector<std::unique_ptr<NavMesh>> byIndex_;  // +0x1C, null once destroyed
    std::unordered_map<u64, u16> indices_;
    const ActorManager* actors_ = nullptr;
    GlobalNavLinksManager* links_ = nullptr;  // (the exe's singleton, DAT_00DF8314)
};

}  // namespace LyN::Pilot
