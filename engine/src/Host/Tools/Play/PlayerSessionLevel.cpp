// The session's area change: the loader's commit of another level state (wor::Loading's swap;
// docs/gameplay/flow/streaming.md 4, docs/deviations.md T80).

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

#include "CollisionObject/COB.h"
#include "Gear/Logging/Log.h"
#include "Gear/Core/ThreadQos.h"
#include "K3D/world_visuals.h"
#include "Abi/AiModel.h"
#include "AiNative/AiNativeModifier.h"
#include "Tools/Play/PlayerSession.h"
#include "World/WorldGroup.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Tools {

namespace {

// The scenes and collision worlds of the earlier commits go once the new one is current. Every commit builds its
// level again for the kept and the new worlds (levelSwap), and what the objects, the sectors, the renderer and the
// sound world point at is the newest one's: they are set to it before the commit's callback returns. They stayed
// for the life of the session, about 3.3 MB of instance lists, octrees and collision geometry for every load
// (docs/performance_report.md, section 13).
template <class T>
void keepNewest(std::vector<std::unique_ptr<T>>& list) {
    if (list.size() > 1) list.erase(list.begin(), list.end() - 1);
}

}  // namespace

void PlayerSession::setLevelState(u32 state, const std::vector<u32>& worlds) {
    state_ = state;
    stateWorlds_ = worlds;
    if (levelWorlds_.empty()) levelWorlds_ = worlds;
    objects_.loadedObjectsSet(LyN::World::loadedObjects(objects_.library(), state));
}

bool PlayerSession::levelRequest(u32 state) {
    loading_.request(&state, 1);
    loading_.commitAllow();
    return state_ == state;
}

void PlayerSession::enableAsyncLoading() {
    asyncLoading_ = true;
    loading_.setPrepare([this](u32 state) { levelPrepBegin(state); },
                        [this](u32 state) { return levelPrepReady(state); });
    loading_.setCommitStep([this] { return levelSwapStep(); }, [this] { return pendingSwap_.has_value(); });
}

void PlayerSession::levelPrepBegin(u32 state) {
    ++levelPrepGeneration_;
    if (levelPrep_.valid()) staleLevelPreps_.push_back(std::move(levelPrep_));
    preparedLevel_.reset();
    const LyN::BigFile::Library* library = &objects_.library();
    const std::vector<u32> currentWorlds = levelWorlds_;
    levelPrep_ = std::async(std::launch::async, [library, state, currentWorlds] {
        // The player waits for this load, so not the background class (the streamer's), but below the
        // main thread's: the window keeps its frames while it runs
        Gear::setThreadQos(Gear::ThreadQos::UserInitiated);
        const auto start = std::chrono::steady_clock::now();
        PreparedLevel out;
        out.state = state;
        const auto load = LyN::World::worldsToLoad(*library, state);
        const auto named = LyN::World::worldsToLoad(*library, state, true);
        const std::unordered_set<u32> keep(named.begin(), named.end());

        for (u32 w : currentWorlds)
            if (keep.count(w)) out.worlds.push_back(w);
        for (u32 w : load)
            if (std::find(out.worlds.begin(), out.worlds.end(), w) == out.worlds.end()) out.worlds.push_back(w);
        if (!load.empty() && out.worlds != currentWorlds) {
            // A private cache keeps the worker's long mesh/material parses from holding the
            // renderer's Assets mutex during a visible loading frame.
            LyN::K3D::Assets assets(*library);
            out.scene = std::make_unique<LyN::K3D::Scene>(
                LyN::K3D::buildScene(assets, out.worlds, LyN::K3D::BuildActivity::AsLoaded));
            out.scene->kitVisuals = LyN::K3D::stateVisuals(*library, state);
            out.collision = std::make_unique<LyN::CollisionObject::World>(
                LyN::CollisionObject::buildWorld(*library, out.scene->collisionObjects));
        }

        out.elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return out;
    });
}

