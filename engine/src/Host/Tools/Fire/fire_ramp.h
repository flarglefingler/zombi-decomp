#pragma once

namespace Host::Tools {

// zd_fire --ramp-check <file>: FIRe's gradient ramp against the exe's (docs/formats/fire.md 8.9).
// The file (tools/fire_ramp_golden.txt, made by tools/fire_ramp_golden.py) holds gradients on invented
// stops run through ZOMBI.exe's own code under an x86 emulator, outside the repository: the texture's
// size (0xAB52A0) and every texel (0xAB51D0 -> 0xB48650), as a hash of the dwords. The engine's code
// is run on the same stops and every result must match. Returns 1 on any difference.
int fireRampCheck(const char* file);

// zd_fire --ramp <mode> <ratios hex> <RRGGBBAA ...>: one gradient's size and texels, printed
int fireRampPrint(int argc, char** argv);

}  // namespace Host::Tools
