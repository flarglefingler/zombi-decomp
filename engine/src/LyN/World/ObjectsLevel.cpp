#include "World/Objects.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>

#include "Actions/ActionModifier.h"
#include "Animation/AnimationModifier.h"
#include "AiNative/Engine.h"
#include "AiNative/AiNativeModifier.h"
#include "CollisionObject/COB.h"
#include "CollisionObject/CollisionModifier.h"
#include "Camera/CameraModifier.h"
#include "Gear/Logging/Log.h"
#include "Gear/Perf.h"
#include "Dynamics/DynamicsModifier.h"
#include "K3D/LightModifier.h"
#include "K3D/LensFlare.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/ShapeSpriteGen.h"
#include "Events/EventModifier.h"
#include "K3D/Visual/VisualModifier.h"
#include "UserManager/UserManager.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "NodeNetwork/NodeNetwork.h"
#include "NavigationModifier/NavModifier.h"
#include "Math/Matrices.h"
#include "Objects/ObjectModifier.h"
#include "Objects/Object.h"
#include "K3D/RenderParamsManager.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SnlModifier.h"
#include "Script/ScriptModifier.h"
#include "World/ObjectLists.h"
#include "World/World.h"
#include "Texts/DialogSDK.h"
#include "Particles/ParticleModifier.h"
#include "Particles/ParticleSystem.h"
#include "Zones/ZoneModifier.h"
#include "Tables/TableModifier.h"
#include "Gear/Logging/Trace.h"

// The world's object store, second part: the level's load. In order: the load's two phases (levelLoadBegin starts
// the adds, levelInitStep walks the init, levelLoadEnd runs the walk to its end, levelInitFinish, levelInit: the
// exe's 0x60EF60 -> 0x601CF0 -> 0x601E90), the four passes that take the scene's placed objects into the world
// (loadLevel for the gamecode's classes, loadLevelZones, loadLevelComponents, loadLevelBodies), the scene's placed
// list (setPlaced) and the placed hierarchy (linkLevelHierarchy: a child hangs from its father, 0x62ED80).
// Was: the second part of the old Objects source, split in wave 5.6 (no function touched).
// Docs: docs/formats/world.md (the level's load); docs/deviations.md T22 (the world takes the level's objects in
// pass by pass, where the exe's world adds every object of its worlds); docs/after-finishing/lyn-log-codes.md.

