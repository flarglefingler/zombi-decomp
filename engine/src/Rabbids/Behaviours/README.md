# Behaviours: The behaviours of the player and the zombies

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the behaviours of the player and the zombies.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: behaviours (143 files)
Holds: the folders `Player/`, `Zombies/`; 5 files (`ActionBehaviours`, `Behaviour`, `BehaviourManager`, `DeathBehaviours`, `HitBehaviours`). Merged in wave 4.1a and 4.1b (`Player/`: `PlayerArms`, `PlayerInteraction`, `PlayerTraversal`, `PlayerPosture`, `PlayerMovement`, `PlayerPaired`, `PlayerFinishHim`, `PlayerShooting`, `PlayerWeapons`, `PlayerHit`; here the shared `Behaviour` with the two slot tables, `ActionBehaviours`, `DeathBehaviours`, `HitBehaviours`); the zombies' files in `Zombies/` keep their old names until wave 4.1c.
Docs: [docs/gameplay/firearms.md](../../../../docs/gameplay/firearms.md), [docs/gameplay/gore.md](../../../../docs/gameplay/gore.md), [docs/gameplay/inventory.md](../../../../docs/gameplay/inventory.md), [docs/gameplay/melee.md](../../../../docs/gameplay/melee.md)
Not here: the zombie's grab: the actor is in `Zombies/`, the behaviour in `Behaviours/Zombies`.
