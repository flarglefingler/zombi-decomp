#pragma once

#include "BigFile/Archive.h"

// GeometryChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   edge_weights_check.h          (no class of its own)
//   occluder_check.h              (no class of its own)
//   render_sort_check.h           (no class of its own)
//   view_pointer_check.h          (no class of its own)
//   particle_follow_check.h       (no class of its own)
//   particle_volume_check.h       (no class of its own)

namespace Host::Tools {

// zd_dump --check-edge-weights: the per-joint weights of the two take-in animations that carry them
// (docs/formats/census.md 3), through the animation job (0xC34750, 0xC35410, 0xC2E3A0)
int edgeWeightsCheck(const LyN::BigFile::Library& lib);

// zd_dump --check-occluders <file>: the occluder code (K3D/Occluder/) on the input of each line of
// tools/occluder_golden.txt (made by the exe's own routines under an emulator, tools/occluder_golden.py):
// the convex polygon (0xB72F10), the manager's matrices (0x4A5860), a sector entry's gather, prune,
// planes and groups (0x4A1E60, 0x4A52E0, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0x4A3960) and the sphere test
// against plane groups (0xB65A20), compared to the bit.
int occluderCheck(const char* path);

// zd_dump --check-render-sort <file>: the view's list sort (K3D/WorldVisuals.h, 0x4A6BA0) on the keys of
// each line of tools/render_sort_golden.txt (made by the exe's own routines under an emulator,
// tools/render_sort_golden.py), compared with the order the exe left them in.
int renderSortCheck(const char* path);

// zd_dump --check-view-pointer: in letterboxed and pillarboxed windows, a cursor on a row (or column) of
// the game's viewport (k3d::displayViewport, 0x48D2D0) reads as that row's fraction through the IO's
// pointer (io::pointerInWindow, 0x45EB30), which is what the menus' hit tests and the STR cursor take,
// to within the pixel their two roundings can differ by (docs/formats/postprocess.md, The game's viewport)
int viewPointerCheck();

}  // namespace Host::Tools

namespace Host::Tools {
int particleFollowCheck();
}

namespace Host::Tools {

// zd_dump --check-particle-volume <file>: the particle systems' volume code (Particles/ParticleVolume.h) on the input of each
// line of tools/particle_volume_golden.txt (made by the exe's own routines under an emulator,
// tools/particle_volume_golden.py): the item's box from its emitters (0x538730) and the volume object's centre and
// half-size from it (0xB6FCC0 -> 0xB6FBC0), compared to the bit.
int particleVolumeCheck(const char* path);

}  // namespace Host::Tools
