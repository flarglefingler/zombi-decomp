#pragma once

namespace Host::Tools {

// zd_physics <Data> --motion-mesh-check <file>: the triangle-mesh routines against the exe's own
// answers (tools/motion_mesh_golden.py). The file's meshes are invented and were built by the exe's
// loader under an x86 emulator; the engine builds the same ones. Checks, per line type:
//   S the sphere against a mesh (0x91CF20, MotionLibrary/Collision/overlap_mesh_sphere.h): the answer
//   T the tree's box query (0x886F40, MotionLibrary/Shapes/mesh_data.h query): the triangles in the exe's order
// plus, per mesh, the kept count.
int motionMeshCheck(const char* path);

}  // namespace Host::Tools
