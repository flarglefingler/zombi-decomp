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

// ObjectsRegistry: the part of the world's object set that takes objects in and answers who is in it. It holds the
// level read-ahead and take-in (readAhead, takeIn), the lookups by key, by serial and by the script's object word
// (levelObject, loaderHolds, loadedObject, loadedObjectBySerial, scrObjectWord, scrObject), the placed objects'
// list queries (listCount, listObject, kitObject), the render placements of the level's objects and of the scene's
// hierarchy children (hierarchyWorld, placements) and the add of a run-time object (add).
// Was: part 3 of 5 of the old Objects source (lyn/wor, lines 776 to 1074), split in wave 5.6 with no function touched.
// The other parts: Objects (construction), ObjectsLevel (the level load), ObjectsModifiers (the world modifiers, the
// pauses, the frame end) and ObjectsPass (the object pass, destroying, the flush, the render items).
// Docs: docs/deviations.md T22 (the level's objects in the engine's world), T80 (the area changes), docs/gpe/doors.md.

namespace LyN::World {

namespace {

// The .obj's list membership word (SceneAiObject::listFlagInit, +0x50) has one bit per object list.
constexpr u32 kListBitCount = 16;

// scrObjectWord gives up looking for a word that no resource key uses after that many tries.
constexpr u32 kScrWordSearchLimit = 0x0FFFFFFFu;

// An object's run-time flags (+0x18) that 0x632250's init clears: both pause flags (0x300000) and 0xC000. (The
// pause flags and the control bits that keep an object out of a pause are Objects::kFlagPausedLevel0 and its kin.)
constexpr u32 kFlagsPauseInitClear = 0x30C000u;

}  // namespace

LyN::Objects::GameObject* Objects::readAhead(const LyN::K3D::SceneAiObject& sceneObject) {
    // DAT_00DB9258 vt+0x28 (0xB92EE0 -> 0xB88A00): the loader's resource of that key, which the load
    // step adds to the world at its turn
    if (auto ahead = levelAhead_.find(sceneObject.objectKey); ahead != levelAhead_.end()) return ahead->second.get();

    std::unique_ptr<LyN::Objects::GameObject> read;
    try {
        read = this->read(sceneObject.objectKey, true);
        read->matrix = sceneObject.transform;
        read->initMatrix = sceneObject.transform;
    } catch (const std::exception& error) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", sceneObject.objectKey,
                       library_.nameOf(sceneObject.objectKey).c_str(), error.what());
    }

    return levelAhead_.emplace(sceneObject.objectKey, std::move(read)).first->second.get();
}

LyN::Objects::GameObject* Objects::takeIn(const LyN::K3D::SceneAiObject& sceneObject) {
    std::unique_ptr<LyN::Objects::GameObject> read;
    if (auto ahead = levelAhead_.find(sceneObject.objectKey); ahead != levelAhead_.end()) {
        // read before its turn (readAhead); null: it couldn't be read (logged then)
        read = std::move(ahead->second);
        levelAhead_.erase(ahead);
        if (!read) return nullptr;
    } else {
        try {
            read = this->read(sceneObject.objectKey, true);
        } catch (const std::exception& error) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", sceneObject.objectKey,
                           library_.nameOf(sceneObject.objectKey).c_str(), error.what());
            return nullptr;
        }
    }

    // Before it enters the world (its instances' reset and init read it): its volume, which
    // places it as the scene did, its COBs linked to the world's instances (the scene's, by its
    // object and .coi), its visuals the scene's draws
    LyN::Objects::GameObject* entered = enter(
        std::move(read), &sceneObject.transform,
        [&](LyN::Objects::GameObject& object) {
            object.volume = sceneObject.volume;
            object.level = true;
            object.worldKey = sceneObject.worldKey;
            for (const auto& modifier : object.modifiers()) {
                if (auto* collisionModifier = dynamic_cast<LyN::CollisionObject::Modifier*>(modifier.get());
                    collisionModifier && collision_) {
                    for (LyN::CollisionObject::Instance& instance : collision_->instances) {
                        if (instance.objectKey == sceneObject.objectKey &&
                            instance.coiKey == collisionModifier->fileKey()) {
                            collisionModifier->link(&instance);
                            break;
                        }
                    }
                }

                if (auto* visual = dynamic_cast<LyN::K3D::VisualModifier*>(modifier.get())) visual->sceneDrawnSet();
            }
        },
        levelLoad_ == LevelLoad::Adding);
    if (entered) {
        level_.push_back(entered);
        lists_.invalidate();
    }

    return entered;
}

