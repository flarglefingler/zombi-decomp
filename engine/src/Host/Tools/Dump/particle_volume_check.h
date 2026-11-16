#pragma once

namespace Host::Tools {

// zd_dump --check-particle-volume <file>: the particle systems' volume code (Particles/ParticleVolume.h) on the input of each
// line of tools/particle_volume_golden.txt (made by the exe's own routines under an emulator,
// tools/particle_volume_golden.py): the item's box from its emitters (0x538730) and the volume object's centre and
// half-size from it (0xB6FCC0 -> 0xB6FBC0), compared to the bit.
int particleVolumeCheck(const char* path);

}  // namespace Host::Tools
