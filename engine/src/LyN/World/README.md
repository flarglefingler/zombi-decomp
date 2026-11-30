# World: Worlds, loading and the object pass

Original: `WOR_*` (JD4), `WORld` log tag, `worldquery::`.
LyN tag: WOR      Namespace: `LyN::World`      Folder before: lyn/wor
What it is: worlds, loading, object pass, callbacks.
Holds: 11 files (`ObjectLists`, `Objects`, `ObjectsLevel`, `ObjectsModifiers`, `ObjectsModifierId.h`, `ObjectsPass`, `ObjectsRegistry`, `Prefetch`, `World`, `WorldGroup`, `WorldNatives`).
Natives: `WOR_*` (39 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/postprocess.md](../../../../docs/formats/postprocess.md)
Not here: LyN's `ViD` (the world and object data side, `ViD_ENGTYPE_*`) has no folder of its own; its parts are in `World`, `Objects` and `Script`.
