#include "World/ObjectLists.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <unordered_set>

#include "Events/EventModifier.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/ShapeSpriteGen.h"
#include "K3D/LensFlare.h"
#include "K3D/LightModifier.h"
#include "K3D/Visual/VisualModifier.h"
#include "Objects/GameObject.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Particles/ParticleModifier.h"
#include "Gear/Logging/Log.h"
#include "Math/Matrices.h"
#include "Objects/Object.h"
#include "World/Objects.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

// ObjectLists (source): the world's per-kind lists of its objects' modifiers (ObjectLists::kindsOf, update,
// levelObjectByKey), then the ZD_CHECK_OBJECT_LISTS=1 comparison (ObjectsCheck): the original per-frame sweeps, each a
// dynamic_cast per modifier, kept as the reference every sweep of the lists is compared with.
// Was: object_lists.cpp (the lists), objects_check.cpp (the check).
// Docs: docs/performance_report.md (the per-frame sweeps), docs/engine.md (the debug variables).

namespace LyN::World {

using namespace ModifierKind;

u32 ObjectLists::kindsOf(const LyN::Objects::Modifier& modifier) {
    if (const u32 known = modifier.kinds()) return known;

    // The classes the sweeps asked for, each as the dynamic_cast they did (every one is a final class: no class is
    // two kinds, but the sweeps' else-if chains are kept where they were, in the lists' building)
    u32 kinds = kKnown;
    if (dynamic_cast<const LyN::K3D::VisualModifier*>(&modifier)) kinds |= kVisual | kRenderUpdate;
    if (dynamic_cast<const LyN::Particles::Modifier*>(&modifier)) kinds |= kParticles | kRenderUpdate;
    if (dynamic_cast<const LyN::K3D::TrailModifier*>(&modifier)) kinds |= kTrail | kRenderUpdate;
    if (dynamic_cast<const LyN::K3D::ShapeSpriteGenModifier*>(&modifier)) kinds |= kRenderUpdate;
    if (dynamic_cast<const LyN::K3D::EffectModifier*>(&modifier)) kinds |= kEffect;
    if (dynamic_cast<const LyN::Events::EventModifier*>(&modifier)) kinds |= kEvent;
    if (dynamic_cast<const LyN::K3D::LightModifier*>(&modifier)) kinds |= kLight;
    if (dynamic_cast<const LyN::K3D::LensFlareModifier*>(&modifier)) kinds |= kLensFlare;
    if (dynamic_cast<const LyN::RenderParams::Modifier*>(&modifier)) kinds |= kRenderParams;
    if (dynamic_cast<const LyN::Skeleton::Modifier*>(&modifier)) kinds |= kSkeleton;
    modifier.kindsSet(kinds);

    return kinds;
}

void ObjectLists::update(const std::vector<std::unique_ptr<LyN::Objects::GameObject>>& objects,
                         const std::vector<LyN::Objects::GameObject*>& level) {
    if (valid_) return;
    visuals_.clear();
    particles_.clear();
    trails_.clear();
    effects_.clear();
    videoEvents_.clear();
    lights_.clear();
    renderUpdates_.clear();
    level_.clear();
    levelLights_.clear();
    levelFlares_.clear();
    levelVisuals_.clear();
    levelSkeletons_.clear();
    levelKeys_.clear();

    // The world's objects, in order, each one's modifiers in its list's order: the order the sweeps walked
    for (const auto& owned : objects) {
        LyN::Objects::GameObject* object = owned.get();
        if (!object) continue;
        for (const auto& ownedModifier : object->modifiers()) {
            const u32 kinds = kindsOf(*ownedModifier);
            LyN::Objects::Modifier* modifier = ownedModifier.get();
            if (kinds & kVisual) visuals_.push_back({object, static_cast<LyN::K3D::VisualModifier*>(modifier)});
            if (kinds & kParticles) particles_.push_back({object, static_cast<LyN::Particles::Modifier*>(modifier)});
            if (kinds & kTrail) trails_.push_back({object, static_cast<LyN::K3D::TrailModifier*>(modifier)});
            if (kinds & kEffect) effects_.push_back({object, static_cast<LyN::K3D::EffectModifier*>(modifier)});
            if (kinds & kEvent) {
                auto* event = static_cast<LyN::Events::EventModifier*>(modifier);
                if (event->hasVideos()) videoEvents_.push_back({object, event});
            }

            if (kinds & kLight) lights_.push_back({object, static_cast<LyN::K3D::LightModifier*>(modifier)});
            if (kinds & kRenderUpdate)
                renderUpdates_.push_back(
                    {object, modifier, (kinds & kTrail) ? static_cast<LyN::K3D::TrailModifier*>(modifier) : nullptr});
        }
    }

    // The level objects, in their order, with what placements() and the level's render update read of each
    for (LyN::Objects::GameObject* object : level) {
        // (index 0 of lights, flares and visuals is where the object's modifiers begin in the flat list, index 1
        // where they end)
        LevelEntry entry{object, nullptr, nullptr, {}, {}, {}};
        entry.lights[0] = u32(levelLights_.size());
        entry.flares[0] = u32(levelFlares_.size());
        entry.visuals[0] = u32(levelVisuals_.size());
        for (const auto& ownedModifier : object->modifiers()) {
            const u32 kinds = kindsOf(*ownedModifier);
            LyN::Objects::Modifier* modifier = ownedModifier.get();

            // (placements() asked light, then lens flare, then render parameters of each modifier: the first that fits)
            if (kinds & kLight)
                levelLights_.push_back(static_cast<LyN::K3D::LightModifier*>(modifier));
            else if (kinds & kLensFlare)
                levelFlares_.push_back(static_cast<LyN::K3D::LensFlareModifier*>(modifier));
            else if (kinds & kRenderParams)
                entry.renderParams = static_cast<LyN::RenderParams::Modifier*>(modifier);  // (the last one's)
            if (kinds & kVisual) levelVisuals_.push_back(static_cast<LyN::K3D::VisualModifier*>(modifier));
            if (kinds & kSkeleton) entry.skeleton = static_cast<LyN::Skeleton::Modifier*>(modifier);  // (the last one)
        }

        entry.lights[1] = u32(levelLights_.size());
        entry.flares[1] = u32(levelFlares_.size());
        entry.visuals[1] = u32(levelVisuals_.size());
        if (entry.skeleton) levelSkeletons_.push_back(u32(level_.size()));
        levelKeys_.emplace_back(object->key(), object);
        level_.push_back(entry);
    }

    std::stable_sort(levelKeys_.begin(), levelKeys_.end(),
                     [](const auto& left, const auto& right) { return left.first < right.first; });
    valid_ = true;
}

const LyN::Objects::GameObject* ObjectLists::levelObjectByKey(u32 key) const {
    auto it = std::lower_bound(levelKeys_.begin(), levelKeys_.end(), key,
                               [](const auto& entry, u32 searchKey) { return entry.first < searchKey; });
    for (; it != levelKeys_.end() && it->first == key; ++it)
        if (!it->second->destroyed) return it->second;

    return nullptr;
}

// ZD_CHECK_OBJECT_LISTS=1: every per-frame sweep of the world's objects (World/Objects.cpp), compared with the
// original sweep it replaced, each time it runs. The original sweeps tested every modifier of every object by class
// (a dynamic_cast each); they are kept here as the reference. A sweep that visits other modifiers, or the same ones in
// another order, stops the run with the first difference. Off, nothing here runs.
namespace {

struct Tally {
    unsigned long compared = 0;
    ~Tally() {
        if (compared)
            Gear::trace(Gear::Channel::ObjectLists,
                        "ZD_CHECK_OBJECT_LISTS: %lu sweeps compared with the original sweeps, no difference\n",
                        compared);
    }
};

Tally& tally() {
    static Tally instance;
    return instance;
}

[[noreturn]] void fail(const char* sweep, const std::string& what) {
    Gear::trace(Gear::Channel::ObjectLists, "ZD_CHECK_OBJECT_LISTS: %s differs from the original sweep: %s\n", sweep,
                what.c_str());
    std::fflush(stderr);
    std::abort();
}

bool sameSectors(const LyN::K3D::SectorList& left, const LyN::K3D::SectorList& right) {
    return left.count == right.count && std::equal(left.sector, left.sector + left.count, right.sector);
}

bool sameMatrix(const Gear::Mat4& left, const Gear::Mat4& right) {
    return std::memcmp(left.m, right.m, sizeof(left.m)) == 0;
}

}  // namespace

bool ObjectsCheck::enabled() {
    static const bool on = [] {
        const char* value = Gear::switchGet("ZD_CHECK_OBJECT_LISTS");
        return value && *value && *value != '0';
    }();

    return on;
}

void ObjectsCheck::compare(const char* sweep, const std::vector<const LyN::Objects::Modifier*>& got,
                           const std::vector<const LyN::Objects::Modifier*>& expected) {
    tally().compared++;
    if (got == expected) return;
    size_t at = 0;
    while (at < got.size() && at < expected.size() && got[at] == expected[at]) at++;
    fail(sweep, Gear::format("%zu modifiers where the original visits %zu, the first difference at %zu", got.size(),
                             expected.size(), at));
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::shownVisuals(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& object : world.objects_) {
        if (object->destroyed) continue;
        for (const auto& modifier : object->modifiers())
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get());
                visual && visual->itemShown())
                out.push_back(visual);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredParticles(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& object : world.objects_) {
        if (object->destroyed) continue;
        for (const auto& modifier : object->modifiers())
            if (const auto* particles = dynamic_cast<const LyN::Particles::Modifier*>(modifier.get());
                particles && particles->registered())
                out.push_back(particles);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredTrails(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& object : world.objects_) {
        if (object->destroyed) continue;
        for (const auto& modifier : object->modifiers())
            if (const auto* trail = dynamic_cast<const LyN::K3D::TrailModifier*>(modifier.get());
                trail && trail->registered())
                out.push_back(trail);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredEffects(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& object : world.objects_) {
        if (object->destroyed) continue;
        for (const auto& modifier : object->modifiers())
            if (const auto* effect = dynamic_cast<const LyN::K3D::EffectModifier*>(modifier.get());
                effect && effect->registered())
                out.push_back(effect);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredLights(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& object : world.objects_) {
        const bool sceneLights = object->level && (object->control & LyN::Objects::kControlRenderInit);
        for (const auto& modifier : object->modifiers())
            if (const auto* light = dynamic_cast<const LyN::K3D::LightModifier*>(modifier.get());
                light && light->registered() && !(sceneLights && light->fileRendered()))
                out.push_back(light);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::renderUpdates(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& object : world.objects_) {
        if (object->destroyed) continue;
        for (const auto& modifier : object->modifiers()) {
            // (the sweep called every modifier's renderUpdate: these four classes are the ones that override it)
            if (dynamic_cast<const LyN::K3D::TrailModifier*>(modifier.get()) ||
                dynamic_cast<const LyN::K3D::ShapeSpriteGenModifier*>(modifier.get()) ||
                dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get()) ||
                dynamic_cast<const LyN::Particles::Modifier*>(modifier.get()))
                out.push_back(modifier.get());
        }
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::levelSkeletons(const Objects& world) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const LyN::Objects::GameObject* object : world.level_) {
        if (object->destroyed) continue;
        const LyN::Skeleton::Modifier* skeleton = nullptr;
        for (const auto& modifier : object->modifiers())
            if (const auto* candidate = dynamic_cast<const LyN::Skeleton::Modifier*>(modifier.get()))
                skeleton = candidate;
        if (!skeleton) continue;
        out.push_back(skeleton);
        for (const auto& modifier : object->modifiers())
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get()))
                if (visual->sceneDrawn()) out.push_back(visual);
    }

    return out;
}

std::vector<LyN::Events::EventVideoFrame> ObjectsCheck::videoFrames(const Objects& world) {
    std::vector<LyN::Events::EventVideoFrame> frames;
    for (const auto& object : world.objects_) {
        if (object->destroyed) continue;
        for (const auto& modifier : object->modifiers()) {
            const auto* event = dynamic_cast<const LyN::Events::EventModifier*>(modifier.get());
            if (!event) continue;
            auto active = event->videoFrames();
            frames.insert(frames.end(), active.begin(), active.end());
        }
    }

    return frames;
}

void ObjectsCheck::compareVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& got,
                                      const std::vector<LyN::Events::EventVideoFrame>& expected) {
    tally().compared++;
    bool same = got.size() == expected.size();
    for (size_t i = 0; same && i < got.size(); i++)
        same = got[i].textureKey == expected[i].textureKey && got[i].display == expected[i].display &&
               got[i].fullScreen == expected[i].fullScreen && got[i].frame == expected[i].frame;
    if (!same)
        fail("eventVideoFrames", Gear::format("%zu frames where the original gives %zu", got.size(), expected.size()));
}