LyN::Objects::GameObject* Objects::levelObject(u32 key, bool model) {
    if (!key) return nullptr;

    for (LyN::Objects::GameObject* object : level_)
        if (object->key() == key && !object->destroyed) return object;

    // An object the world loaded from that file itself (a kit's: Triggers.obj, the managers), not a copy
    // A destroyed ActivatorEvent can run its stop triggers while flush() is
    // erasing objects. std::remove_if moves unique_ptrs before their final
    // destructors run, so this search can see a moved-from (null) slot.
    for (const auto& object : objects_)
        if (object && object->key() == key && !object->duplicated && !object->destroyed && !object->appliedByOwner)
            return object.get();

    if (placed_) {
        if (auto placedEntry = placedIndex_.find(key); placedEntry != placedIndex_.end()) {
            // During the level load's adds the object isn't added before its turn (levelLoadBegin)
            if (levelLoad_ == LevelLoad::Adding) return readAhead((*placed_)[placedEntry->second]);

            if (LyN::Objects::GameObject* taken = takeIn((*placed_)[placedEntry->second])) {
                linkLevelHierarchy();
                return taken;
            }
        }
    }

    const bool held = loaderHolds(key);  // (ZD_LOG_UNLOADED notes a key it doesn't hold)
    return model && held ? this->model(key) : nullptr;
}

bool Objects::loaderHolds(u32 key) const {
    // 0xB88A00: the loader's table, which holds what the state's loads made (wor::loadedObjects)
    if (!key) return false;
    if (loaded_.empty() || loaded_.count(key) || loadedKits_.count(key)) return true;

    for (const auto& object : objects_)
        if (object && object->key() == key && !object->duplicated && !object->destroyed) return true;

    if (Gear::traceOn(Gear::Channel::Unloaded) && unloadedLogged_.insert(key).second)
        Gear::trace(Gear::Channel::Unloaded,
                    "object %08X (%s): no world of the level state loads it, the lookup finds none\n", key,
                    library_.nameOf(key).c_str());

    return false;
}

LyN::Objects::GameObject* Objects::loadedObject(u32 key) const {
    if (!key) return nullptr;

    for (const auto& object : objects_)
        if (object->key() == key && !object->destroyed && !object->unloaded && object->inWorld()) return object.get();

    return nullptr;
}

LyN::Objects::GameObject* Objects::loadedObjectBySerial(u32 serial) const {
    const auto found = serialObjects_.find(serial);
    if (found == serialObjects_.end() || found->second->destroyed) return nullptr;

    return found->second;
}

u32 Objects::scrObjectWord(const LyN::Objects::GameObject* object) {
    if (!object || object->destroyed) return 0;

    const u32 serial = object->debugSerialGet();
    if (const auto found = scrSerialTokens_.find(serial); found != scrSerialTokens_.end()) return found->second;

    // These words stand for pointers. Avoid every shipped resource key so a literal object
    // and a resolved object never share a word.
    for (u32 tries = 0; tries < kScrWordSearchLimit; ++tries) {
        const u32 token = nextScrToken_++;
        if (!token || library_.find(token) || scrTokenSerials_.contains(token)) continue;

        scrTokenSerials_.emplace(token, serial);
        scrSerialTokens_.emplace(serial, token);

        return token;
    }

    return 0;
}

LyN::Objects::GameObject* Objects::scrObject(u32 word) {
    if (!word) return nullptr;

    if (const auto found = scrTokenSerials_.find(word); found != scrTokenSerials_.end())
        return loadedObjectBySerial(found->second);

    return levelObject(word, false);
}

size_t Objects::listCount(u32 list) const {
    if (!placed_ || list >= kListBitCount) return 0;

    const u16 listBit = u16(1u << list);
    return size_t(
        std::count_if(placed_->begin(), placed_->end(), [listBit](const LyN::K3D::SceneAiObject& sceneObject) {
            return (sceneObject.listFlagInit & listBit) != 0;
        }));
}

LyN::Objects::GameObject* Objects::listObject(u32 list, size_t index) {
    if (!placed_ || list >= kListBitCount) return nullptr;

    const u16 listBit = u16(1u << list);
    for (const LyN::K3D::SceneAiObject& sceneObject : *placed_) {
        if (!(sceneObject.listFlagInit & listBit)) continue;
        if (index-- == 0) return levelObject(sceneObject.objectKey, false);
    }

    return nullptr;
}

