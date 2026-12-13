// The session's area change: the loader's commit of another level state (wor::Loading's swap;
// docs/gameplay/flow/streaming.md 4, docs/deviations.md T80).
//   setLevelState, levelRequest: the boot's level state, and the test hook that requests and commits another one
//   enableAsyncLoading, levelPrepBegin, levelPrepReady: the live viewer's worker that builds the next scene and
//     collision while the loading screen runs
//     (the loader's own asset cache, kept across loads: PlayerSessionPrefetch.cpp's prefetch parses the later slots into it)
//   levelSwap: the synchronous commit (unload the dropped worlds, rebuild the level, take the new objects in)
//   levelSwapStep: the same commit in slices of the loader's frames (the live host)
//   levelTakes, levelTake: the list of objects a commit takes in, in the scene's order, and one object taken in
//
// Was: player_session_level.cpp.

#include "Tools/Play/PlayerSession.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <future>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Abi/AiModel.h"
#include "AiNative/AiNativeModifier.h"
#include "CollisionObject/COB.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Types.h"
#include "K3D/WorldVisuals.h"
#include "World/WorldGroup.h"

namespace Host::Tools {

namespace {

// The time the loader gives a commit's initialisation slice per frame (the exe's 5 ms/frame init slices), and the
// duration from which ZD_LOAD_PROFILE reports a single step as slow
constexpr double kSliceBudgetMs = 5.0;
constexpr double kSlowStepMs = 5.0;

// The kinds a level object is taken in as: the size of the per-kind counts (LevelTake::Kind)
constexpr size_t kLevelTakeKindCount = 4;

// The scenes and collision worlds of the earlier commits go once the new one is current. Every commit builds its
// level again for the kept and the new worlds (levelSwap), and what the objects, the sectors, the renderer and the
// sound world point at is the newest one's: they are set to it before the commit's callback returns. They stayed
// for the life of the session, about 3.3 MB of instance lists, octrees and collision geometry for every load
// (docs/performance_report.md, section 13).
template <class T>
void keepNewest(std::vector<std::unique_ptr<T>>& list) {
    if (list.size() > 1) list.erase(list.begin(), list.end() - 1);
}

// Preparation and commit must agree on the persistent worlds. A different list
// forces the commit to discard the prepared scene and rebuild it on the game thread.
std::unordered_set<u32> keptWorlds(const LyN::BigFile::Library& library, u32 state) {
    const auto named = LyN::World::worldsToLoad(library, state, true);
    std::unordered_set<u32> keep(named.begin(), named.end());

    // MAP_kit is a fixed set of worlds outside the area's streamed slot-0
    // list. _kit_outgame happens to name _kit_fixe directly; entering M00
    // must retain its already live managers when that menu world goes away.
    // 0x613670 keeps worlds from the named group, while MAP_kit is skipped
    // by this host's slot-0 expansion [I, T10].
    for (u32 worldKey : LyN::World::kitWorlds(library)) keep.insert(worldKey);

    return keep;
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

    // the loader's idle prefetch of the later slots (the exe's, 0x613C00)
    prefetchEnable();
}

void PlayerSession::levelPrepBegin(u32 state) {
    ++levelPrepGeneration_;
    if (levelPrep_.valid()) staleLevelPreps_.push_back(std::move(levelPrep_));
    preparedLevel_.reset();

    const LyN::BigFile::Library* library = &objects_.library();
    const std::vector<u32> currentWorlds = levelWorlds_;
    const std::shared_ptr<LyN::K3D::Assets> loaderAssets = loaderAssets_;

    levelPrep_ = std::async(std::launch::async, [library, state, currentWorlds, loaderAssets] {
        // The player waits for this load, so not the background class (the streamer's), but below the
        // main thread's: the window keeps its frames while it runs
        Gear::setThreadQos(Gear::ThreadQos::UserInitiated);

        const auto start = std::chrono::steady_clock::now();
        PreparedLevel prepared;
        prepared.state = state;
        prepared.loadedObjects = LyN::World::loadedObjects(*library, state);

        const auto load = LyN::World::worldsToLoad(*library, state);
        const auto keep = keptWorlds(*library, state);

        for (u32 worldKey : currentWorlds) {
            if (keep.count(worldKey)) prepared.worlds.push_back(worldKey);
        }

        for (u32 worldKey : load) {
            if (std::find(prepared.worlds.begin(), prepared.worlds.end(), worldKey) == prepared.worlds.end())
                prepared.worlds.push_back(worldKey);
        }

        if (!load.empty() && prepared.worlds != currentWorlds) {
            // A private cache keeps the worker's long mesh/material parses from holding the
            // renderer's Assets mutex during a visible loading frame. With the prefetch it is the loader
            // thread's own (the files the walk parsed for the later slots, which this load finds loaded)
            std::optional<LyN::K3D::Assets> ownAssets;
            if (!loaderAssets) ownAssets.emplace(*library);
            LyN::K3D::Assets& assets = loaderAssets ? *loaderAssets : *ownAssets;

            prepared.scene = std::make_unique<LyN::K3D::Scene>(
                LyN::K3D::buildScene(assets, prepared.worlds, LyN::K3D::BuildActivity::AsLoaded));
            prepared.scene->kitVisuals = LyN::K3D::stateVisuals(*library, state);
            prepared.collision = std::make_unique<LyN::CollisionObject::World>(
                LyN::CollisionObject::buildWorld(*library, prepared.scene->collisionObjects));
        }

        prepared.elapsedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

        return prepared;
    });
}

bool PlayerSession::levelPrepReady(u32 state) {
    // the stale preparations that have finished are let go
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
        } catch (const std::exception& error) {
            LOG_ERROR("loading: %08X: background prepare failed: %s", state, error.what());
            preparedLevel_ = PreparedLevel{};
            preparedLevel_->state = state;
        }

