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

// ObjectsRegistry (part 3 of 5 of the old Objects source, split in wave 5.6, no function touched): taking objects
// in (the read-ahead, the level object lookups, the list queries, the placements and the add).

namespace LyN::World {

LyN::Objects::GameObject* Objects::readAhead(const LyN::K3D::SceneAiObject& so) {
    // DAT_00DB9258 vt+0x28 (0xB92EE0 -> 0xB88A00): the loader's resource of that key, which the load
    // step adds to the world at its turn
    if (auto it = levelAhead_.find(so.objectKey); it != levelAhead_.end()) return it->second.get();
    std::unique_ptr<LyN::Objects::GameObject> read;
    try {
        read = this->read(so.objectKey, true);
        read->matrix = so.transform;
        read->initMatrix = so.transform;
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", so.objectKey,
                       library_.nameOf(so.objectKey).c_str(), e.what());
    }

    return levelAhead_.emplace(so.objectKey, std::move(read)).first->second.get();
}

LyN::Objects::GameObject* Objects::takeIn(const LyN::K3D::SceneAiObject& so) {
    std::unique_ptr<LyN::Objects::GameObject> read;
    if (auto it = levelAhead_.find(so.objectKey); it != levelAhead_.end()) {
        // read before its turn (readAhead); null: it couldn't be read (logged then)
        read = std::move(it->second);
        levelAhead_.erase(it);
        if (!read) return nullptr;
    } else {
        try {
            read = this->read(so.objectKey, true);
        } catch (const std::exception& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", so.objectKey,
                           library_.nameOf(so.objectKey).c_str(), e.what());
            return nullptr;
        }
    }

    // Before it enters the world (its instances' reset and init read it): its volume, which
    // places it as the scene did, its COBs linked to the world's instances (the scene's, by its
    // object and .coi), its visuals the scene's draws
    LyN::Objects::GameObject* o = enter(
        std::move(read), &so.transform,
        [&](LyN::Objects::GameObject& g) {
            g.volume = so.volume;
            g.level = true;
            g.worldKey = so.worldKey;
            for (const auto& m : g.modifiers()) {
                if (auto* c = dynamic_cast<LyN::CollisionObject::Modifier*>(m.get()); c && collision_) {
                    for (LyN::CollisionObject::Instance& i : collision_->instances)
                        if (i.objectKey == so.objectKey && i.coiKey == c->fileKey()) {
                            c->link(&i);
                            break;
                        }
                }

                if (auto* v = dynamic_cast<LyN::K3D::VisualModifier*>(m.get())) v->sceneDrawnSet();
            }
        },
        levelLoad_ == LevelLoad::Adding);
    if (o) {
        level_.push_back(o);
        lists_.invalidate();
    }

    return o;
}

