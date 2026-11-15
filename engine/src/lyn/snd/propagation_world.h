#pragma once

#include <memory>
#include <vector>

#include "k3d/scene.h"
#include "motion/physics.h"
#include "physics/queries.h"
#include "navigation/implementation.h"
#include "navigation/editor_implementation.h"

namespace big { class Library; }
namespace motion { class Modifier; }
namespace nav { class Modifier; }

// The same MOTION and Pilot world interfaces PlayerSession registers, for the sound-only
// viewer and zd_sound. A playing viewer instead uses PlayerSession's live world: its doors
// move their MOTION bodies as the gamecode opens them.
namespace snd {
class PropagationWorld {
public:
    PropagationWorld(const big::Library& library, const k3d::Scene& scene,
                     const std::vector<u32>& worlds);
    ~PropagationWorld();
    physics::Interface& physics() { return queries_; }
    navigation::Interface& navigation() { return navigation_; }

private:
    motion::Physics physics_;
    physics::Queries queries_;
    navigation::Implementation navigation_;
    navigation::EditorImplementation editor_{navigation_};
    motion::Physics* previous_ = nullptr;
    std::vector<std::unique_ptr<motion::Modifier>> bodies_;
    std::vector<std::unique_ptr<nav::Modifier>> nav_;
};
}  // namespace snd
