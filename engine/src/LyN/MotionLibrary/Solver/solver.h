#pragma once

#include "Gear/Core/Types.h"

// An island's solve (0x90D7F0 -> 0x90CF70; docs/formats/motion_library.md 4): the bodies' world
// inverse inertia and velocities with gravity and damping (0x90D210), the contact rows from the
// island's records (0x90D4C0: a manifold of more than one point as a patch, 0x90B4C0 / 0x90AA60,
// else a normal and two friction rows per point, 0x90C6D0 / 0x90BD90; the second of each when
// body B moves too), the joints' rows (0x90D470, motion_library.md 5.2), the rows prepared once
// (effective masses, the normal impulses' warm start) and iterated (the description's velocity
// iterations: the joints' rows, then the normals, the patches and the 1D frictions, each type's
// two-body rows first), the normal impulses kept for the next step (0x90D170), the velocities
// written back (0x90D0E0), then the island's sleep test and integration (0x8FB7E0).
namespace LyN::MotionLibrary {

class Island;
struct WorldDesc;

void solveIsland(Island& island, f32 h, const WorldDesc& desc);

}  // namespace LyN::MotionLibrary
