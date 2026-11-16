# AiNative: The engine's side of the gamecode boundary

Original: `ai::Engine`, `reflx::ClassRegistrator`; engine object type `ViD_ENGTYPE_AINATIVE`; the PC build's folder `AInative\bin\dll\`.
LyN tag: AI      Namespace: `LyN::AiNative`      Folder before: `lyn/ai`
What it is: loads the gamecode library and gives it the function table; the AI modifier.
Holds: 12 files (`AiNativeModifier`, `ClassRegistrator`, `Engine`, `Instance`, `config`, `curves`, `function_table`, `interface_registry`, `library`, `msvcr110`, ...). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
