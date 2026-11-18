#pragma once

// RayChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   geo_ray_check.h               (no class of its own)
//   reaper_check.h                (no class of its own)

namespace Host::Tools {

// zd_physics <Data> --geo-ray-check <file>: K3D_geometric's ray cast against the exe's. Each case of the file
// (tools/geo_ray_golden.py) is one cast of ZOMBI.exe's own K3D_geometric::b_RayCast (0x512940, under an x86
// emulator, outside the repository) on an invented mesh with its bounding volume and octree, a transform, a ray
// and a cached triangle; the engine's k3d::GeometricRay is run on the same input and the hit, its position,
// normal, distance, element and triangle and the cache must match to the bit. Returns 1 on any difference.
int geoRayCheck(const char* file);

// zd_physics --reaper-check <file>: the mesh reaper (CollisionObject/Reaper.h) and the collision mesh's edge adjacency
// against the exe's own (tools/reaper_golden.py).
int reaperCheck(const char* file);

}  // namespace Host::Tools
