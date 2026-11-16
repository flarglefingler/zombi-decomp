// ZD_CHECK_OBJECT_LISTS=1: every per-frame sweep of the world's objects (World/Objects.cpp), compared with the
// original sweep it replaced, each time it runs. The original sweeps tested every modifier of every object by class
// (a dynamic_cast each); they are kept here as the reference. A sweep that visits other modifiers, or the same ones in
// another order, stops the run with the first difference. Off, nothing here runs.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <unordered_set>

#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "K3D/EffectModifier.h"
#include "K3D/GpuSprite/shape_sprite_gen_modifier.h"
#include "K3D/lensflare_modifier.h"
#include "K3D/light_modifier.h"
#include "K3D/Trail.h"
#include "K3D/Visual/visual_modifier.h"
#include "Math/matrix.h"
#include "Objects/Object.h"
#include "RenderParams/RenderParamsModifier.h"
#include "Skeleton/SkeletonModifier.h"
#include "Particles/ParticleModifier.h"
#include "World/Objects.h"
#include "World/ObjectsCheck.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::World {

namespace {

struct Tally {
    unsigned long compared = 0;
    ~Tally() {
        if (compared)
            std::fprintf(stderr, "ZD_CHECK_OBJECT_LISTS: %lu sweeps compared with the original sweeps, no difference\n",
                         compared);
    }
};

Tally& tally() {
    static Tally t;
    return t;
}

[[noreturn]] void fail(const char* sweep, const std::string& what) {
    std::fprintf(stderr, "ZD_CHECK_OBJECT_LISTS: %s differs from the original sweep: %s\n", sweep, what.c_str());
    std::fflush(stderr);
    std::abort();
}

bool sameSectors(const LyN::K3D::SectorList& a, const LyN::K3D::SectorList& b) {
    return a.count == b.count && std::equal(a.sector, a.sector + a.count, b.sector);
}

bool sameMatrix(const Gear::Mat4& a, const Gear::Mat4& b) { return std::memcmp(a.m, b.m, sizeof(a.m)) == 0; }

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

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::shownVisuals(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& o : w.objects_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers())
            if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()); v && v->itemShown())
                out.push_back(v);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredParticles(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& o : w.objects_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers())
            if (const auto* p = dynamic_cast<const LyN::Particles::Modifier*>(m.get()); p && p->registered())
                out.push_back(p);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredTrails(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& o : w.objects_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers())
            if (const auto* t = dynamic_cast<const LyN::K3D::TrailModifier*>(m.get()); t && t->registered())
                out.push_back(t);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredEffects(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& o : w.objects_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers())
            if (const auto* e = dynamic_cast<const LyN::K3D::EffectModifier*>(m.get()); e && e->registered())
                out.push_back(e);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::registeredLights(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& o : w.objects_) {
        const bool sceneLights = o->level && (o->control & LyN::Objects::kControlRenderInit);
        for (const auto& m : o->modifiers())
            if (const auto* l = dynamic_cast<const LyN::K3D::LightModifier*>(m.get());
                l && l->registered() && !(sceneLights && l->fileRendered()))
                out.push_back(l);
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::renderUpdates(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const auto& o : w.objects_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers()) {
            // (the sweep called every modifier's renderUpdate: these four classes are the ones that override it)
            if (dynamic_cast<const LyN::K3D::TrailModifier*>(m.get()) ||
                dynamic_cast<const LyN::K3D::ShapeSpriteGenModifier*>(m.get()) ||
                dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()) ||
                dynamic_cast<const LyN::Particles::Modifier*>(m.get()))
                out.push_back(m.get());
        }
    }

    return out;
}

std::vector<const LyN::Objects::Modifier*> ObjectsCheck::levelSkeletons(const Objects& w) {
    std::vector<const LyN::Objects::Modifier*> out;
    for (const LyN::Objects::GameObject* o : w.level_) {
        if (o->destroyed) continue;
        const LyN::Skeleton::Modifier* skeleton = nullptr;
        for (const auto& m : o->modifiers())
            if (const auto* s = dynamic_cast<const LyN::Skeleton::Modifier*>(m.get())) skeleton = s;
        if (!skeleton) continue;
        out.push_back(skeleton);
        for (const auto& m : o->modifiers())
            if (const auto* visual = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()))
                if (visual->sceneDrawn()) out.push_back(visual);
    }

    return out;
}

