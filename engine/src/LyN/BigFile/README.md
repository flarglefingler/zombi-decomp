# BigFile: .bfz archives, the key library and the chunk cache

Original: `big::` (PC exe); log tag `[BIGfile]` (JD4); `BIG_read_buffer.cpp` (JD4).
LyN tag: BIG      Namespace: `LyN::BigFile`      Folder before: `lyn/big`
What it is: .bfz archives, key library, LZO, chunk cache.
Holds: 4 files (`Archive`, `ChunkCache`, `Lzo`, `OpenFiles`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Natives: `BIG_*` (11 in the AI table, `data/abi_map.csv`)
