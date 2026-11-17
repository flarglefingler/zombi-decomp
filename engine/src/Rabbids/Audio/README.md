# Audio: The gamecode's music and sound classes

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the gamecode's music and sound classes.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: music, sound
Holds: 3 files (`Music`, `SoundManager`, `SoundPlayers`). Merged and rewritten in wave 4.9a: `Music` (the music manager and player), `SoundPlayers` (the distance player, the sound action, the area for the manager, the bank object and the kit player); `SoundManager` only keeps its name.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Sondra` is not audio (she is the live sniper ally) and moves to `Gameplay/Sondra`; `Music`, `SoundPlayers` and `SoundManager` stay here, the sub-folders `Music/` and `Sound/` fold into this folder.
Docs: [docs/formats/sound.md](../../../../docs/formats/sound.md), [docs/player.md](../../../../docs/player.md)
Not here: Sondra is in `Gameplay/`; the engine's sound system is `LyN/Sound`.
