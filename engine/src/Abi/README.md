# Abi: The boundary between the exe's engine and the gamecode library: the AI function table, the interfaces the gamecode gets, the handles (header-only)

Original: the exe's own namespaces (`ai::`, `physics::`, `reflx::`...) and the AINative interface (the original's folder is `AInative`).
Namespace: the exe's own spellings, byte for byte      Folder before: `abi`
Holds: 25 files (`AiEngineInterface`, `AiFunctionTable`, `AiModel`, `BootEnvironment`, `Display`, `FIRe`, `Handles`, `Input`, `Inspection`, `Library`, ...).
See [conventions.md](../../../docs/conventions.md) section 4 for the naming rules and [target-structure.md](../../../docs/after-finishing/target-structure.md) for the map.
