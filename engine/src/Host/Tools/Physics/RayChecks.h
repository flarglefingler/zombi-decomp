#pragma once

// RayChecks (header): the two golden checks of zd_physics that run the engine's ray cast and mesh reaper against the
// exe's own answers (written by tools/geo_ray_golden.py and tools/reaper_golden.py; the exe's code runs under an x86
// emulator, outside the repository). Each part keeps its own comments, addresses and markers.
// Was: geo_ray_check.h, reaper_check.h.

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
