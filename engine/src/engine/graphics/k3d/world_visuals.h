#pragma once

#include <vector>

#include "big/archive.h"

namespace k3d {

// The visual instances (.vii keys) of every object the worlds list and of the objects their gamecode
// instances' values name (a manager's .reflx lists the objects it spawns from), in order, each once: the
// zombies' heads and accessories are not in the scene, and their visuals are made the first
// time one shows (a frame of 17 to 28 ms each: docs/performance_report.md, F13). The renderer prepares
// these while the level loads (Scene::kitVisuals).
std::vector<u32> worldVisuals(const big::Library& library, const std::vector<u32>& worldKeys);

// The visuals of a level state's zombie kit (wor::zombieKitWorlds), by worldVisuals: the heads and the
// accessories. Not the outfits' body parts, which the puppets' tables (.tbl, .grp) name: prepared too
// they are 400 more visuals, +400 MiB and +4 billion instructions at the load, for zombies that may not
// come; and not the player's own puppet, which the gamecode picks from the profile.
std::vector<u32> stateVisuals(const big::Library& library, u32 state);

}  // namespace k3d
