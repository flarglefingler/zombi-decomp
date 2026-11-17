#pragma once

#include <memory>
#include <utility>
#include <vector>

#include "Gear/Types.h"
#include "Events/EventModifier.h"
#include "K3D/Scene.h"

// ObjectLists (header): the world's per-kind lists of its objects' modifiers, and the check that compares them with
// the original sweeps.
//   ModifierKind   the bits a modifier's kinds are made of (what the sweeps ask for), worked out once per modifier.
//   ObjectLists    the lists themselves (visuals, particles, trails, effects, video events, lights, render updates,
//                  and the level objects' lights, flares, visuals and skeletons), rebuilt when something came or went.
//   ObjectsCheck   ZD_CHECK_OBJECT_LISTS=1: the original dynamic_cast sweeps, kept as the reference (the check is a
//                  friend of Objects, which calls it only when enabled()).
// Was: object_lists.h / object_lists.cpp (ObjectLists), objects_check.h / objects_check.cpp (ObjectsCheck).
// Docs: docs/performance_report.md (the per-frame sweeps).

// Own forward declaration first, then the foreign ones, then the code block.
namespace LyN::World {
class Objects;
}  // namespace LyN::World
namespace LyN::Objects {
class GameObject;
class Modifier;
}  // namespace LyN::Objects
namespace LyN::K3D {
class EffectModifier;
class LensFlareModifier;
class LightModifier;
class TrailModifier;
class VisualModifier;
}  // namespace LyN::K3D
namespace LyN::Events {
class EventModifier;
}  // namespace LyN::Events
namespace LyN::RenderParams {
class Modifier;
}  // namespace LyN::RenderParams
namespace LyN::Skeleton {
class Modifier;
}  // namespace LyN::Skeleton
namespace LyN::Particles {
class Modifier;
}  // namespace LyN::Particles

namespace LyN::World {

// The kinds a modifier is filed under: the classes the per-frame sweeps of the world's objects ask for (each was a
// dynamic_cast per modifier per sweep). A modifier's kinds are its class's, so they are worked out once (kindsOf).
namespace ModifierKind {
constexpr u32 kVisual = 1u << 0;        // k3d::VisualModifier
constexpr u32 kParticles = 1u << 1;     // vfx::Modifier
constexpr u32 kTrail = 1u << 2;         // k3d::TrailModifier
constexpr u32 kEffect = 1u << 3;        // k3d::EffectModifier
constexpr u32 kEvent = 1u << 4;         // eve::EventModifier
constexpr u32 kLight = 1u << 5;         // k3d::LightModifier
constexpr u32 kLensFlare = 1u << 6;     // k3d::LensFlareModifier
constexpr u32 kRenderParams = 1u << 7;  // rdp::Modifier
constexpr u32 kSkeleton = 1u << 8;      // skl::Modifier
constexpr u32 kRenderUpdate = 1u << 9;  // overrides obj::Modifier::renderUpdate: visual, particles, trail, sprites
constexpr u32 kKnown = 1u << 31;  // the other bits are worked out
}  // namespace ModifierKind

// The world's per-kind lists of its objects' modifiers (the exe keeps its K3D items in lists too, 0x538420; the
// sweeps this replaces tested every modifier of every object by class, every frame). Each list holds all of the
// kind's modifiers, destroyed objects' included, in the order the sweep over the world's objects gave: the objects in
// the world's order (Objects::all), and each one's modifiers in its list's order. A sweep still tests the live state
// its predicate asked for (registered(), itemShown(), the object's destroyed flag) as it reaches each entry, so
// what it visits, and in which order, is what the dynamic_cast sweep gave.
//
// The lists are rebuilt when something came or went (invalidate: an object entered or left the world, a modifier was
// inserted or removed), at the next sweep; a frame in which nothing changed rebuilds nothing. ZD_CHECK_OBJECT_LISTS=1
// compares every sweep with the original one each frame (World/ObjectLists.cpp).
class ObjectLists {
public:
    template <class T>
    struct Entry {
        LyN::Objects::GameObject* object;
        T* modifier;
    };

    // A modifier with a render update (renderUpdate), with its trail view when it is one
    struct RenderUpdateEntry {
        LyN::Objects::GameObject* object;
        LyN::Objects::Modifier* modifier;
        LyN::K3D::TrailModifier* trail;
    };

    // A level object's modifiers by kind, as placements() reads them: [begin, end) into the flat lists
    struct LevelEntry {
        LyN::Objects::GameObject* object;
        LyN::RenderParams::Modifier* renderParams;  // its last render-parameter modifier, null for none
        LyN::Skeleton::Modifier* skeleton;          // its last skeleton, null for none
        u32 lights[2];                              // [begin, end) into levelLights()
        u32 flares[2];                              // [begin, end) into levelFlares()
        u32 visuals[2];                             // [begin, end) into levelVisuals()
    };

