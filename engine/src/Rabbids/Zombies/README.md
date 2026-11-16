# Zombies: The zombies: actor, controller, puppet, horde and spawning

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the zombies: actor, controller, puppet, horde and spawning.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: bunny (60 files)
Holds: the folders `BunnyActor/`, `BunnyController/`, `BunnyPuppet/`, `Horde/`, `Spawning/`; 4 files (`BaseEnemy_Puppet`, `EnemyManager`, `InterestManager`, `ZombieNavigation`). Merged in wave 4.2a: `BaseEnemy_Puppet`, `ZombieNavigation`, `EnemyManager`, `InterestManager` and, in `BunnyActor/`, `BunnyActor`, `BunnyActorDamage`, `BunnyActorSpecials`, `BunnyActorLoot`; the files of `BunnyController/`, `BunnyPuppet/`, `Horde/` and `Spawning/` that the map merges or splits keep their old names until wave 4.2b.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): comes in: `EnemyManager`, `InterestManager` (from `Managers`), `AIDirector` (horde), `Section_LD`, `PlayerZombieSpawner` and `ProhibitedPlayerZombie` (spawning).
Docs: [docs/gameplay/gore.md](../../../../docs/gameplay/gore.md), [docs/gameplay/melee.md](../../../../docs/gameplay/melee.md), [docs/gameplay/scanner.md](../../../../docs/gameplay/scanner.md), [docs/gameplay/zombie_types.md](../../../../docs/gameplay/zombie_types.md)
Not here: "bunny" is the DLL's word for the enemies; the classes keep their registered names (`BunnyActor`).
