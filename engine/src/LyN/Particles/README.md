# Particles: Particle systems and emitters

Original: `PAR_*` (JD4: 12 files), `K3D_PARticule`.
LyN tag: PAR      Namespace: `LyN::Particles`      Folder before: lyn/vfx
What it is: particle systems (.par) and emitters (.pam); `vfx` was our word.
Holds: 6 files (`ParticleDefinitions`, `ParticleGeometry`, `ParticleModifier`, `ParticleSimulation`, `ParticleSystem`, `ParticleVolume`) and the private header `ParticleSimulation.h`. The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Reads: `.pam`, `.par`      Natives: `PAR_*` (16 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/vfx.md](../../../../docs/formats/vfx.md)
