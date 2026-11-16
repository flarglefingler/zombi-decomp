# AiNative: The engine's side of the gamecode boundary

Original: `ai::Engine`, `reflx::ClassRegistrator`; engine object type `ViD_ENGTYPE_AINATIVE`; the PC build's folder `AInative\bin\dll\`.
LyN tag: AI      Namespace: `LyN::AiNative`      Folder before: lyn/ai
What it is: loads the gamecode library and gives it the function table; the AI modifier.
Holds: 4 files (`AiNativeModifier`, `Engine`, `LibraryLoading`, `UniverseConfig`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `msvcr110` (the CRT's `rand` as the gamecode gets it) moves to `CRuntime/Msvcr110`; the `.crv` curve handles and the `.reflx` files are `UniverseConfig`.
