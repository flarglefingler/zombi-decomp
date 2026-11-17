# Player: The player's own classes

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the player's own classes.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: player (57 files)
Holds: the folders `HumanPuppetFPS/`, `HumanPuppetThird/`, `PlayableActor/`, `PlayerController/`, `PlayerManager/`; 3 files (`GPE_TorchLight`, `Inventory`, `PadRumble`). Merged and rewritten in wave 4.3a: `GPE_TorchLight`; in `HumanPuppetFPS/`: `HumanPuppetFPS` (with the hand IK), `HumanPuppetFPSArms`, `HumanPuppetFPSMotion`; in `HumanPuppetThird/`: `HumanPuppetThird`; in `PlayableActor/`: `PlayableActor` (with the breath, burn and the zombies' attacks), `PlayableActorState.h` (its tweak and input records), `PlayableActorHealth`. The files that the map merges or splits and that are not named here keep their old names until their merge (4.3b).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Inventory` (from `UserInterface`) and `GPE_TorchLight` (from `Gameplay/Props`) come in.
Docs: [docs/formats/animation.md](../../../../docs/formats/animation.md), [docs/formats/census.md](../../../../docs/formats/census.md), [docs/formats/fire.md](../../../../docs/formats/fire.md), [docs/gameplay/firearms.md](../../../../docs/gameplay/firearms.md)
