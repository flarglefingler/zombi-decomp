#pragma once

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

}  // namespace Host::Tools
