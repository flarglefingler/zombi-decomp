#pragma once

// MotionPairChecks (header): the golden checks of zd_physics for the MOTION library's pair routines, triangle-box
// overlap, triangle meshes and ignored pairs, each compared with the exe's own answers (the goldens come from
// tools/motion_pairs_golden.py, tools/motion_tribox_golden.py and tools/motion_mesh_golden.py; the exe's code runs
// under an x86 emulator, outside the repository). Each part keeps its own comments, addresses and markers.
// Was: motion_pairs.h, motion_tribox.h, motion_mesh.h, motion_ignore.h.

namespace Host::Tools {

// zd_physics <Data> --motion-pairs-check <file>: the narrowphase's pair routines against the exe's.
// Each line of the file is one case run through ZOMBI.exe's own code (under an x86 emulator, outside
// the repository) on synthetic shapes and frames: the routine's name (ss sphere–sphere 0x925C90, sc
// sphere–capsule 0x926680, cc capsule–capsule 0x92D100), the shapes' parameters, the two frames
// (rows X, Y, Z, T), and the contacts the exe wrote (hex float bits). The engine's routine is run on
// the same input and every contact must match to the bit. Returns 1 on any difference.
int motionPairsCheck(const char* file);

// zd_physics <Data> --motion-pairs-settle: a round shape dropped onto another in a library world, to
// rest (sphere on sphere, sphere on capsule and the reverse, capsule across and along a capsule):
// the rest height is the two reaches added, within 3 cm. A pair without contacts falls through.
int motionPairsSettle();

// zd_physics <Data> --motion-tribox-check <file>: the library's triangle-against-box overlap test
// (0x8CD280, MotionLibrary/Collision/Overlaps.h) against the exe's own answers
// (tools/motion_tribox_golden.py).
int motionTriboxCheck(const char* path);

// zd_physics <Data> --motion-mesh-check <file>: the triangle-mesh routines against the exe's own
// answers (tools/motion_mesh_golden.py). The file's meshes are invented and were built by the exe's
// loader under an x86 emulator; the engine builds the same ones. Checks, per line type:
//   S the sphere against a mesh (0x91CF20, MotionLibrary/Collision/Overlaps.h): the answer
//   T the tree's box query (0x886F40, MotionLibrary/Shapes/ShapeMesh.h query): the triangles in the exe's order
// plus, per mesh, the kept count.
int motionMeshCheck(const char* path);

// zd_physics --motion-ignore-check: the pairs a body ignores while it overlaps (0x726080: a body
// with the .mtn flag 0x800 that leaves keyframed or switches its collision detection on, the
// bodies its box meets kept apart from it; the post-frame's step 12, 0x72A600, letting them go once
// their boxes part) in a MOTION world of the manager's classes.
int motionIgnoreCheck();

}  // namespace Host::Tools