LyN::Objects::GameObject* Objects::kitObject(u32 key) const {
    if (!key) return nullptr;

    for (const auto& object : objects_)
        if (object && object->key() == key && !object->duplicated && !object->destroyed) return object.get();

    return nullptr;
}

std::optional<Gear::Mat4> Objects::hierarchyWorld(const LyN::K3D::SceneAiObject& child) const {
    // 0x62F250 marks the hierarchy's children dirty when a father moves; 0x62F340 -> 0x62EB80 composes each local
    // transform with that father's current matrix. A placed object's result is kept in its slot for the call (the
    // slot is its key's first placed index, as the key's entry in the cache was); a loop and a missing father
    // answer none.
    if (!child.fatherKey) return std::nullopt;

    const size_t slotIndex = placedIndex_.find(child.objectKey)->second;
    if (hierarchySlots_[slotIndex].stamp == hierarchyStamp_) return hierarchySlots_[slotIndex].world;
    if (hierarchySlots_[slotIndex].visiting) return std::nullopt;

    hierarchySlots_[slotIndex].visiting = true;
    std::optional<Gear::Mat4> parent;
    if (const LyN::Objects::GameObject* father = lists_.levelObjectByKey(child.fatherKey)) {
        parent = father->matrix;
    } else if (auto fatherEntry = placedIndex_.find(child.fatherKey); fatherEntry != placedIndex_.end()) {
        parent = hierarchyWorld((*placed_)[fatherEntry->second]);
    }

    HierarchySlot& slot = hierarchySlots_[slotIndex];
    slot.visiting = false;
    slot.stamp = hierarchyStamp_;
    slot.world = parent ? std::optional<Gear::Mat4>(LyN::Math::mul(child.hierarchyLocal, *parent)) : std::nullopt;

    return slot.world;
}

