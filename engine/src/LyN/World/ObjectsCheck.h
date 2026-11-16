#pragma once

#include <vector>

#include "Events/EventModifier.h"
#include "K3D/Scene.h"

namespace LyN::Objects {
class Modifier;
}

namespace LyN::World {

class Objects;

// ZD_CHECK_OBJECT_LISTS=1 (World/ObjectsCheck.cpp): the original per-frame sweeps of the world's objects, each a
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