std::vector<LyN::Events::EventVideoFrame> ObjectsCheck::videoFrames(const Objects& w) {
    std::vector<LyN::Events::EventVideoFrame> frames;
    for (const auto& o : w.objects_) {
        if (o->destroyed) continue;
        for (const auto& m : o->modifiers()) {
            const auto* event = dynamic_cast<const LyN::Events::EventModifier*>(m.get());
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
std::vector<LyN::K3D::ObjectPlacement> ObjectsCheck::placements(const Objects& w) {
    std::vector<LyN::K3D::ObjectPlacement> out;
    std::unordered_map<u32, const LyN::Objects::GameObject*> live;

    for (const LyN::Objects::GameObject* o : w.level_) {
        if (o->destroyed) continue;
        live.emplace(o->key(), o);
        LyN::K3D::ObjectPlacement p;
        p.objectKey = o->key();
        p.transform = o->matrix;
        p.sectors = o->sectors;
        p.lightsVisible = (o->flags & LyN::Objects::GameObject::kFlagLights) != 0;
        for (const auto& m : o->modifiers())
            if (const auto* l = dynamic_cast<const LyN::K3D::LightModifier*>(m.get()))
                p.lightMultipliers.emplace_back(l->fileKey(), l->multiplier());
            else if (const auto* f = dynamic_cast<const LyN::K3D::LensFlareModifier*>(m.get()))
                p.lensFlares.push_back({f->fileKey(), f->registered(), f->intensity()});
            else if (const auto* r = dynamic_cast<const LyN::RenderParams::Modifier*>(m.get()))
                p.precompGroups = std::array<f32, 4>{r->settings().precompGroups[0], r->settings().precompGroups[1],
                                                     r->settings().precompGroups[2], r->settings().precompGroups[3]};
        for (const auto& m : o->modifiers())
            if (const auto* v = dynamic_cast<const LyN::K3D::VisualModifier*>(m.get()); v && v->sceneDrawn()) {
                if (!v->rendered() || !(o->flags & LyN::Objects::GameObject::kFlagVisuals) || v->drawnAsItem())
                    p.hiddenVisuals.push_back(v->fileKey());
                p.viewports.emplace_back(v->fileKey(), v->viewportVisibility());
            }
        out.push_back(std::move(p));
    }

    if (w.placed_) {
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
            else if (auto it = w.placedIndex_.find(child.fatherKey); it != w.placedIndex_.end())
                parent = followed((*w.placed_)[it->second]);
            visiting.erase(child.objectKey);
            return cache[child.objectKey] =
                       parent ? std::optional<Gear::Mat4>(LyN::Math::mul(child.hierarchyLocal, *parent)) : std::nullopt;
        };
        for (size_t index : w.placedChildren_) {
            const auto& child = (*w.placed_)[index];
            if (live.count(child.objectKey) || !child.renderedAtLoad) continue;
            const auto world = followed(child);
            if (!world) continue;
            LyN::K3D::ObjectPlacement p;
            p.objectKey = child.objectKey;
            p.transform = *world;
            if (w.sectors_ && (!w.sectors_->empty() || !child.sectoExceptions.empty()))
                p.sectors = LyN::K3D::placeObject(*w.sectors_, child.volume, child.controlFlags, child.sectoMask,
                                                  child.sectoExceptions, *world)
                                .sectors;
            out.push_back(std::move(p));
        }
    }

    for (const LyN::K3D::ObjectPlacement& g : w.gone_) out.push_back(g);
    return out;
}

void ObjectsCheck::comparePlacements(const std::vector<LyN::K3D::ObjectPlacement>& got,
                                     const std::vector<LyN::K3D::ObjectPlacement>& expected) {
    tally().compared++;
    if (got.size() != expected.size())
        fail("placements", Gear::format("%zu placements where the original gives %zu", got.size(), expected.size()));
    for (size_t i = 0; i < got.size(); i++) {
        const LyN::K3D::ObjectPlacement& a = got[i];
        const LyN::K3D::ObjectPlacement& b = expected[i];
        bool lensFlares = a.lensFlares.size() == b.lensFlares.size();

        for (size_t k = 0; lensFlares && k < a.lensFlares.size(); k++)
            lensFlares = a.lensFlares[k].lnsKey == b.lensFlares[k].lnsKey &&
                         a.lensFlares[k].registered == b.lensFlares[k].registered &&
                         std::memcmp(&a.lensFlares[k].intensity, &b.lensFlares[k].intensity, sizeof(f32)) == 0;
        const bool same = a.objectKey == b.objectKey && sameMatrix(a.transform, b.transform) &&
                          sameSectors(a.sectors, b.sectors) && a.hiddenVisuals == b.hiddenVisuals &&
                          a.viewports == b.viewports && a.lightsVisible == b.lightsVisible &&
                          a.lightMultipliers == b.lightMultipliers && lensFlares && a.precompGroups == b.precompGroups;

        if (!same) fail("placements", Gear::format("placement %zu (object %08X) differs", i, a.objectKey));
    }
}

}  // namespace LyN::World
