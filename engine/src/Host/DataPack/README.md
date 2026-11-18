# DataPack: the data optimiser's library

Original: none (ours). The retail game reads its `.bfz` archives (`LyN/BigFile`); a data pack is a derived copy of them that this library writes and reads, for the tool `zd_pack` (`Host/Tools/Pack`) and, later, for the game's first-run screen and the engine's reader.
Namespace: `Host::DataPack`      Folder before: none (new, 2026-11-18)
Holds: `SourceScan` (the retail folder read and hashed, contents and their layouts), `TexturePolicy` (the texture classes and the policy table), `Packer` (planning and writing a pack), `PackReader` (reading one), `Verifier` (proving one), `PackIndex` (the index file and its tables), `TextureLayout` (a `.tdt`'s pieces, the ASTC format codes), `WaveLayout` (a `.son`'s PCM), `SoundCodecs` (FLAC, and the optional lossy Vorbis), `ZstdFrames`, `BlockDecode` (BC1 to BC5 to RGBA8), `AstcEncode` (Arm's astcenc), `Hashing` (SHA-256, XXH64), `ParallelFor`, `Progress` (the progress sink and cancel token), `Statistics` (the numbers of a scan).

It reads the retail data only through the engine's own readers: `LyN::BigFile::Archive` for the archives, `LyN::Resource::Resource` for reference tables and `LyN::K3D::parseMaterial` for materials. It never writes into the Data folder. The pack is a derived artefact: never put one, or any game data, in the repository.

Build: `Host/Tools/Pack/Pack.cmake` (zstd, libFLAC, libvorbis and libogg from pkg-config; astcenc optional, for the mobile target).

Docs: [data-optimiser.md](../../../../docs/after-finishing/data-optimiser.md) (the design, the measurements, the format).
