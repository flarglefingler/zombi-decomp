# Recon: ZOMBI (PC, Steam depot 339231)

First pass, 2026-09-29. Everything here was found by static analysis, without running the game.

## Binaries

| | ZOMBI.exe (engine) | Rabbids.win32.f.dll (gamecode) |
|---|---|---|
| Format | PE32, x86, no ASLR, base 0x400000 | PE32 DLL, x86, no ASLR, base 0x10000000 |
| Compiler | MSVC 2012 (v110, MSVCR110) | MSVC 2012 (v110) |
| Build date | 2021-11-11 (relinked, probably for the Ubisoft Connect update) | 2015-09-21 |
| PDB path | `G:\ZOMBIU\ZURelease\LyN-Standalone_f.pdb` | `C:\ZombiU\ZURelease\AINative\bin\dll\Rabbids.win32.f.pdb` |
| `.text` size | 8.4 MB | 3.1 MB |
| Optimization | Much of it looks unoptimized: about 2,400 debug-style `this` spills, un-inlined getters | Optimized |
| Renderer | Direct3D 9 (`d3d9`, `d3dx9_43`) | none |

RTTI is almost absent: 6 class names, all from the Bink video player. The engine is mostly C with module prefixes (`OBJ_`, `WOR_`, `ACT_`, ...), the same style as Jade.

### Third-party code in the exe we don't need to decompile
- OpenSSL: 212 source paths
- UbiServices client SDK and curl (online services, Uplay)
- Gear: Ubisoft's core library for memory, threads, input, files, serialization. About 40 source paths.
- Bink video (`binkw32.dll`), LZO Pro (`lzopro.dll`), Steam, Uplay

## Engine ↔ gamecode contract

The DLL has one export, `rabbids_Library_start` at 0x1000C320. It receives a service registry from the engine and asks for **44 named interfaces**:

```
mem::AllocatorInterface   trace::MessageBoxInterface   LyNUserManagerInterface
reflx::ClassRegistratorInterface   reflx::IdentifiableServicesInterface
gamenet::Interface   gamenet::Private   ai::EngineInterface   loa::Interface
lynutils::DisplayInterface   physics::Interface   big::Interface   loading::Interface
savegame::SaveInterface   platform::PlayerInterface   bootEnvironment::Interface
FIRe::FIRe_Interface   TeXTs::DialogSDK_Interface   io::Interface   navigation::Interface
slib::ai   snk::Interface   snf::Interface   snl::Interface   Interface
textProjector::Interface   lynutils::UbiServicesInterface   rendezvous::{Interface,
UserStorageInterface, TrackingInterface, MessageStoreInterface, LeaderboardInterface,
FriendInterface, UserContentStoreInterface, NotificationInterface, UPlayInterface,
ProfileInterface}   vip::ManagerInterface   award::ManagerInterface
user::ManagerInterface   presence::ManagerInterface   dominapse::Interface
error::Interface   CameraTracker::Interface
```

### The AI function table (the main channel)
- At startup the engine reads `AIFunctionsMapping.txt` (reader at 0x6DB3D0: `CreateFileA` → `strtok` → skips `'` comment lines → `atoi`) and builds a pointer table indexed by the numbers in the file.
- The DLL fetches that table from `ai::EngineInterface` (vtable +0xC) and stores it in the global **0x1035C308**.
- Every engine call from gamecode looks like `mov reg,[0x1035C308]; call [reg + index*4]`.
- **5,015 call sites**, **377 distinct engine functions**. Every one of them has a name in the mapping file.
- Each engine function is registered in the exe by a call to `0xB7E6E0` on the registry at `0xDA7520`. The call passes a descriptor: `{script_wrapper, native_entry, id, ?, kind, name}`. The script wrapper pops arguments from the AI interpreter stack. The native entry is a plain cdecl function, the one the DLL calls, and it usually forwards to the real engine implementation.
- **1,611 / 1,782** mapped names are resolved to exe addresses (173 registration sites still use a stack layout the scanner doesn't handle).
- Sanity check: for all 339 used functions that could be checked, the number of arguments the DLL pushes is consistent with what the exe function reads.

Output: `data/abi_map.csv`, regenerated with `python tools/abi_map.py <depot> data/abi_map.csv`.

## Data

- 531 `.bfz` archives: 22.6 GB packed, 28.9 GB unpacked, 326,258 files, 972 worlds (`.wor`).
- Container format is fully documented in `tools/zombi/bfz.py` (magic `ABE`, file/name/folder/chunk tables, LZO1X chunks of 512 KB).
- **Every file has a unique 32-bit key**, in the file table field ZOMBI-Manager skipped. Keys are what files use to reference each other. What ZOMBI-Manager called "key" is just a previous-file index.
- 213,235 distinct keys across 326,258 entries. 32,017 keys appear in several archives, always as the same file (same name and size), because shared assets get packed into multiple archives.
- **Names aren't unique:** 20,565 names map to more than one key (localized voice lines, duplicated models, etc.). Never resolve by name.
- 18 archives have header field 0x20 set to 2. Their chunk table leaves some file data unmapped, and the reader refuses those reads rather than guessing. Pending: reverse the exe's loader.
- Wor archives are named `Wor_<KEY>_<part>.lin.bfz`, where KEY is the world key from the build log ("Wor Descriptors.txt" in ZOMBI-Manager). All 486 Wor archive keys appear in that log. Maps are split into layers: `_LA` level art/geometry, `_LD` level design, `_LGT` lighting, `_SND` sound, `_VFX` effects, plus `_Common`.
- Most common types: `.tex` 59k, `.tdt` 43k, `.obj` 42k, `.vii` 28k, `.son` 27k, `.mta`/`.mtn` 19k, `.geo` 17k, `.mat` 9k, `.set` 9k, `.ai` 8.2k, `.reflx` 8.2k.

## Open questions / next steps
1. Load both binaries into Ghidra (headless) and apply `abi_map.csv` names automatically.
2. Handle the other 173 registration sites so the remaining ~170 names resolve.
3. Find out what `.ai` and `.reflx` files are. They probably bind world objects to gamecode classes, which is the link between the data and the DLL.
4. Read the exe's bfz loader: type-2 chunk mapping, and the chunk checksum algorithm (needed for repacking).
5. Work out what Ai2Cpp output looks like in the DLL: how one generated "AI model" is laid out, and how regular it is.

## Just Dance 4 Wii ELF

`LynWiiRetail.elf` shipped in Just Dance 4 (Wii) unstripped. It has 29,726 named functions, full relocations and a little DWARF. It's an older LyN branch: same C-style modules (`OBJ_`, `WOR_`, `VIS_`, `COB_`, `SCR_`…) and the same K3D renderer classes (`K3D_visual`, `K3D_geometric`, `K3D_material`, `K3D_VisualInstance`…). Its serializer differs from ZOMBI's (no `big::RefSerializer`), so it's a source of **names and structure**, not byte layouts. It may also contain Just Dance-specific code. It lives in `references/JD4/` (git-ignored). Names we borrow from it still get the `zd_` prefix, since they're matched by hand.
