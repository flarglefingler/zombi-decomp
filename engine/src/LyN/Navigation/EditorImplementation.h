#pragma once

#include <unordered_set>
#include <vector>

#include "Abi/Navigation.h"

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
    bool loadBlob(LyN::Resource::Reader& r, std::vector<u64>* ids);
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
