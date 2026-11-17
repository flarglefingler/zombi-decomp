# Flow: Game flow, loading and missions

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); game flow, loading and missions.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: flow, missions
Holds: the folders `GameFlow/`, `Loading/`, `Missions/`; 4 files (`Cheats`, `LevelManager`, `MapOverwriter`, `Universe`). Merged in wave 4.7a: `Universe` (with `BasicGlobal`, `KeyByMission`, the flow log and `MacromapState`), `Cheats` (the cheat gate and the cheat modes), `LevelManager` (with `OutgameManager`, `ScoreManager` and the `CheckPoint` zones); `GameFlow/` is `GameFlow` (the flow, its levels and players), `GameFlowSession` (the front, credits and ending) and `GameFlowDeath` (death, the debug pause, the rebirth rules). `Loading/` holds `LoadingManager` and `LoadingKinds` (the dynamic, shortcut and synchro loadings), `Missions/` holds `Mission` (the mission and objective records and their display) and `MissionManager` (merged in 4.7b). None is built with `-ffp-contract=off`.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `LevelManager` (with `OutgameManager`, `ScoreManager` and the `CheckPoint` zones) comes in from `Managers` and `Gameplay`; `PlayerZombieSpawner` leaves for `Zombies/Spawning`; `FlowGlobals` merges into `Universe`.
Docs: [docs/gameplay/score.md](../../../../docs/gameplay/score.md)
Not here: the menus are in `UserInterface/Menus`, the save manager in `Save/`.