// The original placements(), as it was before the lists
std::vector<LyN::K3D::ObjectPlacement> ObjectsCheck::placements(const Objects& world) {
    std::vector<LyN::K3D::ObjectPlacement> out;
    std::unordered_map<u32, const LyN::Objects::GameObject*> live;

    // The level objects that are not destroyed: their transform, sectors, lights, lens flares, render parameters
    // and the scene-drawn visuals' visibility
    for (const LyN::Objects::GameObject* object : world.level_) {
        if (object->destroyed) continue;
        live.emplace(object->key(), object);
        LyN::K3D::ObjectPlacement placement;
        placement.objectKey = object->key();
        placement.transform = object->matrix;
        placement.sectors = object->sectors;
        placement.lightsVisible = (object->flags & LyN::Objects::GameObject::kFlagLights) != 0;
        for (const auto& modifier : object->modifiers())
            if (const auto* light = dynamic_cast<const LyN::K3D::LightModifier*>(modifier.get()))
                placement.lightMultipliers.emplace_back(light->fileKey(), light->multiplier());
            else if (const auto* flare = dynamic_cast<const LyN::K3D::LensFlareModifier*>(modifier.get()))
                placement.lensFlares.push_back({flare->fileKey(), flare->registered(), flare->intensity()});
            else if (const auto* renderParams = dynamic_cast<const LyN::RenderParams::Modifier*>(modifier.get()))
                placement.precompGroups = std::array<f32, 4>{
                    renderParams->settings().precompGroups[0], renderParams->settings().precompGroups[1],
                    renderParams->settings().precompGroups[2], renderParams->settings().precompGroups[3]};
        for (const auto& modifier : object->modifiers())
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(modifier.get());
                visual && visual->sceneDrawn()) {
                if (!visual->rendered() || !(object->flags & LyN::Objects::GameObject::kFlagVisuals) ||
                    visual->drawnAsItem())
                    placement.hiddenVisuals.push_back(visual->fileKey());
                placement.viewports.emplace_back(visual->fileKey(), visual->viewportVisibility());
            }
        out.push_back(std::move(placement));
    }

    // The placed objects the level's file gave that are not in the world (hierarchy children): the father's transform
    // followed up the chain, each one worked out once
    if (world.placed_) {
        std::unordered_map<u32, std::optional<Gear::Mat4>> cache;
        std::unordered_set<u32> visiting;
        std::function<std::optional<Gear::Mat4>(const LyN::K3D::SceneAiObject&)> followed =
            [&](const LyN::K3D::SceneAiObject& child) -> std::optional<Gear::Mat4> {
            if (!child.fatherKey) return std::nullopt;
            if (auto it = cache.find(child.objectKey); it != cache.end()) return it->second;
            if (!visiting.insert(child.objectKey).second) return std::nullopt;
            std::optional<Gear::Mat4> parent;
            if (auto it = live.find(child.fatherKey); it != live.end())
                parent = it->second->matrix;
            else if (auto it = world.placedIndex_.find(child.fatherKey); it != world.placedIndex_.end())
                parent = followed((*world.placed_)[it->second]);
            visiting.erase(child.objectKey);
            return cache[child.objectKey] =
                       parent ? std::optional<Gear::Mat4>(LyN::Math::mul(child.hierarchyLocal, *parent)) : std::nullopt;
        };
        for (size_t index : world.placedChildren_) {
            const auto& child = (*world.placed_)[index];
            if (live.count(child.objectKey) || !child.renderedAtLoad) continue;
            const auto worldTransform = followed(child);
            if (!worldTransform) continue;
            LyN::K3D::ObjectPlacement placement;
            placement.objectKey = child.objectKey;
            placement.transform = *worldTransform;
            if (world.sectors_ && (!world.sectors_->empty() || !child.sectoExceptions.empty()))
                placement.sectors = LyN::K3D::placeObject(*world.sectors_, child.volume, child.controlFlags,
                                                          child.sectoMask, child.sectoExceptions, *worldTransform)
                                        .sectors;
            out.push_back(std::move(placement));
        }
    }

    for (const LyN::K3D::ObjectPlacement& goneEntry : world.gone_) out.push_back(goneEntry);
    return out;
}

