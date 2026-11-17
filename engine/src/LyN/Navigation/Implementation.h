#pragma once

#include <map>
#include <memory>
#include <set>
#include <vector>
#include <unordered_set>

#include "Abi/Navigation.h"
#include "Pilot/NavLinks.h"
#include "Pilot/NavMeshManager.h"
#include "Pilot/Pathfinder.h"

// Implementation (header): the exe's `navigation::` interface over Pilot (docs/formats/nav.md, Abi/Navigation.h).
//   Implementation          the gamecode's navigation: path objects, the links by client id and their state
//   EditorImplementation    what the engine's .nav and .nmo modifiers do with Pilot: load, place and destroy a .nav's
//                           meshes, add its navlinks, and the actors' lifecycle
// Was: Implementation.h (Implementation) and EditorImplementation.h (the editor interface, the second part).

namespace LyN::Navigation {

class PathImplementation;

// navigation::Implementation (0x70 bytes, constructor 0xB99A30, vtable 0xD1242C; its registry entry
// 0xD91F84, "navigation::Implementation" for "navigation::Interface"): the gamecode's navigation.
// Its constructor makes Pilot's managers (0x403980): the NavMeshManager, the Pathfinder and the
// GlobalNavLinksManager and ActorManager ([I] the thread pool is not made: paths are synchronous).
// The .nav world modifiers register their meshes and links through navigation::EditorImplementation.
class Implementation final : public ::navigation::Interface {
public:
    Implementation();
    ~Implementation();

    ::navigation::Path* pathNew() override;
    bool linkCreate(const ::navigation::LinkDescriptor* desc) override;
    bool linkRemove(u64 id) override;
    bool linkInfoGet(u64 id, ::navigation::LinkInfo* out) override;
    bool linkEnable(u64 id, bool on) override;
    bool linkStateSet(u64 id, u16 state) override;
    bool linkStateGet(u64 id, u16* state) override;
    u64 linkIdNext() override { return u64(nextLinkId_++); }

    LyN::Pilot::ActorManager& actors() { return actors_; }
    const LyN::Pilot::ActorManager& actors() const { return actors_; }
    LyN::Pilot::NavMeshManager& meshes() { return meshes_; }
    const LyN::Pilot::NavMeshManager& meshes() const { return meshes_; }
    LyN::Pilot::Pathfinder& pathfinder() { return pathfinder_; }
    LyN::Pilot::GlobalNavLinksManager& links() { return links_; }

    // 0xB9A5F0: a link made from a descriptor (the gamecode's, through vt+0x10, and the .nav's LyN
    // links, through EditorInterface vt+0x60)
    bool linkMake(const ::navigation::LinkDescriptor& desc);

    // the path object releases itself through this (0xBC5380: unregistered from the list)
    void release(PathImplementation* path);

private:
    // A client's first link and its layer (the calls by client id), null without one
    const LyN::Pilot::NavLink* firstLink(u64 id, u8* layer) const;
    LyN::Pilot::ActorManager actors_;        // DAT_00DF831C
    LyN::Pilot::NavMeshManager meshes_;      // DAT_00DF8320
    LyN::Pilot::Pathfinder pathfinder_;      // DAT_00DF8318
    LyN::Pilot::GlobalNavLinksManager links_;  // DAT_00DF8314
    u32 nextLinkId_ = 1;                // +4
    std::set<u64> created_;             // +8: the links vt+0x10 made
    std::map<u64, u8> layerOf_;         // +0x30: the links' layers by client id
    std::vector<std::unique_ptr<PathImplementation>> paths_;  // the path objects' list (0xB98DD0)
};

}  // namespace LyN::Navigation

namespace LyN::Resource {
class Reader;
}

// navigation::EditorImplementation (constructor 0xB9DF50, vtable 0xD13528; the exe's
// navigation::EditorInterface, DAT_00DBC3D8): what the engine's .nav and .nmo modifiers do with
// Pilot: load a .nav's Pilot blob into the NavMeshManager, destroy a non-master .nav's meshes, add
// its navlinks. The gamecode never asks for it.
namespace LyN::Navigation {

class Implementation;

class EditorImplementation {
public:
    explicit EditorImplementation(Implementation& navigation) : navigation_(navigation) {}

    // Actor lifecycle: vt+0x28/0x2C/0x3C, 0xB9FB10 / 0xBA0290 / 0xB9FAD0.
    bool actorHasMeshes(u16 id) const;  // vt+0x30, 0xB9F440
    bool actorAdd(u16 id, const void* owner, const Gear::Mat4& frame);
    void actorRemove(u16 id, const void* owner);
    void actorPlace(u16 id, const void* owner, const Gear::Mat4& frame);

    // vt+0xC (0xBC6340): u16 nbNavmeshes, u16 version (below 3 nothing more is read), then each
    // mesh (NavMeshManager vt+8); its id into `ids`. False at the first mesh refused, the rest
    // unread.
    bool loadBlob(LyN::Resource::Reader& reader, std::vector<u64>* ids);
    void place(const std::vector<u64>& ids, const Gear::Mat4& owner);

    // vt+0x20 (0xB9EEF0): the meshes of `ids` that ride no actor destroyed
    // (NavMeshManager::DestroyNavMesh), their ids remembered as gone but valid
    void destroyStatic(const std::vector<u64>& ids);

    // vt+0x10 (0xBA0530): an id gone that way, or a mesh that exists and whose actor, if it has
    // one, exists.
    bool isValid(u64 id) const;

    // vt+0x14 (0xBA0140): ids released: a gone one forgotten, the others destroyed
    void release(const std::vector<u64>& ids);

    // vt+0x60 (0xB9EE40 → 0xB9A5F0): a .nav's LyN navlink added as the gamecode's are
    bool navLinkAdd(const ::navigation::LinkDescriptor& desc);

private:
    Implementation& navigation_;
    std::unordered_set<u64> gone_;  // +4
};

}  // namespace LyN::Navigation
