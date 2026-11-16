#pragma once

namespace Host::Tools {

// zd_fire --number-check <file>: FIRe's number arithmetic and conversions against the exe's
// (docs/formats/fire.md 8.11). The file (tools/fire_number_golden.txt, made by
// tools/fire_number_golden.py) holds results of ZOMBI.exe's own code under an x86 emulator at the
// x87's three precisions: the formatter (0xAF2E10), the decimal parser (0xAF3340), the power-of-ten
// scaler (0xAFBE50), __ftol2_sse (0xAA23A0) and one add, subtract, multiply and divide each. The
// engine's x87 arithmetic and conversions are run on the same inputs and every result must match.
// Returns 1 on any difference.
int fireNumberCheck(const char* file);

}  // namespace Host::Tools
