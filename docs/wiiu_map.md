# The Wii U build against the PC build: matched functions

What `references/ZombiU/code/` (the Wii U release, `LyN-Standalone_f.rpx` and `Rabbids_cafe_f.rpl`, both the **final** `_f` builds) shares with `ZOMBI.exe` and `Rabbids.win32.f.dll`, address by address. It is the key to [wiiu_debug.md](wiiu_debug.md) (what the Wii U developers' tools were) and is useful for any later check against the Wii U build. Marks: **[V]** the same strings or the same code shape in both, read side by side; **[X]** matched by structure and call context only; **[I]** inferred.

Nothing here is a spec of the PC game by itself: the PC binaries stay the authority ([fidelity.md](fidelity.md)), the Wii U build is a second witness.

## 1. The binaries

| | Wii U exe | Wii U gamecode | PC exe | PC gamecode |
|---|---|---|---|---|
| File | `LyN-Standalone_f.rpx` (7.2 MB) | `Rabbids_cafe_f.rpl` (5.4 MB) | `ZOMBI.exe` | `Rabbids.win32.f.dll` |
| Format | RPX: ELF32 big-endian PowerPC, e_type `0xFE01`, OSABI `0xCA`, sections zlib-compressed (flag `0x08000000`: a big-endian size, then a zlib stream) | the same, a relocatable RPL | PE32 x86 | PE32 x86 |
| Compiler | Green Hills (the `__vtbl__Q2_3mem18AllocatorInterface` mangling), no small-data area (every global is a `lis` + `addi`/`lwz` pair, relocations `R_PPC_ADDR16_HA/LO`, `REL24` only), r1 = stack, args r3..r10 / f1..f8 | the same | MSVC 2012 | MSVC 2012 |
| Sections | `.text` `0x02000020`..`0x02A9583C`, `.rodata` `0x10000000`, `.data` `0x1025EFC0`, `.bss` `0x10267900`; imports `0xC02DC840..` | `.text` `0x02000000`..`0x027F5834`, `.rodata` `0x10000000`, `.data` `0x10082620`, `.bss` `0x10091980`; one export, `rabbids_Library_start` `0x02008620` | | |
| Symbols | the **symbol table is kept without its names**: 186,437 entries, 52,000 functions with their sizes, 690 names (the `__vtbl__` tables and libc / curl imports) | 174,787 entries, 53,000 functions, 184 names | | |
| Build | the name has `_f` (final); the data was binarized 2012-10-11 (`BinCafe/BinarizeLog.txt`) | the same | 2021 relink | 2015-09-21 |

Tools (docs and scripts only; the inputs are the user's own files and stay in `references/`):

- `tools/wiiu_rpx_to_elf.py IN OUT.elf` decompresses an RPX / RPL into a plain ELF (the sections and addresses unchanged); `--list`, `--symbols` (exports, imports), `--funclist F` (address, size, type of every symbol of an executable section), `--names F`.
- `tools/ghidra/WiiuCreateFunctions.java` (a pre-script: a function at every FUNC symbol), `WiiuServer.java` (a small HTTP server in a headless Ghidra run **over a copy of a project**: `/decompile`, `/disasm`, `/xrefs`, `/callers`, `/funcs`, `/bytes`), `WiiuAnalysisOptions.java` (turns off the two decompiler analyzers that take hours on 50,000 functions).
- `tools/wiiu_map.py natives|gamecode OUT.csv` builds the two tables below.

Ghidra 11.4.2 (the Homebrew cask, JDK 21) reads them as `PowerPC:BE:32:default`. The Espresso's paired-single instructions (`psq_l`, `ps_*`) are not in that language, so the vector math decompiles with holes; nothing in this document depends on it. The full auto-analysis was not finished (the decompiler parameter pass runs for hours); the function starts come from the symbol table, which is better than the analysis finds anyway, and the decompiler works from them.

## 2. Offsets and globals that differ

| What | PC | Wii U | Note |
|---|---|---|---|
| The AI function table | `g_AIFunctionTable` `0x1035C308` | `0x10091CDC` (`lwz` then `lwz idx*4`) | the index is the same: `AIFunctionsMapping.txt` of the Wii U is identical to ours ([../data/abi_map.csv](../data/abi_map.csv): 1,782 names, 0 differences) |
| The printer pointer | `DAT_10397C88` | `0x100917DC` | section 4 of [wiiu_debug.md](wiiu_debug.md) |
| The interface globals | `0x10397C80..` and `0x1039A0B4..` | `0x100917D8..` and `0x100826A0..` | the PC and the Wii U both fill them in `rabbids_Library_start`; the printer's slot sits between `FIRe::FIRe_Interface` and `lynutils::DisplayInterface` on both |
| Universe | `DAT_10379E8C` | `0x10089D2C` | class size `0xDE8` on the Wii U; the cheat and debug fields are at **PC - 0x314** (`m_CheatMode_God` `0x106B` / `0xD57`, `Fly` `0x106F` / `0xD5B`, `m_DebugMode_EnemyCount` `0x1080` / `0xD6C`), the Japan flag and the map launcher flag at **PC - 0x357** (`0x1139` / `0xDE2`, `0x113A` / `0xDE3`). The reflection registration passes `offset + 1` (God is registered as `0xD58`) |
| BasicGlobal | `DAT_10379DEC` | `0x10089A88` | the Cheat object is at `+0x3C` on the Wii U (`+0x40` on PC) |
| The pad (`io::Interface`) | `g_io_Interface` | `0x100826A0` | vt `+0x24` pad count, `+0x64` connected, `+0xEC` buttons held (pad, mask), `+0xF4` button pressed (pad, mask) |
| Classes | vtable at `[0]`, slot `n` at `+4n` | the Green Hills layout: pairs `{adjust, function}` after a header pair, the function of virtual `n` (counting from 0) at **`vptr + 4 + 8(n + 1)`**, so PC `+0x18` is Wii U `+0x3C` | [V] on the printer's 20 sites and the exe's `DisplayInterface` table `0x1004AFB0` |
| Colours | a `DWORD` `0xAARRGGBB` | four bytes in memory order `B, G, R, A` (the same bytes as the PC's dword) | [I] the sites that write them byte by byte (`ff ff 00 ff` for the selected row, cyan on both) and the timers list, which splits a colour word with shifts and stores the low byte first |

## 3. The exe

| Function | PC | Wii U | |
|---|---|---|---|
| boot (reads the command line file, brings the engine up, "Loading wog/wol %#x...") | `0x45B830` | `0x02000438` | [V] strings |
| command-line parser | `0x5FEA10` | `0x022C077C` | [V] the same switches ([wiiu_debug.md](wiiu_debug.md) 6) |
| native registry (`{wrapper, native, id, ?, kind, name}`) | `0xB7E6E0` | `0x0221AAD4` | [V] 2,242 calls |
| stub native (a bare `ret` / `blr`) | `0x829D80` (one, shared) | one `blr` per native | the 204 PC stubs are 204 of the Wii U's 227 |
| debug text technique `tech_debug_text` | `0x5B2FC0` | `0x0223C388` | [V] |
| `SMOG_DEBUG` define | `0x4BE810`, `0x4FCBD0` | `0x020EAC7C`, `0x021592F8` | [V] |
| the shader file name `debug/debug_Rendering.fx` (the editor / debug shaders; `Shaders/debug/debug_Rendering.fx` is in both depots) | the same string | `0x02154608` | [V] |
| `lynutils::DisplayInterface` object (the window: virtual `0x44` is the HWND on PC) | | vtable `0x1004AFB0`, registered in the interface registration `0x022CA538` (at `0x022CA5E8`) | its virtual 6 (`0x0230FB40`) sets bits of a window flag word: it is not the printer |
| an `OSReport("%s")` sink, guarded by a global initialised to 2 | | `0x020031BC` | no caller, no data pointer: dead |

[native_map.csv](wiiu/native_map.csv): every row of the AI function table with the PC native and script wrapper, the Wii U native and wrapper (from the stack descriptors of the 1,975 registrations), and the Wii U native's kind: `stub` (227), `returns N` (`li r3,N; blr`: 84), `tail call` (99), `real` (1,362), `not registered` (10: `COB_FollowGroundRayCastFlagSet`, `COB_NavmeshMergeChunk`, `COB_TriGetParam`, `COB_TriSetParam`, `SCR_TaskPathIDGet`, `SCR_TaskPathIDSet`, `TXT_LangGet`, `TXT_LangSet`, `VIS_GeoRLIGetMeshColor`, `VIS_GeoRLISetMeshColor`: in the table and not registered by the Wii U exe).

## 4. The gamecode

[gamecode_map.csv](wiiu/gamecode_map.csv): 678 PC functions that reference exactly the same set of string literals as one Wii U function, unique on both sides ([V] by the strings; it covers only functions that mention a string). The pairs below were checked by reading both decompilations, for the debug, menu and flow code.

| Purpose | PC | Wii U | |
|---|---|---|---|
| `rabbids_Library_start` | `0x1000C320` | `0x02008620` | [V] |
| game flow: post an event, queued | `0x100144C0` | `0x0202113C` | [X] |
| game flow: post an event, at once (with the re-entry guard) | `0x100144F0` | `0x0202104C` | [X] |
| "LOADING..." | `0x1019DA00` | `0x02406B18` | [V] |
| "LOADING OUTGAME MAP..." | `0x1019F950` | `0x02405130` | [V] |
| the start screen ("Ver. %s", "Save disabled (you can't save your game progression).") | `0x1019F440` | `0x024058E8` | [X] |
| "Erasing save slot" / "Loading save slot" / "Refreshing save slots" | `0x101AA460` / `0x101AC6E0` / `0x101ADBB0` | `0x0242C62C` / `0x0242C4DC` / `0x02428E70` | [V] |
| the timers list ("%s : %0.2f") | `0x1028C660` | `0x02677F10` | [V] |
| the AI director's statistics ("Performance : %0.2f", "Nb coups pris", "Pct de vie", "Intensite") | `0x1029F970` | `0x026AF5E0` | [X] |
| a trigger's timer value | `0x10034540` | `0x0206D868` | [X] |
| a label over a 3D position (red / white / magenta) | `0x101469B0` | `0x02333FB8` | [X] |
| Debug top page | `0x10121C60` | `0x022C6684` | [V] |
| Debug General / Display / Tracking | `0x10121B50` / `0x10121A40` / `0x10121D90` | `0x022C6898` / `0x022C6EA0` / `0x022C7090` | [V] |
| Debug Difficulty (two pages) | `0x10120FB0`, `0x10121930` | `0x022C6A84`, `0x022C6C70` | [X] the order of the two is not settled |
| Debug page rows / footer / label getter / value getter | `0x10121F20` / `0x10122030` / `0x10122500` / `0x101221C0` | `0x022C64D0` / `0x022C5F0C` / `0x022C6070` / `0x022C6200` | [X] |
| Debug page "back" (event 14 on its own machine) | `0x10121146` | `0x022C7268`, `0x022C774C` | [X] |
| Pause menu main page / OPTIONS page / footer / rows | `0x101230A0` / `0x10123390` / `0x10123510` / `0x10123620` | `0x022CA6EC` / `0x022CA7D0` / `0x022CA178` / `0x022CA538` | [V] / [V] / [X] / [X] |
| Pause menu labels | `0x10123C20` | `0x022CA340` | [X] |
| Pause state 0xD ("PAUSE", the four shoulders open the list) | `0x10123110` | `0x022CAA48` | [X] |
| Cheat page / rows / footer / labels / values / toggles | `0x101244A0` / `0x101246B0` / `0x101248A0` / `0x10124FE0` / `0x10124BE0` / `0x101250B0` | `0x022CCEC4` / `0x022CCBD8` / `0x022CC784` / `0x022CC8E8` / `0x022CC934` / `0x022CC4B0` | [V] / [X] each |
| Cheat page opens: Switch Weapons on | `0x10125260` | `0x022CD0B4` | [X] (it writes Universe `+0xD5A`) |
| `isGod` / `isFly` / DRC level setter | `0x101242B0` / `0x101242A0` / `0x10124250` | `0x022CC3C8` / `0x022CC450` / `0x022CC460` | [X] |
| The Fly teleport selector | `0x100EC380` | `0x02256458` | [V] |
| The Fly pad gate (action 1 held and the cheat on) | `0x100DD180`, `0x100E2350` | `0x02245E98`, `0x02245F04`, `0x02245FBC` | [X] |
| The stamina cheat's reader | `0x100E09F0` | `0x02241EFC` | [X] |
| Enemy count text / feedback circle / spawn countdown | `0x10292D70` / `0x10285A00` / `0x1029FF80` | `0x02690270` / `0x02666A94` / `0x026B3590` | [V] |
| Universe constructor / reflection registration | `0x1018F370` / `0x1018F890` | `0x023E72A0` / `0x023E7510` | [X] |
| Main menu top list (the "MAP LAUNCHER" row) / its update | `0x101ADC40` / `0x101ADD70` | inside `0x02419444` / `0x0241A94C` | [X] |
| Wii U only: stamina "BAT: %f" | | `0x022460DC` | section 4 of the debug document |
| Wii U only: "HEALTH : %d / %d" | | `0x022EC5B0` | |
| Wii U only: "Starting Network" | | `0x0274D000` | |
| Wii U only: the resources manager's display ("RESSOURCES MANAGER", "GLOBAL registred spawners :") | | `0x02713354`, `0x027137F4` | |
| PC only: "Stance %s" | `0x10276320` | | the flag `DAT_1038BC6D` |

## 5. How a pair was settled

1. Strings: a function's referenced literals (ASCII and UTF-16; PC by raw `imm32` scan, Wii U by `lis` + `addi`/`ori` pairs) are the same on both sides and unique to it.
2. Call shape: the same sequence of AI table indices (the table's offset `idx * 4` is a constant on both), the same constants (`0.3`, `0.08`, `0.9`, `0xFF00FFFF`), the same field offsets after the GH / MSVC shift.
3. Neighbours: the order of the functions in a class follows the source on both.

A match is only listed when two of the three agree.
