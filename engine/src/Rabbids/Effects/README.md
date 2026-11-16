# Effects: The gamecode's effects on characters (blood, particles, material animation groups)

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the gamecode's effects on characters (blood, particles, material animation groups).
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: vfx, the root's material-animation group
Holds: 7 files (`CharacterVFX`, `CharacterVfxHits`, `CharacterVfxSpecials`, `LightEffects`, `SFXManager`, `SFX_ParticuleAutoDestroy`, `WeatherManager`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `WeatherManager` comes in from `Managers`; `MatAnimGroup` joins `SFXManager`, `GFX_LightAnim` and `SynchronizedBlink` become `LightEffects`.
Docs: [docs/formats/census.md](../../../../docs/formats/census.md), [docs/formats/material.md](../../../../docs/formats/material.md), [docs/gameplay/gore.md](../../../../docs/gameplay/gore.md), [docs/gameplay/scanner.md](../../../../docs/gameplay/scanner.md)
Not here: `LyN/Particles` is the engine's particle code.
