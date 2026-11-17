#include "World/Objects.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>

#include "Actions/ActionModifier.h"
#include "Animation/AnimationModifier.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/Instance.h"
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
#include "Math/matrix.h"
#include "Objects/ObjectModifier.h"
#include "Objects/Object.h"
#include "K3D/RenderParamsManager.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKitModifier.h"
#include "Sound/SnlModifier.h"
#include "Script/modifier.h"
#include "Script/world_reinit.h"
#include "World/ObjectLists.h"
#include "World/World.h"
#include "Texts/TextModifier.h"
#include "Particles/ParticleModifier.h"
#include "Particles/ParticleSystem.h"
#include "Zones/ZoneModifier.h"
#include "Tables/TableModifier.h"
#include "Gear/Logging/Trace.h"

// ObjectsLevel (part 2 of 5 of the old Objects source, split in wave 5.6, no function touched): the level load
// and its init steps: the object list of a scene, the zone, component and body passes, the placed hierarchy.

namespace LyN::World {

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
            std::vector<std::pair<size_t, u32>> left;
            for (const auto& [key, o] : levelAhead_)
                if (o) left.emplace_back(placedIndex_.count(key) ? placedIndex_.at(key) : SIZE_MAX, key);
            if (left.empty()) break;
            std::sort(left.begin(), left.end());
            for (const auto& [index, key] : left) {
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
        LyN::Objects::GameObject* o = loadedObjectBySerial(levelInits_[levelInitAt_++]);
        if (o && o->initPending) {
            levelInit(*o);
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
        if (object && !object->destroyed)
            for (const auto& modifier : object->modifiers()) modifier->initFinish();
    }

    // (every object of the load is applied from here: the objects pass runs after the whole init)
    for (u64 serial : pending)
        if (LyN::Objects::GameObject* object = loadedObjectBySerial(serial)) object->initFinishPending = false;
}

void Objects::levelInit(LyN::Objects::GameObject& o) {
    // 0x601E90: its father first while the father waits (+0xC's object, flag 0x10), then the object:
    // the flags 0x40000 and 0x80000, its init (0x632250); its placement (0x63E1E0) is made as it
    // enters the world here (enter)
    if (o.father && o.father->initPending && !o.father->destroyed) levelInit(*o.father);
    if (!o.initPending) return;
    o.initPending = false;
    initialise(o, true);
}

size_t Objects::loadLevel(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool registered = false;
        try {
            auto bytes = library_.read(so.objectKey);
            if (!bytes) continue;
            const LyN::Objects::Object file = LyN::Objects::parse(LyN::Resource::Resource(std::move(*bytes)));
            for (const LyN::Resource::Ref* ref : file.components(LyN::AiNative::kComponent))
                if (classes_.find(LyN::AiNative::readComponent(library_, ref->key).className)) registered = true;
        } catch (const std::exception& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", so.objectKey,
                           library_.nameOf(so.objectKey).c_str(), e.what());
            continue;
        }

        if (!registered) continue;

        // (already in the world when an object taken in before named it, levelObject)
        bool in = false;
        for (const LyN::Objects::GameObject* l : level_) in = in || l->key() == so.objectKey;
        if (in) continue;
        if (!takeIn(so)) continue;
        n++;
    }

    linkLevelHierarchy();
    return n;
}

size_t Objects::loadLevelZones(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool in = false;
        for (const LyN::Objects::GameObject* l : level_) in = in || l->key() == so.objectKey;
        if (in) continue;
        if (takeIn(so)) n++;
    }

    linkLevelHierarchy();
    return n;
}

size_t Objects::loadLevelComponents(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool in = false;
        for (const LyN::Objects::GameObject* o : level_) in = in || (!o->destroyed && o->key() == so.objectKey);
        if (!in && takeIn(so)) ++n;
    }

    linkLevelHierarchy();
    return n;
}

size_t Objects::loadLevelBodies(const std::vector<LyN::K3D::SceneAiObject>& objects) {
    size_t n = 0;
    for (const LyN::K3D::SceneAiObject& so : objects) {
        bool in = false;
        for (const LyN::Objects::GameObject* l : level_) in = in || l->key() == so.objectKey;
        if (in) continue;
        if (takeIn(so)) n++;
    }

    linkLevelHierarchy();
    return n;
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
        for (LyN::Objects::GameObject* o : level_)
            if (!o->destroyed) live.emplace(o->key(), o);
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
            const auto f = placedIndex_.find(placed.fatherKey);
            if (f == placedIndex_.end()) continue;
            if (levelLoad_ == LevelLoad::Adding) {
                readAhead((*placed_)[f->second]);
            } else if (takeIn((*placed_)[f->second])) {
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
