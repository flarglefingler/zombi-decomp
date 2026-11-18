# Inspection: what the tools read of the gamecode's state (not in the original DLL)

Original: none. The DLL has no such export; `rabbidsToolsGet` (`Abi/Inspection.h`) is ours alone ([docs/deviations.md](../../../../docs/deviations.md) #7). ZOMBI's headless mode and window use it to stand in for the game flow and to show the gamecode's state (the tables of `ZOMBI --headless`, the viewer's title).
Namespace: `Rabbids::Inspection`      Folder before: Library (one file, Tools.cpp, of 1,649 lines)
Holds: `Tools.h` (the class `Tools`, the object behind the export), `Tools.cpp` (the export itself) and one file per concern whose members only read: `ObjectInspection` (mounted weapon, ladder, C4, mine, destructible, explosion), `PlayerInspection`, `ZombieInspection`, `LootInspection`, `DoorInspection`, `FlowInspection`, `InterfaceInspection` (the gamepad's applications), `EffectInspection` (weather, gore events, material animation channels). All ten files were rewritten in wave 4.10.
Docs: [docs/engine.md](../../../../docs/engine.md) (The gamecode library), [docs/conventions.md](../../../../docs/conventions.md) section 8.
Not here: the fixtures that set state for the check scripts are in `../TestSupport/`; nothing in this folder is part of the game, and no production class includes it.