    // The kinds of one modifier (ModifierKind): from its class the first time, then the stored answer
    static u32 kindsOf(const LyN::Objects::Modifier& modifier);

    void invalidate() { valid_ = false; }
    bool valid() const { return valid_; }

    // Brings the lists up to date (a no-op while nothing changed): `objects` the world's, in order, `level` the
    // level objects loadLevel and levelObject took in
    void update(const std::vector<std::unique_ptr<LyN::Objects::GameObject>>& objects,
                const std::vector<LyN::Objects::GameObject*>& level);

    const std::vector<Entry<LyN::K3D::VisualModifier>>& visuals() const { return visuals_; }
    const std::vector<Entry<LyN::Particles::Modifier>>& particles() const { return particles_; }
    const std::vector<Entry<LyN::K3D::TrailModifier>>& trails() const { return trails_; }
    const std::vector<Entry<LyN::K3D::EffectModifier>>& effects() const { return effects_; }

    // The event modifiers whose list has video tracks (the others give no frames)
    const std::vector<Entry<LyN::Events::EventModifier>>& videoEvents() const { return videoEvents_; }
    const std::vector<Entry<LyN::K3D::LightModifier>>& lights() const { return lights_; }
    const std::vector<RenderUpdateEntry>& renderUpdates() const { return renderUpdates_; }

    const std::vector<LevelEntry>& level() const { return level_; }
    const std::vector<LyN::K3D::LightModifier*>& levelLights() const { return levelLights_; }
    const std::vector<LyN::K3D::LensFlareModifier*>& levelFlares() const { return levelFlares_; }
    const std::vector<LyN::K3D::VisualModifier*>& levelVisuals() const { return levelVisuals_; }

    // The level objects with a skeleton: their indices into level(), in level order
    const std::vector<u32>& levelSkeletons() const { return levelSkeletons_; }

    // The first level object of that key that isn't destroyed (placements() finds a hierarchy's father by it); null for
    // none
    const LyN::Objects::GameObject* levelObjectByKey(u32 key) const;

private:
    bool valid_ = false;
    std::vector<Entry<LyN::K3D::VisualModifier>> visuals_;
    std::vector<Entry<LyN::Particles::Modifier>> particles_;
    std::vector<Entry<LyN::K3D::TrailModifier>> trails_;
    std::vector<Entry<LyN::K3D::EffectModifier>> effects_;
    std::vector<Entry<LyN::Events::EventModifier>> videoEvents_;
    std::vector<Entry<LyN::K3D::LightModifier>> lights_;
    std::vector<RenderUpdateEntry> renderUpdates_;
    std::vector<LevelEntry> level_;
    std::vector<LyN::K3D::LightModifier*> levelLights_;
    std::vector<LyN::K3D::LensFlareModifier*> levelFlares_;
    std::vector<LyN::K3D::VisualModifier*> levelVisuals_;
    std::vector<u32> levelSkeletons_;
    std::vector<std::pair<u32, const LyN::Objects::GameObject*>> levelKeys_;  // (key, object), by key, then level order
};

// ZD_CHECK_OBJECT_LISTS=1 (World/ObjectLists.cpp): the original per-frame sweeps of the world's objects, each a
// dynamic_cast per modifier, kept as the reference the per-kind lists (World/ObjectLists.h) are compared with, every
// time a sweep runs. A friend of Objects, which calls it only when enabled().
class ObjectsCheck {
public:
    static bool enabled();

    // `got`: the modifiers a sweep visited and kept, in order; `expected`: what the original sweep visits
    static void compare(const char* sweep, const std::vector<const LyN::Objects::Modifier*>& got,
                        const std::vector<const LyN::Objects::Modifier*>& expected);
    static std::vector<const LyN::Objects::Modifier*> shownVisuals(const Objects& world);
    static std::vector<const LyN::Objects::Modifier*> registeredParticles(const Objects& world);
    static std::vector<const LyN::Objects::Modifier*> registeredTrails(const Objects& world);
    static std::vector<const LyN::Objects::Modifier*> registeredEffects(const Objects& world);
    static std::vector<const LyN::Objects::Modifier*> registeredLights(const Objects& world);
    static std::vector<const LyN::Objects::Modifier*> renderUpdates(const Objects& world);

    // The level objects with a skeleton: the skeleton, then the scene-drawn visuals
    static std::vector<const LyN::Objects::Modifier*> levelSkeletons(const Objects& world);
    static std::vector<LyN::Events::EventVideoFrame> videoFrames(const Objects& world);
    static void compareVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& got,
                                   const std::vector<LyN::Events::EventVideoFrame>& expected);
    static std::vector<LyN::K3D::ObjectPlacement> placements(const Objects& world);
    static void comparePlacements(const std::vector<LyN::K3D::ObjectPlacement>& got,
                                  const std::vector<LyN::K3D::ObjectPlacement>& expected);
};

}  // namespace LyN::World