        // The loader's thread has made the state's objects: the table finds them with the old worlds' until the commit
        // drops those (0x60DE30 -> 0x610FD0) and sets the new state's (OT-0192)
        if (preparedLevel_->state == state) objects_.loadedObjectsAdd(preparedLevel_->loadedObjects);

        if (Gear::traceOn(Gear::Channel::LoadProfile))
            Gear::traceWrite(Gear::Channel::LoadProfile,
                             "ZD_LOAD_PROFILE %s: worker scene+collision %.1f ms, renderer warm %d\n",
                             objects_.library().nameOf(state).c_str(), preparedLevel_->elapsedMs,
                             int(bool(levelPrepared_) && bool(preparedLevel_->scene)));
    }

    if (preparedLevel_->state != state) return false;

    return !preparedLevel_->scene || !levelPrepared_ || levelPrepared_(*preparedLevel_->scene, levelPrepGeneration_);
}

// The commit of another level state, in the order the exe's loader does it (the comments name the steps). About 220
// lines, kept whole: its steps share some twenty locals (the kept, dropped and added worlds, the scene, the
// collision, the timings) and the async path moves them into a PendingSwap halfway. Tried: the unload step (the
// navigation, MOTION and prop erase loops) as a member function; levelSwap then compiled to other code (2370 lines
// of assembly differ: other register and stack layout), so it stays inline.
bool PlayerSession::levelSwap(u32 state) {
    using Clock = std::chrono::steady_clock;

    const auto begun = Clock::now();
    auto elapsedMs = [&]() { return std::chrono::duration<double, std::milli>(Clock::now() - begun).count(); };
    const LyN::BigFile::Library& library = objects_.library();

    // The new state's worlds: its slot 0, which the load creates (0x611920), and every slot's, which
    // the commit keeps (0x613670); [I] the kit groups left out as the boot's load leaves them (the
    // tools' kits, docs/deviations.md T10)
    const std::vector<u32> load = LyN::World::worldsToLoad(library, state);
    if (load.empty()) {
        LOG_ERROR("loading: %08X (%s): no world to load", state, library.nameOf(state).c_str());
        return false;
    }

    // The commit's order (0x60DE30): the changes pending are flushed first (0x610AE0: the modifiers take them before
    // anything is dropped), then the unload (0x610FD0), the sectors registered again and the change 0x101 handed to
    // every object at once (0x6028F0, 0x63C700, 0x63C690: Objects::levelSet), then the adds
    objects_.flush();

    const auto keep = keptWorlds(library, state);

    std::vector<u32> worlds;  // the kept ones in their order, then the new ones
    std::unordered_set<u32> dropped;
    for (u32 worldKey : levelWorlds_) {
        if (keep.count(worldKey))
            worlds.push_back(worldKey);
        else
            dropped.insert(worldKey);
    }

    std::unordered_set<u32> added;
    for (u32 worldKey : load) {
        if (std::find(worlds.begin(), worlds.end(), worldKey) == worlds.end()) {
            worlds.push_back(worldKey);
            added.insert(worldKey);
        }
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
    if (!dropped.empty()) {
        if (LyN::Objects::GameObject* viewport = objects_.kitObject(library.keyByName("Mng_Viewport.obj"))) {
            for (const auto& modifier : viewport->modifiers()) {
                if (ai::Model* model = modifier->model()) model->reset();
            }
        }
    }

    // The unload (0x610FD0): the dropped worlds' objects and own modifiers, their navigation meshes and
    // MOTION's level statics
    const size_t copies = objects_.copiesDropped();
    const size_t gone = objects_.worldsDrop(dropped);

    // the dropped worlds' navigation meshes
    for (size_t i = 0; i < navModifiers_.size();) {
        if (dropped.count(navWorlds_[i])) {
            navModifiers_[i]->unload();
            navModifiers_.erase(navModifiers_.begin() + i);
            navWorlds_.erase(navWorlds_.begin() + i);
        } else {
            i++;
        }
    }

    // MOTION's level statics of the dropped worlds
    for (size_t i = 0; i < levelMotion_.size();) {
        if (dropped.count(levelMotionWorlds_[i])) {
            levelMotion_.erase(levelMotion_.begin() + i);
            levelMotionWorlds_.erase(levelMotionWorlds_.begin() + i);
        } else {
            i++;
        }
    }

    // and the props of the dropped worlds
    std::erase_if(levelBodies_, [&](const LyN::K3D::SceneAiObject& body) { return dropped.count(body.worldKey) != 0; });

    // The engine's world's assets follow the level state: what the new state's objects ask for in this
    // commit is the new generation's, and what no object holds and nothing asked for goes at its end
    objects_.assets().beginGeneration();
    if (!dropped.empty()) prefetchAssetsRelease();
    const double dropMs = elapsedMs();

    // [I] The level built again for the kept and new worlds (the exe adds the new worlds with their
    // sectors, 0x60E420): the scene, the collision, the sectors; the kept objects linked and placed again
    const bool prebuilt = preparedLevel_ && preparedLevel_->state == state && preparedLevel_->worlds == worlds &&
                          preparedLevel_->scene && preparedLevel_->collision;
    auto scene = prebuilt ? std::move(preparedLevel_->scene)
                          : std::make_unique<LyN::K3D::Scene>(
                                LyN::K3D::buildScene(objects_.assets(), worlds, LyN::K3D::BuildActivity::AsLoaded));

    if (!prebuilt) scene->kitVisuals = LyN::K3D::stateVisuals(library, state);
    const double sceneMs = elapsedMs();
    auto collision = prebuilt ? std::move(preparedLevel_->collision)
                              : std::make_unique<LyN::CollisionObject::World>(
                                    LyN::CollisionObject::buildWorld(library, scene->collisionObjects));

    auto loaded = prebuilt ? std::move(preparedLevel_->loadedObjects) : LyN::World::loadedObjects(library, state);
    preparedLevel_.reset();
    const double collisionMs = elapsedMs();
    objects_.levelSet(objects_.collision() ? collision.get() : nullptr, &scene->sectors, &scene->placedObjects);

    // [I] The loader's table as the commit leaves it: the new state's objects (the exe's loading
    // thread made them before the commit, which drops the old worlds' then: both are found meanwhile)
    objects_.loadedObjectsSet(std::move(loaded));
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
    if (!kitGroupsBefore && kitLoaded_) {
        for (const LyN::World::KitGroup& group : LyN::World::kitGroups(library)) added.insert(group.worldKey);
    }

    // The new worlds' content: their navigation (the world's load, 0x60E2F0), their objects (the
    // commit's init of the new objects, 0x60D9F0: 5 ms/frame in the live host), MOTION's statics and props, then
    // their own modifiers, initialised (as the boot's load, after the objects)
    for (u32 worldKey : load) {
        if (!added.count(worldKey)) continue;

        for (auto& navModifier : LyN::NavigationModifier::Modifier::loadWorld(library, worldKey, navEditor_, true)) {
            navModifiers_.push_back(std::move(navModifier));
            navWorlds_.push_back(worldKey);
        }
    }

    const double navMs = elapsedMs();

    // The new objects added first, then initialised by the walk (wor::Objects::levelLoadBegin: the
    // load step 0x60EF60's adds, then 0x601CF0); the MOTION's statics made and its props listed
    // before (setLevelMotion), then every object taken in at its turn of the scene's order (levelTakes)
    objects_.levelLoadBegin();

    std::vector<LyN::K3D::SceneMotionObject> motion;
    for (const LyN::K3D::SceneMotionObject& motionObject : scene->motionObjects) {
        if (added.count(motionObject.worldKey)) motion.push_back(motionObject);
    }

    if (asyncLoading_) {
        PendingSwap pending;
        pending.state = state;
        pending.load = load;
        pending.worlds = std::move(worlds);
        pending.scene = std::move(scene);
        pending.collision = std::move(collision);
        pending.added = std::move(added);
        pending.motion = std::move(motion);
        for (const LyN::K3D::SceneAiObject& aiObject : pending.scene->aiObjects)
            pending.motionRun.insert(aiObject.objectKey);
        for (const LyN::K3D::SceneAiObject& zoneObject : pending.scene->zoneObjects)
            pending.motionRun.insert(zoneObject.objectKey);
        pending.propsFrom = levelBodies_.size();
        pending.gone = gone;
        pending.copies = objects_.copiesDropped() - copies;
        pendingSwap_ = std::move(pending);

        return false;  // the loader keeps kCommitting until its 5 ms/frame init slices finish
    }

    const size_t bodies = levelBodies_.size();
    setLevelMotion(library, motion);

    const std::vector<LyN::K3D::SceneAiObject> props(levelBodies_.begin() + std::ptrdiff_t(bodies), levelBodies_.end());
    const double objectMs = elapsedMs();
    size_t taken = 0;
    size_t counts[kLevelTakeKindCount] = {};

    for (const LevelTake& take : levelTakes(scene->placedObjects, &scene->aiObjects, &scene->zoneObjects,
                                            &scene->autoEventObjects, props, &added))
        taken += levelTake(take, counts);

    objects_.levelLoadEnd();
    const double motionMs = elapsedMs();
    size_t modifiers = 0;

    for (u32 worldKey : load) {
        if (added.count(worldKey)) modifiers += objects_.loadWorldModifiers(worldKey, true);
    }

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

    if (Gear::traceOn(Gear::Channel::LoadProfile))
        Gear::traceWrite(Gear::Channel::LoadProfile,
                         "ZD_LOAD_PROFILE %s: total %.1f ms; drop %.1f, scene %.1f, collision %.1f, nav %.1f, "
                         "motion %.1f, objects %.1f, modifiers+callback %.1f\n",
                         library.nameOf(state).c_str(), elapsedMs(), dropMs, sceneMs - dropMs, collisionMs - sceneMs,
                         navMs - collisionMs, objectMs - navMs, motionMs - objectMs, elapsedMs() - motionMs);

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
    std::unordered_map<u32, LevelTake::Kind> kindOf;
    auto markKind = [&](const std::vector<LyN::K3D::SceneAiObject>* list, LevelTake::Kind kind) {
        if (!list) return;

        for (const LyN::K3D::SceneAiObject& object : *list) kindOf.emplace(object.objectKey, kind);
    };

    markKind(ai, LevelTake::kGamecode);
    markKind(zones, LevelTake::kZone);
    markKind(events, LevelTake::kComponents);
    markKind(&props, LevelTake::kProp);

    // 0x60D560 adds every world object. In the host's selective walk (T22),
    // GRP installs its members; ANI drives placed skeleton/table figures.
    // Both need initialization even with their apply/render bits initially off.
    for (const auto& object : placed) {
        if (object.hasGroup || object.hasAnimation || object.hasNavigationActor)
            kindOf.try_emplace(object.objectKey, LevelTake::kComponents);
    }

    std::vector<LevelTake> takes;
    takes.reserve(kindOf.size());
    std::unordered_set<u32> listed;
    auto takeObject = [&](const LyN::K3D::SceneAiObject& object) {
        const auto found = kindOf.find(object.objectKey);
        if (found == kindOf.end() || (added && !added->count(object.worldKey)) ||
            !listed.insert(object.objectKey).second)
            return;

        takes.push_back({object, found->second});
    };

    for (const LyN::K3D::SceneAiObject& object : placed) takeObject(object);

    // ([I] a prop the scene didn't place, from its MOTION object's transform, after the placed ones)
    for (const LyN::K3D::SceneAiObject& object : props) takeObject(object);

    return takes;
}

size_t PlayerSession::levelTake(const LevelTake& take, size_t counts[kLevelTakeKindCount]) {
    size_t taken = 0;

    switch (take.kind) {
        case LevelTake::kGamecode:
            taken = objects_.loadLevel({take.object});
            break;
        case LevelTake::kZone:
            taken = objects_.loadLevelZones({take.object});
            break;
        case LevelTake::kComponents:
            taken = objects_.loadLevelComponents({take.object});
            break;
        case LevelTake::kProp:
            taken = objects_.loadLevelBodies({take.object});
            break;
    }

    counts[take.kind] += taken;

    return taken;
}

// One slice of the async commit (the live host: the loader calls it each frame while it is committing): the same
// steps as levelSwap's from its MOTION on (the MOTION objects, the takes, the init walk, the worlds' modifiers, the
// finish), one object at a time until kSliceBudgetMs has passed. True when the commit is complete.
bool PlayerSession::levelSwapStep() {
    if (!pendingSwap_) return false;

    PendingSwap& pending = *pendingSwap_;
    const auto begun = std::chrono::steady_clock::now();
    const LyN::BigFile::Library& library = objects_.library();
    const bool profile = Gear::switchGet("ZD_LOAD_PROFILE") != nullptr;

    auto withinBudget = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count() <
               kSliceBudgetMs;
    };

    do {
        const auto operationStart =
            profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const char* operation = nullptr;
        u32 key = 0;

        if (pending.motionAt < pending.motion.size()) {
            operation = "MOTION";
            key = pending.motion[pending.motionAt].objectKey;
            setLevelMotion(library, {pending.motion[pending.motionAt++]}, &pending.motionRun);
        } else if (!pending.takesListed) {
            const std::vector<LyN::K3D::SceneAiObject> props(levelBodies_.begin() + std::ptrdiff_t(pending.propsFrom),
                                                             levelBodies_.end());

            pending.takes =
                levelTakes(pending.scene->placedObjects, &pending.scene->aiObjects, &pending.scene->zoneObjects,
                           &pending.scene->autoEventObjects, props, &pending.added);
            pending.takesListed = true;
        } else if (pending.takeAt < pending.takes.size()) {
            operation = "object";
            key = pending.takes[pending.takeAt].object.objectKey;
            pending.taken += levelTake(pending.takes[pending.takeAt++], pending.counts);
        } else if (objects_.levelInitStep()) {
            operation = "init";  // the walk, an object at a time (0x60E240 -> 0x601CF0(1))
        } else if (pending.modifierAt < pending.load.size()) {
            operation = "world";

            const u32 worldKey = pending.load[pending.modifierAt++];
            key = worldKey;
            if (pending.added.count(worldKey)) pending.modifiers += objects_.loadWorldModifiers(worldKey, true);
        } else {
            // every step is done: the commit's end, as levelSwap's
            objects_.levelInitFinish();
            LOG_INFO("loading: %zu level objects dropped (and %zu copies they made), %zu taken in, %zu world modifiers",
                     pending.gone, pending.copies, pending.taken, pending.modifiers);

            state_ = pending.state;
            stateWorlds_ = pending.load;
            levelWorlds_ = std::move(pending.worlds);
            renderParams_.setVolumes(pending.scene->renderParams);
            levelScenes_.push_back(std::move(pending.scene));
            levelCollisions_.push_back(std::move(pending.collision));
            objects_.assets().dropUnused();

            const auto callbackStart = std::chrono::steady_clock::now();
            if (levelChanged_) levelChanged_(*levelScenes_.back(), *levelCollisions_.back());

            const double callbackMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - callbackStart).count();
            keepNewest(levelScenes_);
            keepNewest(levelCollisions_);

            if (Gear::traceOn(Gear::Channel::LoadProfile))
                Gear::traceWrite(
                    Gear::Channel::LoadProfile,
                    "ZD_LOAD_PROFILE %s: commit %u slices, max init slice %.1f ms, host callback %.1f ms\n",
                    library.nameOf(pending.state).c_str(), pending.steps + 1, pending.maxStepMs, callbackMs);

            pendingSwap_.reset();

            return true;
        }

        if (operation && profile) {
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - operationStart).count();
            if (ms >= kSlowStepMs)
                Gear::traceWrite(Gear::Channel::LoadProfile, "ZD_LOAD_PROFILE slow %s %08X: %.1f ms\n", operation, key,
                                 ms);
        }
    } while (withinBudget());

    pending.steps++;
    pending.maxStepMs = std::max(
        pending.maxStepMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count());

    return false;
}

}  // namespace Host::Tools