bool PlayerSession::levelPrepReady(u32 state) {
    for (size_t i = 0; i < staleLevelPreps_.size();) {
        if (staleLevelPreps_[i].wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            staleLevelPreps_.erase(staleLevelPreps_.begin() + std::ptrdiff_t(i));
        else
            ++i;
    }

    if (!preparedLevel_) {
        if (!levelPrep_.valid() || levelPrep_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return false;
        try {
            preparedLevel_ = levelPrep_.get();
        } catch (const std::exception& e) {
            LOG_ERROR("loading: %08X: background prepare failed: %s", state, e.what());
            preparedLevel_ = PreparedLevel{};
            preparedLevel_->state = state;
        }

        if (Gear::switchGet("ZD_LOAD_PROFILE"))
            LOG_INFO("ZD_LOAD_PROFILE %s: worker scene+collision %.1f ms, renderer warm %d",
                     objects_.library().nameOf(state).c_str(), preparedLevel_->elapsedMs,
                     int(bool(levelPrepared_) && bool(preparedLevel_->scene)));
    }

    if (preparedLevel_->state != state) return false;
    return !preparedLevel_->scene || !levelPrepared_ || levelPrepared_(*preparedLevel_->scene, levelPrepGeneration_);
}

bool PlayerSession::levelSwap(u32 state) {
    using Clock = std::chrono::steady_clock;
    const auto begun = Clock::now();
    auto mark = [&]() { return std::chrono::duration<double, std::milli>(Clock::now() - begun).count(); };
    const LyN::BigFile::Library& library = objects_.library();

    // The new state's worlds: its slot 0, which the load creates (0x611920), and every slot's, which
    // the commit keeps (0x613670); [I] the kit groups left out as the boot's load leaves them (the
    // tools' kits, docs/deviations.md T10)
    const std::vector<u32> load = LyN::World::worldsToLoad(library, state);
    const std::vector<u32> named = LyN::World::worldsToLoad(library, state, true);
    if (load.empty()) {
        LOG_ERROR("loading: %08X (%s): no world to load", state, library.nameOf(state).c_str());
        return false;
    }

    std::unordered_set<u32> keep(named.begin(), named.end());

    // MAP_kit is a fixed set of worlds outside the area's streamed slot-0
    // list. _kit_outgame happens to name _kit_fixe directly; entering M00
    // must retain its already live managers when that menu world goes away.
    // 0x613670 keeps worlds from the named group, while MAP_kit is skipped
    // by this host's slot-0 expansion [I, T10].
    for (u32 w : LyN::World::kitWorlds(library)) keep.insert(w);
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
        objects_.loadedObjectsSet(LyN::World::loadedObjects(library, state));

        return true;
    }

    // The viewport manager retains pointers to outgame cinematic cameras.
    // Its reset at 0x102E0D30 releases the views and screen-camera slots.
    // The host's area commit drops those camera objects before its deferred
    // WOR_Reinit, so release the slots before their owners are destroyed [I].
    if (!dropped.empty())
        if (LyN::Objects::GameObject* viewport = objects_.kitObject(library.keyByName("Mng_Viewport.obj")))
            for (const auto& modifier : viewport->modifiers())
                if (ai::Model* model = modifier->model()) model->reset();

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

    std::erase_if(levelBodies_, [&](const LyN::K3D::SceneAiObject& b) { return dropped.count(b.worldKey) != 0; });

    // The engine's world's assets follow the level state: what the new state's objects ask for in this
    // commit is the new generation's, and what no object holds and nothing asked for goes at its end
    objects_.assets().beginGeneration();
    const double dropMs = mark();

    // [I] The level built again for the kept and new worlds (the exe adds the new worlds with their
    // sectors, 0x60E420): the scene, the collision, the sectors; the kept objects linked and placed again
    const bool prebuilt = preparedLevel_ && preparedLevel_->state == state && preparedLevel_->worlds == worlds &&
                          preparedLevel_->scene && preparedLevel_->collision;
    auto scene = prebuilt ? std::move(preparedLevel_->scene)
                          : std::make_unique<LyN::K3D::Scene>(
                                LyN::K3D::buildScene(objects_.assets(), worlds, LyN::K3D::BuildActivity::AsLoaded));

    if (!prebuilt) scene->kitVisuals = LyN::K3D::stateVisuals(library, state);
    const double sceneMs = mark();
    auto collision = prebuilt ? std::move(preparedLevel_->collision)
                              : std::make_unique<LyN::CollisionObject::World>(
                                    LyN::CollisionObject::buildWorld(library, scene->collisionObjects));

    preparedLevel_.reset();
    const double collisionMs = mark();
    objects_.levelSet(objects_.collision() ? collision.get() : nullptr, &scene->sectors, &scene->placedObjects);

    // [I] The loader's table as the commit leaves it: the new state's objects (the exe's loading
    // thread made them before the commit, which drops the old worlds' then: both are found meanwhile)
    objects_.loadedObjectsSet(LyN::World::loadedObjects(library, state));
    projectors_.setSectors(&scene->sectors);
    levelObjects_ = &scene->aiObjects;
    levelZones_ = &scene->zoneObjects;
    levelEvents_ = &scene->autoEventObjects;
    levelPlaced_ = &scene->placedObjects;

    // The session's kit (_kit_interne's managers) exists in the exe from the boot, before any level
    // object initialises: an entity's init (0x1025CAA0) queues its spawn with the entity manager and
    // without one never enters the world (a door then neither lists, updates nor offers its prompt).
    // The front end takes the kit in late so that the outgame's commit runs without it [I, T10]; any
    // later commit (the session's state, which the flow asks for before its kits) takes it in here,
    // before its objects, as the direct start does (kitLoad: the managers, then the level's objects).
    const bool kitGroupsBefore = kitGroupsIn_;
    if (!kitLoaded_ && (sessionKitsAsked_ || outgameCommitted_)) {
        stateWorlds_ = load;
        kitLoad(sessionKitsAsked_);
    }

    if (!kitLoaded_) outgameCommitted_ = true;

    // The zombie kit this state names, and the previous one's let go (the front end's state names none)
    if (kitLoaded_) zombieKitsLoad(state);

    // The kit's prefab groups (the Safe House chest: wor::kitGroups) come in with the kit, here when
    // it did: their objects and MOTION as a new world's (kitLoad took the gamecode ones in already)
    if (!kitGroupsBefore && kitLoaded_)
        for (const LyN::World::KitGroup& g : LyN::World::kitGroups(library)) added.insert(g.worldKey);

    // The new worlds' content: their navigation (the world's load, 0x60E2F0), their objects (the
    // commit's init of the new objects, 0x60D9F0: 5 ms/frame in the live host), MOTION's statics and props, then
    // their own modifiers, initialised (as the boot's load, after the objects)
    for (u32 w : load) {
        if (!added.count(w)) continue;
        for (auto& m : LyN::NavigationModifier::Modifier::loadWorld(library, w, navEditor_, true)) {
            navModifiers_.push_back(std::move(m));
            navWorlds_.push_back(w);
        }
    }

    const double navMs = mark();

    // The new objects added first, then initialised by the walk (wor::Objects::levelLoadBegin: the
    // load step 0x60EF60's adds, then 0x601CF0); the MOTION's statics made and its props listed
    // before (setLevelMotion), then every object taken in at its turn of the scene's order (levelTakes)
    objects_.levelLoadBegin();
    std::vector<LyN::K3D::SceneMotionObject> motion;
    for (const LyN::K3D::SceneMotionObject& m : scene->motionObjects)
        if (added.count(m.worldKey)) motion.push_back(m);
    if (asyncLoading_) {
        PendingSwap pending;
        pending.state = state;
        pending.load = load;
        pending.worlds = std::move(worlds);
        pending.scene = std::move(scene);
        pending.collision = std::move(collision);
        pending.added = std::move(added);
        pending.motion = std::move(motion);
        for (const LyN::K3D::SceneAiObject& o : pending.scene->aiObjects) pending.motionRun.insert(o.objectKey);
        for (const LyN::K3D::SceneAiObject& o : pending.scene->zoneObjects) pending.motionRun.insert(o.objectKey);
        pending.propsFrom = levelBodies_.size();
        pending.gone = gone;
        pending.copies = objects_.copiesDropped() - copies;
        pendingSwap_ = std::move(pending);

        return false;  // the loader keeps kCommitting until its 5 ms/frame init slices finish
    }

    const size_t bodies = levelBodies_.size();
    setLevelMotion(library, motion);
    const std::vector<LyN::K3D::SceneAiObject> props(levelBodies_.begin() + std::ptrdiff_t(bodies), levelBodies_.end());
    const double objectMs = mark();
    size_t taken = 0, counts[4] = {};

    for (const LevelTake& t : levelTakes(scene->placedObjects, &scene->aiObjects, &scene->zoneObjects,
                                         &scene->autoEventObjects, props, &added))
        taken += levelTake(t, counts);
    objects_.levelLoadEnd();
    const double motionMs = mark();
    size_t modifiers = 0;
    for (u32 w : load)
        if (added.count(w)) modifiers += objects_.loadWorldModifiers(w, true);
    objects_.levelInitFinish();
    LOG_INFO("loading: %zu level objects dropped (and %zu copies they made), %zu taken in, %zu world modifiers", gone,
             objects_.copiesDropped() - copies, taken, modifiers);

    state_ = state;
    stateWorlds_ = load;
    levelWorlds_ = std::move(worlds);
    renderParams_.setVolumes(scene->renderParams);  // the composite's volumes (0x6ACED0), with the scene's
    levelScenes_.push_back(std::move(scene));
    levelCollisions_.push_back(std::move(collision));
    objects_.assets().dropUnused();
    if (levelChanged_) levelChanged_(*levelScenes_.back(), *levelCollisions_.back());
    keepNewest(levelScenes_);
    keepNewest(levelCollisions_);
    if (Gear::switchGet("ZD_LOAD_PROFILE"))
        LOG_INFO("ZD_LOAD_PROFILE %s: total %.1f ms; drop %.1f, scene %.1f, collision %.1f, nav %.1f, "
                 "motion %.1f, objects %.1f, modifiers+callback %.1f",
                 library.nameOf(state).c_str(), mark(), dropMs, sceneMs - dropMs, collisionMs - sceneMs,
                 navMs - collisionMs, objectMs - navMs, motionMs - objectMs, mark() - motionMs);

    return true;
}

std::vector<PlayerSession::LevelTake> PlayerSession::levelTakes(const std::vector<LyN::K3D::SceneAiObject>& placed,
                                                                const std::vector<LyN::K3D::SceneAiObject>* ai,
                                                                const std::vector<LyN::K3D::SceneAiObject>* zones,
                                                                const std::vector<LyN::K3D::SceneAiObject>* events,
                                                                const std::vector<LyN::K3D::SceneAiObject>& props,
                                                                const std::unordered_set<u32>* added) {
    // The exe's add walk (0x60D560: the loaded worlds in order, each one's objects) takes each object
    // once, whatever it carries: an object with a gamecode instance and a MOTION body that moves (an
    // explosive barrel: GPE_Destructible_Gen and MiniMap_Danger) is one object, its instance and its
    // body, at its turn. The first list that names an object says what it's taken in as (gamecode,
    // zone, events, prop); the order is the scene's
    std::unordered_map<u32, LevelTake::Kind> kind;
    auto mark = [&](const std::vector<LyN::K3D::SceneAiObject>* list, LevelTake::Kind k) {
        if (!list) return;
        for (const LyN::K3D::SceneAiObject& o : *list) kind.emplace(o.objectKey, k);
    };

    mark(ai, LevelTake::kGamecode);
    mark(zones, LevelTake::kZone);
    mark(events, LevelTake::kComponents);
    mark(&props, LevelTake::kProp);

    // 0x60D560 adds every world object. In the host's selective walk (T22),
    // GRP installs its members; ANI drives placed skeleton/table figures.
    // Both need initialization even with their apply/render bits initially off.
    for (const auto& o : placed)
        if (o.hasGroup || o.hasAnimation || o.hasNavigationActor) kind.try_emplace(o.objectKey, LevelTake::kComponents);
    std::vector<LevelTake> out;
    out.reserve(kind.size());
    std::unordered_set<u32> listed;
    auto take = [&](const LyN::K3D::SceneAiObject& o) {
        const auto it = kind.find(o.objectKey);
        if (it == kind.end() || (added && !added->count(o.worldKey)) || !listed.insert(o.objectKey).second) return;
        out.push_back({o, it->second});
    };

    for (const LyN::K3D::SceneAiObject& o : placed) take(o);

    // ([I] a prop the scene didn't place, from its MOTION object's transform, after the placed ones)
    for (const LyN::K3D::SceneAiObject& o : props) take(o);
    return out;
}

size_t PlayerSession::levelTake(const LevelTake& t, size_t counts[4]) {
    size_t n = 0;
    switch (t.kind) {
        case LevelTake::kGamecode:
            n = objects_.loadLevel({t.object});
            break;
        case LevelTake::kZone:
            n = objects_.loadLevelZones({t.object});
            break;
        case LevelTake::kComponents:
            n = objects_.loadLevelComponents({t.object});
            break;
        case LevelTake::kProp:
            n = objects_.loadLevelBodies({t.object});
            break;
    }

    counts[t.kind] += n;
    return n;
}

bool PlayerSession::levelSwapStep() {
    if (!pendingSwap_) return false;
    PendingSwap& p = *pendingSwap_;
    const auto begun = std::chrono::steady_clock::now();
    const LyN::BigFile::Library& library = objects_.library();
    const bool profile = Gear::switchGet("ZD_LOAD_PROFILE") != nullptr;

    auto withinBudget = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count() < 5.0;
    };

    do {
        const auto operationStart =
            profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const char* operation = nullptr;
        u32 key = 0;

        if (p.motionAt < p.motion.size()) {
            operation = "MOTION";
            key = p.motion[p.motionAt].objectKey;
            setLevelMotion(library, {p.motion[p.motionAt++]}, &p.motionRun);
        } else if (!p.takesListed) {
            const std::vector<LyN::K3D::SceneAiObject> props(levelBodies_.begin() + std::ptrdiff_t(p.propsFrom),
                                                             levelBodies_.end());
            p.takes = levelTakes(p.scene->placedObjects, &p.scene->aiObjects, &p.scene->zoneObjects,
                                 &p.scene->autoEventObjects, props, &p.added);
            p.takesListed = true;
        } else if (p.takeAt < p.takes.size()) {
            operation = "object";
            key = p.takes[p.takeAt].object.objectKey;
            p.taken += levelTake(p.takes[p.takeAt++], p.counts);
        } else if (objects_.levelInitStep()) {
            operation = "init";  // the walk, an object at a time (0x60E240 -> 0x601CF0(1))
        } else if (p.modifierAt < p.load.size()) {
            operation = "world";
            const u32 w = p.load[p.modifierAt++];
            key = w;
            if (p.added.count(w)) p.modifiers += objects_.loadWorldModifiers(w, true);
        } else {
            objects_.levelInitFinish();
            LOG_INFO("loading: %zu level objects dropped (and %zu copies they made), %zu taken in, %zu world modifiers",
                     p.gone, p.copies, p.taken, p.modifiers);
            state_ = p.state;
            stateWorlds_ = p.load;
            levelWorlds_ = std::move(p.worlds);
            renderParams_.setVolumes(p.scene->renderParams);
            levelScenes_.push_back(std::move(p.scene));
            levelCollisions_.push_back(std::move(p.collision));
            objects_.assets().dropUnused();
            const auto callbackStart = std::chrono::steady_clock::now();
            if (levelChanged_) levelChanged_(*levelScenes_.back(), *levelCollisions_.back());
            const double callbackMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - callbackStart).count();
            keepNewest(levelScenes_);
            keepNewest(levelCollisions_);
            if (Gear::switchGet("ZD_LOAD_PROFILE"))
                LOG_INFO("ZD_LOAD_PROFILE %s: commit %u slices, max init slice %.1f ms, host callback %.1f ms",
                         library.nameOf(p.state).c_str(), p.steps + 1, p.maxStepMs, callbackMs);
            pendingSwap_.reset();

            return true;
        }

        if (operation && profile) {
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - operationStart).count();
            if (ms >= 5.0) LOG_INFO("ZD_LOAD_PROFILE slow %s %08X: %.1f ms", operation, key, ms);
        }
    } while (withinBudget());
    p.steps++;
    p.maxStepMs = std::max(p.maxStepMs,
                           std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count());

    return false;
}

}  // namespace Host::Tools
