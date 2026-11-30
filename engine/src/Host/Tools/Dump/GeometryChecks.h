#pragma once

#include "BigFile/Archive.h"

// GeometryChecks (header): the zd_dump checks of geometry the engine computes, each compared with what the exe
// (or the data) gives for the same input. One takes the archive library, three a golden file, two nothing:
//   edgeWeightsCheck     --check-edge-weights (per-joint animation weights)
//   occluderCheck        --check-occluders (the occluder code)
//   renderSortCheck      --check-render-sort (the view's draw-list sort)
//   sectorItemsCheck     --check-sector-items (a sector's item array)
//   shadowPoolCheck      --check-shadow-pool (the spot shadow maps' pool)
//   viewPointerCheck     --check-view-pointer (the viewport against the IO pointer)
//   viewRectCheck        --check-view-rect (a view's rectangle and clip-space place, 0x48CDA0 / 0x48C9F0)
//   particleFollowCheck  --check-particle-follow (a moved emitter carries its particles)
//   particleSpawnCheck   --check-particle-spawn (the spawn's flags, speed types and angles)
//   particleVolumeCheck  --check-particle-volume (a particle item's box and volume object)
// Specified by docs/formats/census.md 3 and docs/formats/postprocess.md (The game's viewport).
// Was: edge_weights_check.h, occluder_check.h, render_sort_check.h, view_pointer_check.h, particle_follow_check.h,
// particle_volume_check.h.

namespace Host::Tools {

// zd_dump --check-edge-weights: the per-joint weights of the two take-in animations that carry them
// (docs/formats/census.md 3), through the animation job (0xC34750, 0xC35410, 0xC2E3A0)
int edgeWeightsCheck(const LyN::BigFile::Library& library);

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

// zd_dump --check-sector-items <file>: a sector's item array (K3D/SectorItems.h: the add 0x4A1CC0, the removal
// 0x4A2100, the repositioning 0x4A25C0) on the operations of each line of tools/sector_items_golden.txt (made by
// the exe's own routines under an emulator, tools/sector_items_golden.py), compared with the order the exe left the
// items in.
int sectorItemsCheck(const char* path);

// zd_dump --check-shadow-pool <file>: the spot shadow maps' pool (K3D/ShadowMapPool.h: 0x4A0500, 0x4A0680, 0x49CC90,
// 0x49D5C0) on the operations of each line of tools/shadow_pool_golden.txt (made by the exe's own routines under an
// emulator, tools/shadow_pool_golden.py), compared with the map the exe gave each light.
int shadowPoolCheck(const char* path);

// zd_dump --check-view-pointer: in letterboxed and pillarboxed windows, a cursor on a row (or column) of
// the game's viewport (k3d::displayViewport, 0x48D2D0) reads as that row's fraction through the IO's
// pointer (io::pointerInWindow, 0x45EB30), which is what the menus' hit tests and the STR cursor take,
// to within the pixel their two roundings can differ by (docs/formats/postprocess.md, The game's viewport)
int viewPointerCheck();
int viewRectCheck();

// zd_dump --check-particle-follow: a particle emitter that is moved and turned carries its live particles
// by its translation only when the definition's follow flag (0x1000) is set, and without turning their velocity
// (0x4E6FD0); compared with an otherwise identical stationary emitter.
int particleFollowCheck();

// zd_dump --check-particle-spawn: what one spawn does with the .pam fields the engine models one at a time: PARFlags
// 0x40000 (the item's movement as position and velocity), speed type 0xF (towards the nearest view's eye), a mesh
// particle's start angles with the emitter's Euler angles, orientation 0x10's random axes and PARFlags 0x8000 /
// 0x20000 (the angular speed's sign by the view, the UV mirrored), on emitters made for the check.
int particleSpawnCheck();

// zd_dump --check-particle-volume <file>: the particle systems' volume code (Particles/ParticleVolume.h) on the input of each
// line of tools/particle_volume_golden.txt (made by the exe's own routines under an emulator,
// tools/particle_volume_golden.py): the item's box from its emitters (0x538730) and the volume object's centre and
// half-size from it (0xB6FCC0 -> 0xB6FBC0), compared to the bit.
int particleVolumeCheck(const char* path);

}  // namespace Host::Tools
