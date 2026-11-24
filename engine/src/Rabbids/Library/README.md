# Library: The DLL's entry point and registration plumbing

Original: the gamecode, `Rabbids.win32.f.dll` (the `rabbids::` classes); the DLL's entry point and registration plumbing.
Namespace: `Rabbids` (one flat namespace for the whole gamecode)      Folder before: the root files of rabbids (library.cpp, class_registration.h, interfaces.h, state_machine...)
Holds: 4 files (`Library`, `LogAttach`, `MsvcRuntime`, `StateMachine`). Merged and rewritten in wave 4.9a: `Library` (its header holds the class registration and the engine interfaces), `MsvcRuntime` (local time, the MSVC algorithm and the random generator); `StateMachine` only keeps its name; `LogAttach` (wave 8b-1, ours) is the export that hands the library's copy of Gear the engine's log sink.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Tools` is not the DLL's: it is our inspection export (`Abi/Inspection.h`) and moved to `Rabbids/Inspection` (with the fixtures in `Rabbids/TestSupport`); `Tuning` moves to `Reflection` (it reads reflected fields) and `StringStruct` to `UserInterface/DialogManager`; `LocalTime`, `Random` and `MsvcAlgorithm` merge into `MsvcRuntime`, `ClassRegistration` and `Interfaces` into `Library`.
Docs: [docs/formats/animation.md](../../../../docs/formats/animation.md), [docs/player.md](../../../../docs/player.md)
Not here: named after the DLL's `library` source.
