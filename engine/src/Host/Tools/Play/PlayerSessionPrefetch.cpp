// The session's prefetch of the later slots: the loader thread's units of work (docs/gameplay/flow/streaming.md 3.1,
// docs/deviations.md T80). The walk is wor::Prefetch's (the exe's idle step 0x613C00); this is what a unit does.
//   prefetchEnable: the walk hooked to the loader, once the window loads asynchronously
//   prefetchStart, prefetchFinished: a unit run on a thread of its own, and its end
//   prefetchAssetsRelease: the parsed files let go with the worlds a commit drops
//
// A unit reads files and parses them into the loader's own asset cache (`loaderAssets_`), no engine state: it
// never touches the world, the objects, the renderer or the sound system, so it can run while the frames go on.

#include "Tools/Play/PlayerSession.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <future>
#include <memory>
#include <optional>
#include <vector>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Types.h"
#include "K3D/Scene.h"
#include "World/Prefetch.h"
#include "World/World.h"

namespace Host::Tools {

namespace {

// A world's files as the loader's first step reads them (0x60E940: the reader loads the world's file, the world's
// load callback 0x6A35F0 lists its objects and reads theirs)
size_t worldFilesRead(const LyN::BigFile::Library& library, u32 worldKey) {
    const std::optional<std::vector<u8>> bytes = library.read(worldKey);
    if (!bytes) return 0;

    const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::vector<u8>(*bytes)));
    size_t objects = 0;
    for (u32 objectKey : world.objectKeys) {
        if (library.read(objectKey)) objects++;
    }

    return objects;
}

const char* kindName(LyN::World::Prefetch::Unit::Kind kind) {
    switch (kind) {
        case LyN::World::Prefetch::Unit::Kind::Group:
            return "group";
        case LyN::World::Prefetch::Unit::Kind::World:
            return "load";
        case LyN::World::Prefetch::Unit::Kind::Init:
            return "init";
    }

    return "";
}

}  // namespace

void PlayerSession::prefetchEnable() {
    if (loaderAssets_) return;

    // ZD_PREFETCH=0 keeps the loads as they were before the prefetch
    const char* choice = Gear::switchGet("ZD_PREFETCH");
    if (choice && std::strcmp(choice, "0") == 0) return;

    loaderAssets_ = std::make_shared<LyN::K3D::Assets>(objects_.library());
    auto walk = std::make_unique<LyN::World::Prefetch>(objects_.library(), [this](u32 worldKey) {
        return std::find(levelWorlds_.begin(), levelWorlds_.end(), worldKey) != levelWorlds_.end();
    });

    loading_.setPrefetch(
        std::move(walk), [this](const LyN::World::Prefetch::Unit& unit) { prefetchStart(unit); },
        [this] { return prefetchFinished(); });
}

void PlayerSession::prefetchStart(const LyN::World::Prefetch::Unit& unit) {
    const LyN::BigFile::Library* library = &objects_.library();
    const std::shared_ptr<LyN::K3D::Assets> assets = loaderAssets_;

    prefetchJob_ = std::async(std::launch::async, [library, assets, unit] {
        // The player waits for nothing here: the background class, below the load's own worker
        Gear::setThreadQos(Gear::ThreadQos::Utility);

        const auto begun = std::chrono::steady_clock::now();
        const u32 world = unit.kind == LyN::World::Prefetch::Unit::Kind::Group ? unit.first : unit.key;
        size_t files = 0;

        try {
            if (world && unit.kind == LyN::World::Prefetch::Unit::Kind::Init) {
                // the world's objects initialised (0x60F9B0 -> 0x6A2C40...): their visuals, materials and lights
                // parsed, as the scene's build asks for them
                const LyN::K3D::Scene scene = LyN::K3D::buildScene(*assets, {world}, LyN::K3D::BuildActivity::AsLoaded);
                files = scene.objectCount;
            } else if (world) {
                files = worldFilesRead(*library, world);
            }
        } catch (const std::exception& error) {
            LOG_ERROR("prefetch: world %08X: %s", world, error.what());
        }

        if (Gear::traceOn(Gear::Channel::LoadProfile)) {
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
            Gear::traceWrite(Gear::Channel::LoadProfile, "ZD_LOAD_PROFILE prefetch %s %s %s: %zu objects, %.1f ms\n",
                             kindName(unit.kind), library->nameOf(unit.key).c_str(),
                             world ? library->nameOf(world).c_str() : "-", files, ms);
        }
    });
}

bool PlayerSession::prefetchFinished() {
    if (!prefetchJob_.valid()) return true;
    if (prefetchJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;

    try {
        prefetchJob_.get();
    } catch (const std::exception& error) {
        LOG_ERROR("prefetch: %s", error.what());
    }

    return true;
}

void PlayerSession::prefetchRequested(u32 state) {
    // a request ends the walk in flight (0x614410, which Loading::request has made by now)
    const LyN::World::Prefetch* walk = loading_.prefetch();
    if (!walk || !Gear::traceOn(Gear::Channel::LoadProfile)) return;

    Gear::traceWrite(Gear::Channel::LoadProfile,
                     "ZD_LOAD_PROFILE prefetch request for %s: %zu worlds held, %zu groups cached, %zu carried\n",
                     objects_.library().nameOf(state).c_str(), walk->held().size(), walk->cache().size(),
                     walk->carried().size());
}

void PlayerSession::prefetchAssetsRelease() {
    // [I] The loader's parsed files go with the worlds a commit drops (an area change): the exe holds a loaded world
    // until a commit's unload names it (0x610FD0), the host's cache has no per-world owner (docs/deviations.md T80)
    if (!loaderAssets_) return;

    loaderAssets_ = std::make_shared<LyN::K3D::Assets>(objects_.library());
    if (LyN::World::Prefetch* walk = loading_.prefetch()) walk->loadedReleased();
}

}  // namespace Host::Tools
