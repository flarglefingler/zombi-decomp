#pragma once

#include <map>
#include <memory>
#include <set>
#include <vector>

#include "abi/navigation.h"
#include "pilot/global_nav_links_manager.h"
#include "pilot/actor_manager.h"
#include "pilot/nav_mesh_manager.h"
#include "pilot/pathfinder.h"

// navigation::Implementation (0x70 bytes, constructor 0xB99A30, vtable 0xD1242C; its registry entry
// 0xD91F84, "navigation::Implementation" for "navigation::Interface"): the gamecode's navigation.
// Its constructor makes Pilot's managers (0x403980): the NavMeshManager, the Pathfinder and the
// GlobalNavLinksManager and ActorManager ([I] the thread pool is not made: paths are synchronous).
// The .nav world modifiers register their meshes and links through navigation::EditorImplementation.
namespace navigation {

class Path;

class Implementation final : public Interface {
public:
    Implementation();
    ~Implementation();

    zd_Path* zd_PathNew() override;
    bool zd_LinkCreate(const zd_LinkDescriptor* desc) override;
    bool zd_LinkRemove(u64 id) override;
    bool zd_LinkInfoGet(u64 id, zd_LinkInfo* out) override;
    bool zd_LinkEnable(u64 id, bool on) override;
    bool zd_LinkStateSet(u64 id, u16 state) override;
    bool zd_LinkStateGet(u64 id, u16* state) override;
    u64 zd_LinkIdNext() override { return u64(nextLinkId_++); }

    pilot::ActorManager& actors() { return actors_; }
    const pilot::ActorManager& actors() const { return actors_; }
    pilot::NavMeshManager& meshes() { return meshes_; }
    const pilot::NavMeshManager& meshes() const { return meshes_; }
    pilot::Pathfinder& pathfinder() { return pathfinder_; }
    pilot::GlobalNavLinksManager& links() { return links_; }

    // 0xB9A5F0: a link made from a descriptor (the gamecode's, through vt+0x10, and the .nav's LyN
    // links, through EditorInterface vt+0x60)
    bool linkMake(const zd_LinkDescriptor& desc);

    // the path object releases itself through this (0xBC5380: unregistered from the list)
    void release(Path* path);

private:
    // A client's first link and its layer (the calls by client id), null without one
    const pilot::NavLink* firstLink(u64 id, u8* layer) const;
    pilot::ActorManager actors_;        // DAT_00DF831C
    pilot::NavMeshManager meshes_;      // DAT_00DF8320
    pilot::Pathfinder pathfinder_;      // DAT_00DF8318
    pilot::GlobalNavLinksManager links_;  // DAT_00DF8314
    u32 nextLinkId_ = 1;                // +4
    std::set<u64> created_;             // +8: the links vt+0x10 made
    std::map<u64, u8> layerOf_;         // +0x30: the links' layers by client id
    std::vector<std::unique_ptr<Path>> paths_;  // the path objects' list (0xB98DD0)
};

}  // namespace navigation
