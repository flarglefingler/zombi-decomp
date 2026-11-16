#pragma once

#include <vector>

#include "BigFile/Archive.h"

namespace LyN::K3D {

// The visual instances (.vii keys) of every object the worlds list and of the objects their gamecode
// instances' values name (a manager's .reflx lists the objects it spawns from), in order, each once: the
// zombies' heads and accessories are not in the scene, and their visuals are made the first
// time one shows (a frame of 17 to 28 ms each: docs/performance_report.md, F13). The renderer prepares
// these while the level loads (Scene::kitVisuals).
std::vector<u32> worldVisuals(const LyN::BigFile::Library& library, const std::vector<u32>& worldKeys,
                              bool withOutfits = false);

// The visuals of a level state's zombie kit (wor::zombieKitWorlds), by worldVisuals: the heads and the
// accessories. Not the outfits' body parts, which the puppets' tables (.tbl, .grp) name, unless
// ZD_PREWARM_OUTFITS is set (off by default, an experiment and a switch to try): prepared too, the Front Gates
// kit's parts are 117 more visuals and 242 more materials, +410 MiB at the first frame and +3.8 billion
// instructions at the load, and the first-use stalls of the horde's first 600 frames fall from 46 (496 ms) to 16
// (144 ms). Which of them a state's zombies will wear is the gamecode's choice (its family table, the weights and
// the random table), so the kit's list is the best the data says without it. Not the player's own puppet either,
// which the gamecode picks from the profile (docs/performance_report.md, section 15.2).
std::vector<u32> stateVisuals(const LyN::BigFile::Library& library, u32 state);

}  // namespace LyN::K3D
