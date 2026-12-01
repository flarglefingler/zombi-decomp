# Host: What stands in for the exe's Windows and Direct3D layer, and our own programs

Original: none (ours).
Namespace: `Host::<Area>`      Folder before: host
Holds: the folders `App/`, `Console/` (the developer console, `ZD_CONSOLE`), `DataPack/` (the data optimiser's library), `DebugFeatures/`, `Network/` (the co-op transport, session and discovery, [after-finishing/coop.md](../../../docs/after-finishing/coop.md)), `Overlay/`, `Platform/`, `Render/`, `Tools/`. Each operating system's code is in its own `MacOS/`-style folder (`Platform/MacOS/`, `Overlay/MacOS/`) listed by one build file, `Platform/MacOS.cmake`; what a new OS has to provide is in `Platform/README.md`.
See [conventions.md](../../../docs/conventions.md) section 4 for the naming rules and [target-structure.md](../../../docs/after-finishing/target-structure.md) for the map.