const std::vector<LyN::K3D::ObjectPlacement>& Objects::placements() const {
    // Kept whole (about 100 lines): its steps (the level objects, the scene's hierarchy children, the destroyed ones)
    // fill one list through one cursor. Cutting the level objects' step into a file-local function changed the
    // compiled code (wave 5.6a, cleanup_tucheck.py), so the parity check refuses the cut.
    lists_.update(objects_, level_);

    // (ZD_CHECK_OBJECT_LISTS: the original function's answer, to compare with this one's)
    const std::vector<LyN::K3D::ObjectPlacement> expected =
        ObjectsCheck::enabled() ? ObjectsCheck::placements(*this) : std::vector<LyN::K3D::ObjectPlacement>{};
    std::vector<LyN::K3D::ObjectPlacement>& placementList = placements_;
    size_t count = 0;

    // The entries are reused from call to call: each one is set in full, its vectors emptied and refilled
    auto nextPlacement = [&]() -> LyN::K3D::ObjectPlacement& {
        if (count == placementList.size()) placementList.emplace_back();
        return placementList[count++];
    };

    for (const ObjectLists::LevelEntry& entry : lists_.level()) {
        const LyN::Objects::GameObject* object = entry.object;
        if (object->destroyed) continue;

        LyN::K3D::ObjectPlacement& placement = nextPlacement();
        placement.objectKey = object->key();
        placement.transform = object->matrix;
        placement.sectors = object->sectors;
        placement.hiddenVisuals.clear();
        placement.viewports.clear();
        placement.lightsVisible = (object->flags & LyN::Objects::GameObject::kFlagLights) != 0;
        placement.lightMultipliers.clear();
        placement.lensFlares.clear();
        placement.precompGroups.reset();

        for (u32 i = entry.lights[0]; i < entry.lights[1]; i++) {
            const LyN::K3D::LightModifier* light = lists_.levelLights()[i];
            placement.lightMultipliers.emplace_back(light->fileKey(), light->multiplier());
        }

        for (u32 i = entry.flares[0]; i < entry.flares[1]; i++) {
            const LyN::K3D::LensFlareModifier* flare = lists_.levelFlares()[i];
            placement.lensFlares.push_back({flare->fileKey(), flare->registered(), flare->intensity()});
        }

        if (const LyN::RenderParams::Modifier* renderParams = entry.renderParams)
            placement.precompGroups = std::array<f32, 4>{
                renderParams->settings().precompGroups[0], renderParams->settings().precompGroups[1],
                renderParams->settings().precompGroups[2], renderParams->settings().precompGroups[3]};

        // A visual whose modifier doesn't render, or whose object isn't asked to render (control
        // 0x20, the scene's rule at load), is out of the visibility manager (0x63F550)
        for (u32 i = entry.visuals[0]; i < entry.visuals[1]; i++) {
            const LyN::K3D::VisualModifier* visual = lists_.levelVisuals()[i];
            if (!visual->sceneDrawn()) continue;

            if (!visual->rendered() || !(object->flags & LyN::Objects::GameObject::kFlagVisuals) ||
                visual->drawnAsItem())
                placement.hiddenVisuals.push_back(visual->fileKey());
            placement.viewports.emplace_back(visual->fileKey(), visual->viewportVisibility());
        }
    }

    // 0x62F250 marks the hierarchy's children dirty when a father moves;
    // 0x62F340 -> 0x62EB80 composes each local transform with that father's
    // current matrix. The scene's non-AI objects aren't run by this host world,
    // so carry their render placements through the same file hierarchy here.
    // This also works after a continue: the live door has its restored matrix,
    // while placed_ holds the newly loaded area's original local child matrix.
    if (placed_) {
        if (hierarchySlots_.size() != placed_->size()) hierarchySlots_.assign(placed_->size(), HierarchySlot{});
        if (childPlacements_.size() != placed_->size()) childPlacements_.assign(placed_->size(), ChildPlacement{});

        if (++hierarchyStamp_ == 0) {  // (the counter wrapped: no slot's stamp is this call's)
            for (HierarchySlot& slot : hierarchySlots_) slot.stamp = 0;
            hierarchyStamp_ = 1;
        }

        for (size_t index : placedChildren_) {
            const auto& child = (*placed_)[index];
            if (lists_.levelObjectByKey(child.objectKey) || !child.renderedAtLoad) continue;

            const auto world = hierarchyWorld(child);
            if (!world) continue;

            LyN::K3D::ObjectPlacement& placement = nextPlacement();
            placement.objectKey = child.objectKey;
            placement.transform = *world;
            placement.hiddenVisuals.clear();
            placement.viewports.clear();
            placement.lightsVisible = true;
            placement.lightMultipliers.clear();
            placement.lensFlares.clear();
            placement.precompGroups.reset();
            placement.sectors = LyN::K3D::SectorList{};

            if (sectors_ && (!sectors_->empty() || !child.sectoExceptions.empty())) {
                // The sectors its volume overlaps at that matrix: a function of the placed object and the matrix,
                // so kept while the matrix is the same
                ChildPlacement& kept = childPlacements_[index];
                if (!kept.valid || std::memcmp(kept.world.m, world->m, sizeof(world->m)) != 0) {
                    kept.world = *world;
                    kept.sectors = LyN::K3D::placeObject(*sectors_, child.volume, child.controlFlags, child.sectoMask,
                                                         child.sectoExceptions, *world)
                                       .sectors;
                    kept.valid = true;
                }

                placement.sectors = kept.sectors;
            }
        }
    }

    // The level objects destroyed (a picked-up item): their scene draws hidden for good
    for (const LyN::K3D::ObjectPlacement& goneObject : gone_) nextPlacement() = goneObject;

    placementList.resize(count);
    if (ObjectsCheck::enabled()) ObjectsCheck::comparePlacements(placementList, expected);

    return placementList;
}

LyN::Objects::GameObject* Objects::add(std::unique_ptr<LyN::Objects::GameObject> object) {
    // The object's init (0x632250, unless its control bit 0x4000000, which 0x633320 sets on a copy and
    // GameObject::duplicate answers by taking the model's bits instead): its pause
    // flags (+0x18 & 0x300000, and 0xC000) cleared, then set from the world's pauses for a pausable
    // object, so an object made while the world is paused (an area change's, during the loading) waits
    // for the unpause
    object->flags &= ~kFlagsPauseInitClear;
    if ((flags_ & kWorldPausedLevel0) && !(object->control & kControlNotPausableLevel0))
        object->flags |= kFlagPausedLevel0;
    if ((flags_ & kWorldPausedLevel1) && !(object->control & kControlNotPausableLevel1))
        object->flags |= kFlagPausedLevel1;

    object->serial = ++serial_;
    object->maker = applying_;
    serialObjects_.emplace(object->serial, object.get());
    objects_.push_back(std::move(object));
    lists_.invalidate();

    return objects_.back().get();
}

}  // namespace LyN::World