LyN::Objects::GameObject* Objects::levelObject(u32 key, bool model) {
    if (!key) return nullptr;
    for (LyN::Objects::GameObject* o : level_)
        if (o->key() == key && !o->destroyed) return o;

    // An object the world loaded from that file itself (a kit's: Triggers.obj, the managers), not a copy
    // A destroyed ActivatorEvent can run its stop triggers while flush() is
    // erasing objects. std::remove_if moves unique_ptrs before their final
    // destructors run, so this search can see a moved-from (null) slot.
    for (const auto& o : objects_)
        if (o && o->key() == key && !o->duplicated && !o->destroyed && !o->appliedByOwner) return o.get();
    if (placed_) {
        if (auto it = placedIndex_.find(key); it != placedIndex_.end()) {
            // During the level load's adds the object isn't added before its turn (levelLoadBegin)
            if (levelLoad_ == LevelLoad::Adding) return readAhead((*placed_)[it->second]);
            if (LyN::Objects::GameObject* o = takeIn((*placed_)[it->second])) {
                linkLevelHierarchy();
                return o;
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
    for (const auto& o : objects_)
        if (o && o->key() == key && !o->duplicated && !o->destroyed) return true;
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
    for (u32 count = 0; count < 0x0FFFFFFFu; ++count) {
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
    if (!placed_ || list >= 16) return 0;
    const u16 bit = u16(1u << list);
    return size_t(std::count_if(placed_->begin(), placed_->end(),
                                [bit](const LyN::K3D::SceneAiObject& o) { return (o.listFlagInit & bit) != 0; }));
}

LyN::Objects::GameObject* Objects::listObject(u32 list, size_t index) {
    if (!placed_ || list >= 16) return nullptr;
    const u16 bit = u16(1u << list);
    for (const LyN::K3D::SceneAiObject& o : *placed_) {
        if (!(o.listFlagInit & bit)) continue;
        if (index-- == 0) return levelObject(o.objectKey, false);
    }

    return nullptr;
}

LyN::Objects::GameObject* Objects::kitObject(u32 key) const {
    if (!key) return nullptr;
    for (const auto& o : objects_)
        if (o && o->key() == key && !o->duplicated && !o->destroyed) return o.get();
    return nullptr;
}

std::optional<Gear::Mat4> Objects::hierarchyWorld(const LyN::K3D::SceneAiObject& child) const {
    // 0x62F250 marks the hierarchy's children dirty when a father moves; 0x62F340 -> 0x62EB80 composes each local
    // transform with that father's current matrix. A placed object's result is kept in its slot for the call (the
    // slot is its key's first placed index, as the key's entry in the cache was); a loop and a missing father
    // answer none.
    if (!child.fatherKey) return std::nullopt;
    const size_t own = placedIndex_.find(child.objectKey)->second;
    if (hierarchySlots_[own].stamp == hierarchyStamp_) return hierarchySlots_[own].world;
    if (hierarchySlots_[own].visiting) return std::nullopt;
    hierarchySlots_[own].visiting = true;
    std::optional<Gear::Mat4> parent;
    if (const LyN::Objects::GameObject* father = lists_.levelObjectByKey(child.fatherKey)) {
        parent = father->matrix;
    } else if (auto it = placedIndex_.find(child.fatherKey); it != placedIndex_.end()) {
        parent = hierarchyWorld((*placed_)[it->second]);
    }

    HierarchySlot& slot = hierarchySlots_[own];
    slot.visiting = false;
    slot.stamp = hierarchyStamp_;
    slot.world = parent ? std::optional<Gear::Mat4>(LyN::Math::mul(child.hierarchyLocal, *parent)) : std::nullopt;

    return slot.world;
}

const std::vector<LyN::K3D::ObjectPlacement>& Objects::placements() const {
    lists_.update(objects_, level_);

    // (ZD_CHECK_OBJECT_LISTS: the original function's answer, to compare with this one's)
    const std::vector<LyN::K3D::ObjectPlacement> expected =
        ObjectsCheck::enabled() ? ObjectsCheck::placements(*this) : std::vector<LyN::K3D::ObjectPlacement>{};
    std::vector<LyN::K3D::ObjectPlacement>& out = placements_;
    size_t count = 0;

    // The entries are reused from call to call: each one is set in full, its vectors emptied and refilled
    auto next = [&]() -> LyN::K3D::ObjectPlacement& {
        if (count == out.size()) out.emplace_back();
        return out[count++];
    };
    for (const ObjectLists::LevelEntry& e : lists_.level()) {
        const LyN::Objects::GameObject* o = e.object;
        if (o->destroyed) continue;
        LyN::K3D::ObjectPlacement& p = next();
        p.objectKey = o->key();
        p.transform = o->matrix;
        p.sectors = o->sectors;
        p.hiddenVisuals.clear();
        p.viewports.clear();
        p.lightsVisible = (o->flags & LyN::Objects::GameObject::kFlagLights) != 0;
        p.lightMultipliers.clear();
        p.lensFlares.clear();
        p.precompGroups.reset();
        for (u32 i = e.lights[0]; i < e.lights[1]; i++) {
            const LyN::K3D::LightModifier* l = lists_.levelLights()[i];
            p.lightMultipliers.emplace_back(l->fileKey(), l->multiplier());
        }

        for (u32 i = e.flares[0]; i < e.flares[1]; i++) {
            const LyN::K3D::LensFlareModifier* f = lists_.levelFlares()[i];
            p.lensFlares.push_back({f->fileKey(), f->registered(), f->intensity()});
        }

        if (const LyN::RenderParams::Modifier* r = e.renderParams)
            p.precompGroups = std::array<f32, 4>{r->settings().precompGroups[0], r->settings().precompGroups[1],
                                                 r->settings().precompGroups[2], r->settings().precompGroups[3]};

        // A visual whose modifier doesn't render, or whose object isn't asked to render (control
        // 0x20, the scene's rule at load), is out of the visibility manager (0x63F550)
        for (u32 i = e.visuals[0]; i < e.visuals[1]; i++) {
            const LyN::K3D::VisualModifier* v = lists_.levelVisuals()[i];
            if (!v->sceneDrawn()) continue;
            if (!v->rendered() || !(o->flags & LyN::Objects::GameObject::kFlagVisuals) || v->drawnAsItem())
                p.hiddenVisuals.push_back(v->fileKey());
            p.viewports.emplace_back(v->fileKey(), v->viewportVisibility());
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
            LyN::K3D::ObjectPlacement& p = next();
            p.objectKey = child.objectKey;
            p.transform = *world;
            p.hiddenVisuals.clear();
            p.viewports.clear();
            p.lightsVisible = true;
            p.lightMultipliers.clear();
            p.lensFlares.clear();
            p.precompGroups.reset();
            p.sectors = LyN::K3D::SectorList{};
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

                p.sectors = kept.sectors;
            }
        }
    }

    // The level objects destroyed (a picked-up item): their scene draws hidden for good
    for (const LyN::K3D::ObjectPlacement& g : gone_) next() = g;
    out.resize(count);
    if (ObjectsCheck::enabled()) ObjectsCheck::comparePlacements(out, expected);

    return out;
}

LyN::Objects::GameObject* Objects::add(std::unique_ptr<LyN::Objects::GameObject> o) {
    // The object's init (0x632250, unless its control bit 0x4000000, which 0x633320 sets on a copy and
    // GameObject::duplicate answers by taking the model's bits instead): its pause
    // flags (+0x18 & 0x300000, and 0xC000) cleared, then set from the world's pauses for a pausable
    // object, so an object made while the world is paused (an area change's, during the loading) waits
    // for the unpause
    o->flags &= ~0x30C000u;
    if ((flags_ & 0x1000u) && !(o->control & 0x4000u)) o->flags |= 0x100000u;
    if ((flags_ & 0x2000u) && !(o->control & 0x8000u)) o->flags |= 0x200000u;
    o->serial = ++serial_;
    o->maker = applying_;
    serialObjects_.emplace(o->serial, o.get());
    objects_.push_back(std::move(o));
    lists_.invalidate();

    return objects_.back().get();
}

}  // namespace LyN::World
