# Gear: LyN's base library, linked into both binaries: types, byte readers, math, logging, the random table

Original: `Extern/Gear` in the exe's source paths (target-structure.md section 2).
Namespace: `Gear` (was `core`)      Folder before: gear
Holds: the folders `Core/`, `Logging/`, `Math/`.
Map review 2026-11-16 ([target-structure.md](../../../docs/after-finishing/target-structure.md), "Map review"): the two-file `Core/` folder folds into this folder; `Bytes`, `InlineVec` and `ThreadQos` merge into `Types`, `Fatal` and `NanTrace` into `Log`, `CrtRand` into `Random`.
See [conventions.md](../../../docs/conventions.md) section 4 for the naming rules and [target-structure.md](../../../docs/after-finishing/target-structure.md) for the map.
