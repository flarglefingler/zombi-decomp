#pragma once

namespace Host::Tools {

// zd_dump --check-occluders <file>: the occluder code (K3D/Occluder/) on the input of each line of
// tools/occluder_golden.txt (made by the exe's own routines under an emulator, tools/occluder_golden.py):
// the convex polygon (0xB72F10), the manager's matrices (0x4A5860), a sector entry's gather, prune,
// planes and groups (0x4A1E60, 0x4A52E0, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0x4A3960) and the sphere test
// against plane groups (0xB65A20), compared to the bit.
int occluderCheck(const char* path);

}  // namespace Host::Tools
