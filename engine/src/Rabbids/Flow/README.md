# Flow: Game flow, loading and missions

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); game flow, loading and missions.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: flow, missions
Holds: the folders `GameFlow/`, `Loading/`, `Missions/`; 4 files (`Cheats`, `LevelManager`, `MapOverwriter`, `Universe`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `LevelManager` (with `OutgameManager`, `ScoreManager` and the `CheckPoint` zones) comes in from `Managers` and `Gameplay`; `PlayerZombieSpawner` leaves for `Zombies/Spawning`; `FlowGlobals` merges into `Universe`.
Docs: [docs/gameplay/score.md](../../../../docs/gameplay/score.md)
Not here: the menus are in `UserInterface/Menus`, the save manager in `Save/`.