namespace LyN::World {

namespace {

// The coded log line of this file (Gear::logCoded, tag "WORld"; docs/after-finishing/lyn-log-codes.md)
constexpr int kLogObjectUnreadable = 9002;  // Warning: a placed object's file failed to load

}  // namespace

void Objects::levelLoadBegin() {
    // 0x60EF60: the loaded worlds' objects added (0x60D690 -> 0x60D560, then 0x60D790's list), each
    // by 0x610030 (the world's list +0x4180, its apply rank's list 0x6108D0), none initialised: the
    // init walk comes after (0x601880 -> 0x601CF0)
    levelLoad_ = LevelLoad::Adding;
    levelInits_.clear();
    levelInitAt_ = 0;
}

bool Objects::levelInitStep() {
    if (levelLoad_ == LevelLoad::None) return false;
    if (levelLoad_ == LevelLoad::Adding) {
        // The objects a reference read before their turn and no pass took in enter the world now, in
        // the scene's order, before the walk. [I] The exe's world adds every object of its worlds at
        // its own turn (the passes here take in a part of them: docs/deviations.md T22)
        while (!levelAhead_.empty()) {
            // (placed index, key) of each object read ahead, in the scene's order; SIZE_MAX: not a placed object
            std::vector<std::pair<size_t, u32>> waiting;
            for (const auto& [key, readObject] : levelAhead_)
                if (readObject) waiting.emplace_back(placedIndex_.count(key) ? placedIndex_.at(key) : SIZE_MAX, key);
            if (waiting.empty()) break;

            std::sort(waiting.begin(), waiting.end());
            for (const auto& [index, key] : waiting) {
                if (index != SIZE_MAX && placed_)
                    takeIn((*placed_)[index]);
                else
                    levelAhead_.erase(key);
            }
        }

        levelAhead_.clear();
        linkLevelHierarchy();
        levelLoad_ = LevelLoad::Initialising;
    }

    // 0x601CF0: the list walked in its order (5 ms at a time in the asynchronous load), each object
    // still waiting initialised (0x601E90); one gone before its turn is skipped
    while (levelInitAt_ < levelInits_.size()) {
        LyN::Objects::GameObject* object = loadedObjectBySerial(levelInits_[levelInitAt_++]);
        if (object && object->initPending) {
            levelInit(*object);
            return true;
        }
    }

    levelLoad_ = LevelLoad::None;
    levelInits_.clear();
    levelInitAt_ = 0;
    return false;
}

void Objects::levelLoadEnd() {
    while (levelInitStep()) {}
}

void Objects::levelInitFinish() {
    // 0x601880 calls every world's 0x6A3030 before 0x6A2FC0 visits object modifiers.
    const auto pending = std::move(levelInitFinishes_);
    levelInitFinishes_.clear();
    for (u64 serial : pending) {
        LyN::Objects::GameObject* object = loadedObjectBySerial(serial);
        if (object && !object->destroyed) {
            // [I] The copies an object's init makes (the C4 wall's ghost, 0x10183C90) are its own, as the copies of its
            // apply are (applying_): the unload drops them with it (worldsDrop). The exe deletes every copy at the
            // next load's WOR_Reinit (0x601BC0) instead (docs/deviations.md T80)
            applying_ = object->serial;
            for (const auto& modifier : object->modifiers()) modifier->initFinish();
            applying_ = 0;
        }
    }

    // (every object of the load is applied from here: the objects pass runs after the whole init)
    for (u64 serial : pending)
        if (LyN::Objects::GameObject* object = loadedObjectBySerial(serial)) object->initFinishPending = false;
}

void Objects::levelInit(LyN::Objects::GameObject& object) {
    // 0x601E90: its father first while the father waits (+0xC's object, flag 0x10), then the object:
    // the flags 0x40000 and 0x80000, its init (0x632250); its placement (0x63E1E0) is made as it
    // enters the world here (enter)
    if (object.father && object.father->initPending && !object.father->destroyed) levelInit(*object.father);
    if (!object.initPending) return;

    object.initPending = false;
    initialise(object, true);
}

size_t Objects::loadLevel(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t taken = 0;
    for (const LyN::K3D::SceneAiObject& placedObject : objects) {
        bool registered = false;
        try {
            auto bytes = library_.read(placedObject.objectKey);
            if (!bytes) continue;

            const LyN::Objects::Object file = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
            for (const LyN::Resource::Ref* ref : file.components(LyN::AiNative::kComponent))
                if (classes_.find(LyN::AiNative::readComponent(library_, ref->key).className)) registered = true;
        } catch (const std::exception& failure) {
            Gear::logCoded("WORld", Gear::Severity::Warning, kLogObjectUnreadable, "object $k%08X (%s): %s",
                           placedObject.objectKey, library_.nameOf(placedObject.objectKey).c_str(), failure.what());
            continue;
        }

        if (!registered) continue;

        // (already in the world when an object taken in before named it, levelObject)
        bool alreadyIn = false;
        for (const LyN::Objects::GameObject* levelObject : level_)
            alreadyIn = alreadyIn || levelObject->key() == placedObject.objectKey;
        if (alreadyIn) continue;
        if (!takeIn(placedObject)) continue;

        taken++;
    }

    linkLevelHierarchy();
    return taken;
}

size_t Objects::loadLevelZones(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t taken = 0;
    for (const LyN::K3D::SceneAiObject& placedObject : objects) {
        bool alreadyIn = false;
        for (const LyN::Objects::GameObject* levelObject : level_)
            alreadyIn = alreadyIn || levelObject->key() == placedObject.objectKey;
        if (alreadyIn) continue;
        if (takeIn(placedObject)) taken++;
    }

    linkLevelHierarchy();
    return taken;
}

size_t Objects::loadLevelComponents(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t taken = 0;
    for (const LyN::K3D::SceneAiObject& placedObject : objects) {
        bool alreadyIn = false;
        for (const LyN::Objects::GameObject* levelObject : level_)
            alreadyIn = alreadyIn || (!levelObject->destroyed && levelObject->key() == placedObject.objectKey);
        if (!alreadyIn && takeIn(placedObject)) ++taken;
    }

    linkLevelHierarchy();
    return taken;
}

size_t Objects::loadLevelBodies(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t taken = 0;
    for (const LyN::K3D::SceneAiObject& placedObject : objects) {
        bool alreadyIn = false;
        for (const LyN::Objects::GameObject* levelObject : level_)
            alreadyIn = alreadyIn || levelObject->key() == placedObject.objectKey;
        if (alreadyIn) continue;
        if (takeIn(placedObject)) taken++;
    }

    linkLevelHierarchy();
    return taken;
}

void Objects::setPlaced(const std::vector<LyN::K3D::SceneAiObject>* placed) {
    placed_ = placed;
    placedIndex_.clear();
    placedChildren_.clear();
    childPlacements_.clear();
    hierarchySlots_.clear();
    if (!placed) return;
    hierarchySlots_.resize(placed->size());
    placedIndex_.reserve(placed->size());
    for (size_t i = 0; i < placed->size(); i++) {
        placedIndex_.emplace((*placed)[i].objectKey, i);
        if ((*placed)[i].fatherKey) placedChildren_.push_back(i);
    }
}

void Objects::linkLevelHierarchy() {
    if (!placed_) return;
    std::unordered_map<u32, LyN::Objects::GameObject*> live;
    auto liveRead = [&] {
        live.clear();
        live.reserve(level_.size());
        for (LyN::Objects::GameObject* levelObject : level_)
            if (!levelObject->destroyed) live.emplace(levelObject->key(), levelObject);
    };

    liveRead();

    // A child the world runs hangs from its father (0x62ED80 -> 0x62F1D0), which the exe's world
    // holds like every object of its worlds: a placed father the engine's world hasn't taken in (a
    // waypoint, the shelters' CineWP_LinkCam under their sleep cameras) is taken in with its child,
    // read ahead while the level's objects are being added. [I] The engine takes the level's objects
    // in when something needs them (docs/deviations.md T22)
    for (bool more = true; more;) {
        more = false;
        for (size_t index : placedChildren_) {
            const LyN::K3D::SceneAiObject& placed = (*placed_)[index];
            if (!live.count(placed.objectKey) || live.count(placed.fatherKey)) continue;
            const auto fatherEntry = placedIndex_.find(placed.fatherKey);
            if (fatherEntry == placedIndex_.end()) continue;
            if (levelLoad_ == LevelLoad::Adding) {
                readAhead((*placed_)[fatherEntry->second]);
            } else if (takeIn((*placed_)[fatherEntry->second])) {
                more = true;
            }
        }

        if (more) liveRead();
    }

    for (size_t index : placedChildren_) {
        const LyN::K3D::SceneAiObject& placed = (*placed_)[index];
        const auto child = live.find(placed.objectKey);
        const auto father = live.find(placed.fatherKey);

        if (child == live.end() || father == live.end() || child->second->father == father->second) continue;
        child->second->hierarchyLocal = placed.hierarchyLocal;
        child->second->fatherSet(father->second);  // 0x62ED80 -> 0x62F1D0
    }
}

}  // namespace LyN::World
