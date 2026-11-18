#pragma once

// FireChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   fire_matrix.h                 (no class of its own)
//   fire_number.h                 (no class of its own)
//   fire_ramp.h                   (no class of its own)
//   fire_tess.h                   (no class of its own)

namespace Host::Tools {

// zd_fire --matrix-check <file>: FIRe's 16.16 matrices against the exe's (docs/formats/fire.md 8.13).
// The file (tools/fire_matrix_golden.txt, made by tools/fire_matrix_golden.py) holds results of
// ZOMBI.exe's own code under an x86 emulator: the concatenation (0xB02EA0), the inverse (0xB03510),
// the point and vector transforms (0xB03BC0, 0xB032E0), the stage's matrix (0xADF8F0) and the script
// side's scale and rotation (0xAEA030, 0xAED0A0). The
// engine's fire::Matrix and fire::computeStageMatrix are run on the same inputs and every word must
// match. Returns 1 on any difference.
int fireMatrixCheck(const char* file);

// zd_fire --number-check <file>: FIRe's number arithmetic and conversions against the exe's
// (docs/formats/fire.md 8.11). The file (tools/fire_number_golden.txt, made by
// tools/fire_number_golden.py) holds results of ZOMBI.exe's own code under an x86 emulator at the
// x87's three precisions: the formatter (0xAF2E10), the decimal parser (0xAF3340), the power-of-ten
// scaler (0xAFBE50), __ftol2_sse (0xAA23A0) and one add, subtract, multiply and divide each. The
// engine's x87 arithmetic and conversions are run on the same inputs and every result must match.
// Returns 1 on any difference.
int fireNumberCheck(const char* file);

// zd_fire --ramp-check <file>: FIRe's gradient ramp against the exe's (docs/formats/fire.md 8.9).
// The file (tools/fire_ramp_golden.txt, made by tools/fire_ramp_golden.py) holds gradients on invented
// stops run through ZOMBI.exe's own code under an x86 emulator, outside the repository: the texture's
// size (0xAB52A0) and every texel (0xAB51D0 -> 0xB48650), as a hash of the dwords. The engine's code
// is run on the same stops and every result must match. Returns 1 on any difference.
int fireRampCheck(const char* file);

// zd_fire --ramp <mode> <ratios hex> <RRGGBBAA ...>: one gradient's size and texels, printed
int fireRampPrint(int argc, char** argv);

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
