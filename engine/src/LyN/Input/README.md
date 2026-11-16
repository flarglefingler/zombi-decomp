# Input: The input half of LyN's IO module

Original: `IO_*` (JD4: 621 functions).
LyN tag: IO      Namespace: `LyN::Input`      Folder before: `lyn/io`
What it is: only the input half of LyN's IO exists here (the file natives live in `LyN/BigFile`).
Holds: 3 files (`Input`, `LastDevice`, `Pad`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Natives: `IO_*` (110 in the AI table, `data/abi_map.csv`)
Docs: [docs/player.md](../../../../docs/player.md)
Not here: the file natives (`IO_FileGetF` and friends) of LyN's IO module live in `LyN/BigFile`.
