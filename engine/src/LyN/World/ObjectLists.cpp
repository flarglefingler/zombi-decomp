#include "World/ObjectLists.h"

#include <algorithm>

#include "Events/EventModifier.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/shape_sprite_gen_modifier.h"
#include "K3D/lensflare_modifier.h"
#include "K3D/light_modifier.h"
#include "K3D/Trail.h"
#include "K3D/Visual/visual_modifier.h"
#include "Objects/GameObject.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Particles/ParticleModifier.h"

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
        for (const auto& m : object->modifiers()) {
            const u32 kinds = kindsOf(*m);
            LyN::Objects::Modifier* modifier = m.get();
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
        LevelEntry entry{object, nullptr, nullptr, {}, {}, {}};
        entry.lights[0] = u32(levelLights_.size());
        entry.flares[0] = u32(levelFlares_.size());
        entry.visuals[0] = u32(levelVisuals_.size());
        for (const auto& m : object->modifiers()) {
            const u32 kinds = kindsOf(*m);
            LyN::Objects::Modifier* modifier = m.get();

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
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    valid_ = true;
}

const LyN::Objects::GameObject* ObjectLists::levelObjectByKey(u32 key) const {
    auto it = std::lower_bound(levelKeys_.begin(), levelKeys_.end(), key,
                               [](const auto& entry, u32 k) { return entry.first < k; });
    for (; it != levelKeys_.end() && it->first == key; ++it)
        if (!it->second->destroyed) return it->second;

    return nullptr;
}

}  // namespace LyN::World