void ObjectsCheck::comparePlacements(const std::vector<LyN::K3D::ObjectPlacement>& got,
                                     const std::vector<LyN::K3D::ObjectPlacement>& expected) {
    tally().compared++;
    if (got.size() != expected.size())
        fail("placements", Gear::format("%zu placements where the original gives %zu", got.size(), expected.size()));
    for (size_t i = 0; i < got.size(); i++) {
        const LyN::K3D::ObjectPlacement& gotPlacement = got[i];
        const LyN::K3D::ObjectPlacement& expectedPlacement = expected[i];
        bool lensFlares = gotPlacement.lensFlares.size() == expectedPlacement.lensFlares.size();

        for (size_t k = 0; lensFlares && k < gotPlacement.lensFlares.size(); k++)
            lensFlares = gotPlacement.lensFlares[k].lnsKey == expectedPlacement.lensFlares[k].lnsKey &&
                         gotPlacement.lensFlares[k].registered == expectedPlacement.lensFlares[k].registered &&
                         std::memcmp(&gotPlacement.lensFlares[k].intensity, &expectedPlacement.lensFlares[k].intensity,
                                     sizeof(f32)) == 0;
        const bool same = gotPlacement.objectKey == expectedPlacement.objectKey &&
                          sameMatrix(gotPlacement.transform, expectedPlacement.transform) &&
                          sameSectors(gotPlacement.sectors, expectedPlacement.sectors) &&
                          gotPlacement.hiddenVisuals == expectedPlacement.hiddenVisuals &&
                          gotPlacement.viewports == expectedPlacement.viewports &&
                          gotPlacement.lightsVisible == expectedPlacement.lightsVisible &&
                          gotPlacement.lightMultipliers == expectedPlacement.lightMultipliers && lensFlares &&
                          gotPlacement.precompGroups == expectedPlacement.precompGroups;

        if (!same) fail("placements", Gear::format("placement %zu (object %08X) differs", i, gotPlacement.objectKey));
    }
}

}  // namespace LyN::World
