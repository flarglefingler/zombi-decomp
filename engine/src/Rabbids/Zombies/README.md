# Zombies: The zombies: actor, controller, puppet, horde and spawning

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the zombies: actor, controller, puppet, horde and spawning.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: `bunny` (60 files)
Holds: the folders `BunnyActor/`, `BunnyController/`, `BunnyPuppet/`, `Horde/`, `Spawning/`; 5 files (`BaseEnemy_Puppet`, `base_enemy_puppet`, `base_enemy_puppet_look_at`, `compass_rose`, `obstacle_avoidance`). The files that the map merges or splits keep their old names until this folder's merge (wave 4 of the facelift).
Docs: [docs/gameplay/gore.md](../../../../docs/gameplay/gore.md), [docs/gameplay/melee.md](../../../../docs/gameplay/melee.md), [docs/gameplay/scanner.md](../../../../docs/gameplay/scanner.md), [docs/gameplay/zombie_types.md](../../../../docs/gameplay/zombie_types.md)
Not here: "bunny" is the DLL's word for the enemies; the classes keep their registered names (`BunnyActor`).
