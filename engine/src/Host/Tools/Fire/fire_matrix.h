#pragma once

namespace Host::Tools {

// zd_fire --matrix-check <file>: FIRe's 16.16 matrices against the exe's (docs/formats/fire.md 8.13).
// The file (tools/fire_matrix_golden.txt, made by tools/fire_matrix_golden.py) holds results of
// ZOMBI.exe's own code under an x86 emulator: the concatenation (0xB02EA0), the inverse (0xB03510),
// the point and vector transforms (0xB03BC0, 0xB032E0), the stage's matrix (0xADF8F0) and the script
// side's scale and rotation (0xAEA030, 0xAED0A0). The
// engine's fire::Matrix and fire::computeStageMatrix are run on the same inputs and every word must
// match. Returns 1 on any difference.
int fireMatrixCheck(const char* file);

}  // namespace Host::Tools
