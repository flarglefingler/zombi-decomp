# Gear: LyN's base library, linked into both binaries: types, byte readers, math, logging, the random table

Original: `Extern/Gear` in the exe's source paths (target-structure.md section 2).
Namespace: `Gear` (was `core`)      Folder before: gear
Holds: the folders `Core/` (`PerfReport`: the CPU profile's reports), `Logging/` (`Log`, `Trace`, `DebugSwitches` and `DebugSwitchTable`; the failure path: `Assert` with `GEAR_ASSERT`, `Sink` and `FatalBox`, wave 8a) and `Math/` (`Math`, `Random`); the root headers `Types.h` (the basic types, byte readers and the small vector) and `Perf.h` (the CPU profile's scopes).
Map review 2026-11-16 ([target-structure.md](../../../docs/after-finishing/target-structure.md), "Map review"): the two-file `Core/` folder folds into this folder; `Bytes`, `InlineVec` and `ThreadQos` are merged into `Types`, `Fatal` and `NanTrace` into `Log`, `CrtRand` into `Random` (wave 5.8c). `Types.h`, `Math/Math.h`, `Logging/Log.h` and `Math/Random.h` are hub headers (68 to 201 includers each): a change to them is judged by the whole-project fingerprint.
See [conventions.md](../../../docs/conventions.md) section 4 for the naming rules and [target-structure.md](../../../docs/after-finishing/target-structure.md) for the map.
