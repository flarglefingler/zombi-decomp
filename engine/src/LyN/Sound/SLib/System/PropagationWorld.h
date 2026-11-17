#pragma once

#include <memory>
#include <vector>

#include "K3D/Scene.h"
#include "Motion/PhysicsWorld.h"
#include "Physics/Queries.h"
#include "Navigation/Implementation.h"
#include "Navigation/EditorImplementation.h"

// The physics and navigation worlds the propagation probes cast their rays and ask their paths in, built from a level's
// geometry for the sound-only tools (the viewer without gamecode, zd_sound).
//   PropagationWorld  registers a MOTION physics world with its queries (the rays, LyN::Physics::Queries) and a Pilot
//                     navigation world (the paths, LyN::Navigation::Implementation), and loads into them the level's
//                     motion bodies and navigation modifiers; the destructor puts the previous physics world back.
// Was: PropagationWorld.h (propagation_world.h).
// Docs: docs/formats/sound.md (Field cutoff and propagation), docs/formats/motion_library.md 9.

namespace LyN::BigFile {
class Library;
}
namespace LyN::Motion {
class Modifier;
}
namespace LyN::NavigationModifier {
class Modifier;
}

// The same MOTION and Pilot world interfaces PlayerSession registers, for the sound-only
// viewer and zd_sound. A playing viewer instead uses PlayerSession's live world: its doors
// move their MOTION bodies as the gamecode opens them.
namespace LyN::Sound {
class PropagationWorld {
public:
    PropagationWorld(const LyN::BigFile::Library& library, const LyN::K3D::Scene& scene,
                     const std::vector<u32>& worlds);
    ~PropagationWorld();
    physics::Interface& physics() { return queries_; }
    navigation::Interface& navigation() { return navigation_; }

private:
    LyN::Motion::Physics physics_;
    LyN::Physics::Queries queries_;
    LyN::Navigation::Implementation navigation_;
    LyN::Navigation::EditorImplementation editor_{navigation_};
    LyN::Motion::Physics* previous_ = nullptr;
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> bodies_;
    std::vector<std::unique_ptr<LyN::NavigationModifier::Modifier>> nav_;
};
}  // namespace LyN::Sound
