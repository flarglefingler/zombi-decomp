// The session's area change: the loader's commit of another level state (wor::Loading's swap;
// docs/gameplay/flow/streaming.md 4, docs/deviations.md T80).

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <unordered_set>

#include "cob/cob.h"
#include "core/log.h"
#include "tools/player_session.h"
#include "wor/group.h"

namespace tools {

bool PlayerSession::levelSwap(u32 state) {
    using Clock = std::chrono::steady_clock;
    const auto begun = Clock::now();
    auto mark = [&]() { return std::chrono::duration<double, std::milli>(Clock::now() - begun).count(); };
    const big::Library& library = objects_.library();
    // The new state's worlds: its slot 0, which the load creates (0x611920), and every slot's, which
    // the commit keeps (0x613670); [I] the kit groups left out as the boot's load leaves them (the
    // tools' kits, docs/deviations.md T10)
    const std::vector<u32> load = wor::worldsToLoad(library, state);
    const std::vector<u32> named = wor::worldsToLoad(library, state, true);
    if (load.empty()) {
        LOG_ERROR("loading: %08X (%s): no world to load", state, library.nameOf(state).c_str());
        return false;
    }
    const std::unordered_set<u32> keep(named.begin(), named.end());
    std::vector<u32> worlds;  // the kept ones in their order, then the new ones
    std::unordered_set<u32> dropped;
    for (u32 w : levelWorlds_) {
        if (keep.count(w))
            worlds.push_back(w);
        else
            dropped.insert(w);
    }
    std::unordered_set<u32> added;
    for (u32 w : load)
        if (std::find(worlds.begin(), worlds.end(), w) == worlds.end()) {
            worlds.push_back(w);
            added.insert(w);
        }
    LOG_INFO("loading: %s: %zu worlds kept, %zu dropped, %zu added", library.nameOf(state).c_str(),
             worlds.size() - added.size(), dropped.size(), added.size());
    if (dropped.empty() && added.empty()) {
        // (the same worlds: an area's states that share their slot 0, nothing to build again)
        state_ = state;
        stateWorlds_ = load;
        return true;
    }

    // The unload (0x610FD0): the dropped worlds' objects and own modifiers, their navigation meshes and
    // MOTION's level statics
    const size_t copies = objects_.copiesDropped();
    const size_t gone = objects_.worldsDrop(dropped);
    for (size_t i = 0; i < navModifiers_.size();) {
        if (dropped.count(navWorlds_[i])) {
            navModifiers_[i]->unload();
            navModifiers_.erase(navModifiers_.begin() + i);
            navWorlds_.erase(navWorlds_.begin() + i);
        } else {
            i++;
        }
    }
    for (size_t i = 0; i < levelMotion_.size();) {
        if (dropped.count(levelMotionWorlds_[i])) {
            levelMotion_.erase(levelMotion_.begin() + i);
            levelMotionWorlds_.erase(levelMotionWorlds_.begin() + i);
        } else {
            i++;
        }
    }
    std::erase_if(levelBodies_, [&](const k3d::SceneAiObject& b) { return dropped.count(b.worldKey) != 0; });
    const double dropMs = mark();

    // [I] The level built again for the kept and new worlds (the exe adds the new worlds with their
    // sectors, 0x60E420): the scene, the collision, the sectors; the kept objects linked and placed again
    auto scene = std::make_unique<k3d::Scene>(k3d::buildScene(objects_.assets(), worlds));
    const double sceneMs = mark();
    auto collision = std::make_unique<cob::World>(cob::buildWorld(library, scene->collisionObjects));
    const double collisionMs = mark();
    objects_.levelSet(objects_.collision() ? collision.get() : nullptr, &scene->sectors, &scene->placedObjects);
    projectors_.setSectors(&scene->sectors);
    levelObjects_ = &scene->aiObjects;
    levelZones_ = &scene->zoneObjects;
    levelPlaced_ = &scene->placedObjects;

    // The new worlds' content: their navigation (the world's load, 0x60E2F0), their objects (the
    // commit's init of the new objects, 0x60D9F0: [I] all at once), MOTION's statics and props, then
    // their own modifiers, initialised (as the boot's load, after the objects)
    for (u32 w : load) {
        if (!added.count(w)) continue;
        for (auto& m : nav::Modifier::loadWorld(library, w, navEditor_)) {
            navModifiers_.push_back(std::move(m));
            navWorlds_.push_back(w);
        }
    }
    const double navMs = mark();
    auto inAdded = [&](const std::vector<k3d::SceneAiObject>& from) {
        std::vector<k3d::SceneAiObject> out;
        for (const k3d::SceneAiObject& o : from)
            if (added.count(o.worldKey)) out.push_back(o);
        return out;
    };
    size_t taken = objects_.loadLevel(inAdded(scene->aiObjects));
    taken += objects_.loadLevelZones(inAdded(scene->zoneObjects));
    const double objectMs = mark();
    std::vector<k3d::SceneMotionObject> motion;
    for (const k3d::SceneMotionObject& m : scene->motionObjects)
        if (added.count(m.worldKey)) motion.push_back(m);
    const size_t bodies = levelBodies_.size();
    setLevelMotion(library, motion);
    const std::vector<k3d::SceneAiObject> props(levelBodies_.begin() + std::ptrdiff_t(bodies), levelBodies_.end());
    taken += objects_.loadLevelBodies(props);
    const double motionMs = mark();
    size_t modifiers = 0;
    for (u32 w : load)
        if (added.count(w)) modifiers += objects_.loadWorldModifiers(w, true);
    LOG_INFO("loading: %zu level objects dropped (and %zu copies they made), %zu taken in, %zu world modifiers", gone,
             objects_.copiesDropped() - copies, taken, modifiers);

    state_ = state;
    stateWorlds_ = load;
    levelWorlds_ = std::move(worlds);
    levelScenes_.push_back(std::move(scene));
    levelCollisions_.push_back(std::move(collision));
    if (levelChanged_) levelChanged_(*levelScenes_.back(), *levelCollisions_.back());
    if (std::getenv("ZD_LOAD_PROFILE"))
        LOG_INFO("ZD_LOAD_PROFILE %s: total %.1f ms; drop %.1f, scene %.1f, collision %.1f, nav %.1f, "
                 "objects %.1f, motion %.1f, modifiers+callback %.1f", library.nameOf(state).c_str(), mark(),
                 dropMs, sceneMs - dropMs, collisionMs - sceneMs, navMs - collisionMs,
                 objectMs - navMs, motionMs - objectMs, mark() - motionMs);
    return true;
}

}  // namespace tools
