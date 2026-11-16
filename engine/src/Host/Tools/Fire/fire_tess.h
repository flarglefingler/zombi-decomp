#pragma once

namespace Host::Tools {

// zd_fire --tess-check <file>: FIRe's tessellator against the exe's (docs/formats/fire.md 8.7). The
// file (tools/fire_tess_golden.txt, made by tools/fire_tess_golden.py) holds cases run through
// ZOMBI.exe's own code under an x86 emulator, outside the repository, on invented shapes: fills as
// paths with a scale (0xB3CDB0: the triangles per fill, as a hash of their float bits), strokes as
// paths with a matrix and a width (0xB521E0: the outline's edges), and the scale's routines
// (0xB53950, 0xB53A50, 0xB539F0, 0xB539B0, 0xB3C8E0). The engine's code is run on the same input and
// every result must match to the bit. Also prints which branches of the tessellator the cases
// reach, and fails if a branch that the shipped movies reach isn't among them. Returns 1 on any
// difference.
int fireTessCheck(const char* file);

}  // namespace Host::Tools
