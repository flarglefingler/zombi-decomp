# AiNative: The engine's side of the gamecode boundary

Original: `ai::Engine`, `reflx::ClassRegistrator`; engine object type `ViD_ENGTYPE_AINATIVE`; the PC build's folder `AInative\bin\dll\`.
LyN tag: AI      Namespace: `LyN::AiNative`      Folder before: lyn/ai
What it is: loads the gamecode library and gives it the function table; the AI modifier.
Holds: 5 files (`DynamicLibrary.h`, the one place that loads a library at run time: `dlopen` on macOS and Linux, `LoadLibraryW` on Windows, [windows-linux-port.md](../../../../docs/after-finishing/windows-linux-port.md); `AiNativeModifier` with the instance's `Component`, `Engine` with the class registrator (and `verifyFunctionsMapping`, the check of the install's AIFunctionsMapping.txt against the compiled table, `0x6DB3D0`), `LibraryLoading` with the interface registry and the function table, `UniverseConfig` with the `.crv` curves and the `.reflx` files).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `msvcr110` (the CRT's `rand` as the gamecode gets it) moved to `CRuntime/Msvcr110`; the `.crv` curve handles and the `.reflx` files are `UniverseConfig`.
