# Audio: The gamecode's music and sound classes

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the gamecode's music and sound classes.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: music, sound
Holds: 3 files (`Music`, `SoundManager`, `SoundPlayers`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Sondra` is not audio (she is the live sniper ally) and moves to `Gameplay/Sondra`; `Music`, `SoundPlayers` and `SoundManager` stay here, the sub-folders `Music/` and `Sound/` fold into this folder.
Docs: [docs/formats/sound.md](../../../../docs/formats/sound.md), [docs/player.md](../../../../docs/player.md)
Not here: Sondra is in `Gameplay/`; the engine's sound system is `LyN/Sound`.
