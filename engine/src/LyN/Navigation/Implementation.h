#pragma once

#include <map>
#include <memory>
#include <set>
#include <vector>

#include "Abi/Navigation.h"
#include "Pilot/global_nav_links_manager.h"
#include "Pilot/ActorManager.h"
#include "Pilot/NavMeshManager.h"
#include "Pilot/Pathfinder.h"

// navigation::Implementation (0x70 bytes, constructor 0xB99A30, vtable 0xD1242C; its registry entry
// 0xD91F84, "navigation::Implementation" for "navigation::Interface"): the gamecode's navigation.
// Its constructor makes Pilot's managers (0x403980): the NavMeshManager, the Pathfinder and the
// GlobalNavLinksManager and ActorManager ([I] the thread pool is not made: paths are synchronous).
// The .nav world modifiers register their meshes and links through navigation::EditorImplementation.
namespace LyN::Navigation {

class PathImplementation;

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
