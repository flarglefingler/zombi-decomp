# The PS4 build: what its files hold (names and structure only)

The user added the PS4 release of ZOMBI (`references/ZOMBIPS4/`: `eboot.bin`, the PS4 counterpart of `ZOMBI.exe`, and `Rabbids.orbis.f.prx`, the counterpart of `Rabbids.win32.f.dll`), hoping for a trove of developer asserts, prints and names. This study reads both files in place, measures what is there and says what it is good for. Written 2026-11-15. Everything below is **[V]** (read in the files) unless marked **[I]**.

Tools: [`tools/ps4/`](../../tools/ps4/) (`ps4_self.py` the container, `ps4_nids.py` the imports, `ps4_names.py` the strings; `python3 tools/ps4/test_ps4_tools.py` for the tests). The curated name list is [ps4-names.csv](ps4-names.csv); the coded log lines and their scheme are in [lyn-log-codes.md](lyn-log-codes.md).

## 1. The verdict

**The files are a recompile of the same game, not a debug build. They carry no function symbols, no class symbols and almost no developer text of LyN's own.** What they do add is small, and most of it is confirmation.

| Hope | What is really there |
|---|---|
| "a shit load of dev asserts" | 89 `Assertion Failed` strings: **69 are Sony's EDGE animation library, 20 are the UbiServices/SimplEAL network SDK, 0 are LyN's or the game's.** LyN's own check macro has a format (`ASSERT FAILURE: %s(%s) at %s:%u`) but no call site leaves a file name or a message; only about 25 expression-like strings remain, **[I]** its stringized arguments (section 7). The Windows build has the same lack. |
| "paths" | 540 source paths in all; **4 belong to LyN** (`LyN\Contrib\K3D\...`, `LyN\Contrib\ViD\...`, `LyN\Extern\VideoPlayer\...`); 523 are UbiServices + OpenSSL, 8 EDGE, 4 Bink, 1 Sony SDK. The 4 give the real casing and layout of the tree's top (section 4). |
| "prints / coded log lines" | **3** coded lines (`[SNF]ERR1006`, `[Loading]ERR0006`, `[GRP]ERR5029`), a subset of the PC exe's 19. Of the 297 `Class::method`-shaped strings, 291 are UbiServices (`JobLogin::sendRequest`) and the other 6 are class names, 5 of them LyN's (`loading::wogLoader`, `loa::impPreload`) and 1 Sony's, not method names. |
| "names" | The LyN-owned part of the string pool is **3,305 strings; 3,267 (98.9%) are byte-identical to strings already in `ZOMBI.exe` / the DLL / `AIFunctionsMapping.txt`.** 1,772 of the 1,782 AI-table natives are there as a name table; **no native is new.** |
| prx: "3,600 class/field strings" | They are exactly the Windows DLL's: 715 `rabbids::`/`rabbids_save::`/`sharedLib::` names and 2,997 `m_` fields, **the same set, with nothing PS4-only** (the DLL has 2 `m_` names more, the prx none). The PS4 `s_nail`, `s_doorBlocker`, `CameraTracker::Interface` of the first look are in the DLL too. |
| symbols | **None.** The 747 dynamic symbols of the eboot (64 of the prx) are all *imports* of system libraries, named by NID hash; no exports; no `.symtab`; no section headers; no RTTI for the game's classes; no `.debug_*`. |

What it enables, honestly (section 9 expands): a few names the repo does not yet have and that the PC exe also has (43 of the 48 engine object types, 195 of 199 script-evaluator op names, the engine services' `Implementation` classes, the save state machine's names); the confirmation of 49 launch switches the docs already list; the casing of LyN's source tree; the coded log scheme; **29 strings only the PS4 build has**. What it does not enable: finding the function that a name belongs to, any new gamecode class, any new field, any new native.

## 2. What the files are

| | `eboot.bin` | `Rabbids.orbis.f.prx` |
|---|---|---|
| size | 18,848,047 B | 8,124,539 B |
| container | PS4 SELF, 8 segment entries | PS4 SELF, 8 segment entries |
| SELF header | version 0, mode 1, little endian, attrs 0x12, key type 0x101 | the same |
| encrypted / compressed | no (props bit 1 and 3 clear): the ELF is in the clear (a decrypted dump) | no |
| ELF | x86-64, type `ET_SCE_EXEC_ASLR` (0xfe10), entry 0xa0, 10 program headers, **0 section headers** | `ET_SCE_DYNAMIC` (0xfe18), entry 0, 9 program headers, 0 section headers |
| code + read-only data | `LOAD` R-X, 0x1090964 B (17.4 MB), vaddr 0 | `LOAD` R-X, 0x68fca4 B (6.9 MB), vaddr 0 |
| data | `LOAD` RW-, file 0x871b0, memory 0x14cdb8, vaddr 0x1094000 | `LOAD` RW-, file 0x8d820, memory 0xb2568, vaddr 0x690000 |
| SCE segments | `PROCPARAM`, `DYNAMIC` (0xbb0), `DYNLIBDATA` (880 KB: strings, symbols, relocations), `TLS` (0x70), `GNU_EH_FRAME`, `COMMENT`, `LIBVERSION`, `RELRO` | `PROCPARAM`, `DYNAMIC`, `DYNLIBDATA`, `GNU_EH_FRAME`, ... |
| module | `LyN-Standalone_f`, original file `C:/ZombiU/ZURelease/LyN-Standalone_f.elf` | `Rabbids.orbis.f`, original file `C:/ZombiU/ZURelease/AINative/bin/dll/Rabbids.orbis.f.prx` |
| needs | 39 `.prx` libraries (libc, libkernel, Fios2, Ult, Ngs2, GnmDriver_padebug, Np* services, Http, Ssl, PlayGo...) | 17 (libc, libkernel, Rtc, Net, Pad, Fios2, GnmDriver, VideoOut, AudioOut, Ngs2, SaveData...) |
| functions with unwind data (`.eh_frame_hdr`) | **45,596** | **16,085** |
| dynamic symbols | 747 entries after the null one, all imports (746 named by NID, 1 with an empty name); 0 exports | 64, all imports (libc 59, libkernel 2, libSceRtc 2); 0 exports |

How to read it [V]: `tools/ps4/ps4_self.py FILE` prints the table above. The SELF header is followed by a table of segment entries (props, offset, size); an entry whose props have bit 11 holds the bytes of the ELF program header numbered in bits 20 to 31, the others hold digests. The ELF header sits in the clear right after the table (offset 0x120 for both files). The `DYNAMIC` segment lies inside `DYNLIBDATA`; its SCE tags point into it (string table `0x61000035`, symbol table `0x61000039`, import library list `0x61000015`).

**Symbols: none.** Every dynamic symbol is `NID#libraryId#moduleId`; the NID is the first 8 bytes of SHA-1(name + a 16-byte salt), byte-reversed, in base64 (`/` as `-`). `tools/ps4/ps4_nids.py` computes it and matches candidate public names: the algorithm is confirmed by the file itself (the prx imports exactly the NIDs of `memcpy` `Q3VBxCXhUHs`, `memset` `8zTFvBIAIN8`; the eboot those of `sceKernelUsleep`, `strcmp`...). With a list of 479 public libc, POSIX and Sce names, 305 of the eboot's 746 imports and 42 of the prx's 63 resolve (libc 85 of 248, libkernel 31 of 81, libSceNet 31 of 35); 0 of the 50 `libSceGnmDriver` imports do (the GPU API's names are not in the list). These are Sony system functions, useful only to know what the port uses: the prx imports libc (59), two clock calls and two kernel calls only, **the gamecode talks to the engine through the AI function table and the C++ interfaces, exactly as the boundary doc says**; no graphics, audio or file import is in the prx.

**The game's own functions have no names**: no export, no section, no RTTI (the only typeinfo names are the C++ library's `St14error_category` and the like), no mangled `_Z...` name, no `.debug_*`. The 45,596 / 16,085 function starts are findable from the unwind table, but they carry no label, so the PS4 files cannot rename our functions or locate a native's body.

## 3. The string pool, by origin

The eboot's read-only data holds a string pool at 0xe30000 to 0xef0000 (0.75 MiB, 16,216 strings of 4 or more characters). Strings are in link order, so a source file's strings sit together. By origin:

| Region (virtual address) | Strings | What it is |
|---|---|---|
| 0xe30000 - 0xe80000 | 2,329 | Scaleform GFx runtime: ActionScript class and member names (`_xscale`, `FSCommand:showmenu`, MIME types) |
| 0xe80000 - 0xed0536 | 9,753 | UbiServices client SDK (`Job...::onHttpResponse`, REST texts), OpenSSL 1.0.1h error tables, SSL cipher names, Uplay JSON keys |
| 0xed0536 - 0xed56af | 156 | RAD Bink runtime (`Bink IO`, `BinkAsy0`, SCE_KERNEL_WB_ONION notes) |
| 0xed56af - 0xedec54 | 237 | EDGE anim asserts, Gear device names (`MemCardDevice`, `AsynchDevice`, `ZLibDevice`) |
| **0xedec54 - 0xeef363** | **3,305** | **LyN: shaders and techniques, launch switches, interfaces, natives, engine texts** |
| 0xeef363 - 0xf00000 | 436 | libjpeg messages, Jonathan Shewchuk's Triangle (navmesh builder), the rest |

So one fifth of the strings and 16% of their bytes are LyN's. The prx's pool (0x5e0000 to 0x610000, 5,184 strings) is almost entirely the reflection registry: class names and `m_` fields in registration order.

The first-look figures ("41,507 strings", "1,055 LyN-style names") presumably come from `strings` over the whole file, where code bytes pass as short strings (**[I]**; `strings -n 4` gives 106,181 lines here); the counts above are within the pool. `PREFIX_Name`-shaped strings number 3,990 in the eboot, of which 1,772 are the AI table's natives; the rest are OpenSSL (`SSL3_GET_CLIENT_HELLO`...), shader switches (`USE_SHADOW_MASK`), and the groups of section 5.

## 4. The source tree and its naming

Source paths, in the three roots the strings use:

| Root | Machine / meaning | Seen in |
|---|---|---|
| `C:\ZombiUDev\ZU_Code2012\LyN\` | the build machine of the PS4 port: `ZombiUDev`, the dev branch; `ZU_Code2012` the code of the 2012 title | EDGE, VideoPlayer and LyN-owned asserts |
| `F:\Projects\ZombiU\ZombiDev\ZU_Code2012\LyN\` | a second machine (the UbiServices SDK was compiled there) | 520 UbiServices / OpenSSL paths |
| `G:\ZOMBIU\Proj\LyN\` | the PC exe's root (older branch layout), in the Windows build | `Extern\Gear\...`, `Contrib\k3d\...` (46 paths) |
| `C:\devel\projects\bink\`, `W:\Build\J00885088\sys\sdk\target\src\gnmx\gfxcontext.cpp` | RAD's and Sony's own build trees | Bink, GnmX (third party) |

The tree under `LyN\` as far as it shows [V], with the casing of the PS4 strings (the PC exe lower-cases the same paths):

```
LyN\
  Contrib\                         LyN's own modules, one folder per module tag
    K3D\Sources\Rendering2D\VIdeoPlayer\K3D_VideoRenderer.cpp
    ViD\Sources\Common\VIdeoPlayer\VIP_VideoPlayerImpl.cpp
  Extern\                          third-party and shared libraries
    EDGE\edge_1_2_0\cell\target\{ppu,spu,windows}\src\edge\anim\edgeanim_*.cpp
    UbiServices\client-sdk\{private,public}\ubiservices\{core,services}\...  (102 folders: core\http\ps4, services\user\ps4 ...)
    UbiServices\external\dependencies\{openSSL\crypto\*,simpleEAL\implementations\simpleal\sources}
    VideoPlayer\Sources\VideoPlayer_Player.cpp, VideoPlayer_Decoder_Bink_Base.cpp
    Gear\inc\gear\<area>\...  Gear\private\src\<area>\{ms,ms_pc}\...   (from the PC exe: area = core, memory, container, string, thread, math, input, device, logging, xml, serialization, stream, pattern, compression, dbghelp, tasks, types)
  Make\Win32\                      project files (UbiServices headers are included as ..\..\Extern\UbiServices\...)
```

What this settles [V]: the module folders under `Contrib` are the module **tags in capitals as the engine's own names use them** (`K3D`, `ViD`), each with a `Sources\` folder split by area (`Rendering2D`, `Common`); the **file names are `<TAG>_<Name>.cpp`** (`K3D_VideoRenderer.cpp`, `VIP_VideoPlayerImpl.cpp` with `VIP` the video player's own 3-letter tag) while a library keeps its own word (`VideoPlayer_Player.cpp`); folder spelling is not clean (`VIdeoPlayer` with a capital `I`, the same in both modules, a typo that was copied). `ViD` is a module of its own (the world/object data side: `ViD_ENGTYPE_*`, `ViD::b_RayCast` in [../formats/world.md](../formats/world.md)); the video player's engine glue (`vip::Manager`) sits in its `Common\VIdeoPlayer` area, and the renderer half in K3D's `Rendering2D\VIdeoPlayer`.

What it does **not** settle: the tree of the rest of LyN. Only the video player appears, because only code with a check or a log in the final build leaves a path. The Just Dance 4 build (1,790 file names, plan section 3.1) remains the source for LyN's own file naming (`ACT_node_action.cpp`); this study only confirms its scheme on a second, much later LyN: `<TAG>_<snake or Pascal words>.cpp`, folders `Contrib\<TAG>\Sources\<Area>\`.

## 5. Names found, by kind

All counted in the LyN-owned part of the eboot (section 3). "In repo" = the name already occurs in `docs/`, `engine/src/`, `data/` or `tools/` (measured before this study was committed); "in PC build" = byte-identical in `ZOMBI.exe`, the DLL or `AIFunctionsMapping.txt`. The curated rows are in [ps4-names.csv](ps4-names.csv) (785 rows with offset evidence).

| Kind (`kind` in the CSV) | Rows | In repo | In PC build | What it is |
|---|---|---|---|---|
| `log-code` | 3 | 3 | 3 | [lyn-log-codes.md](lyn-log-codes.md) |
| `source-path` | 4 | 0 | 0 (the PC has them lower-cased from another root) | the LyN-owned paths of section 4 |
| `engine-type` | 48 | 5 | 48 | `ViD_ENGTYPE_*`: the engine's object/modifier types (below) |
| `interface` | 91 | 53 | 91 | `ns::Interface` and `ns::Implementation` of the engine services |
| `class` | 48 | 16 | 45 | other LyN-namespaced classes (the save state machine, `big::` file systems, tasks) |
| `launch-option` | 49 | 49 | 49 | command-line switches: `checkfpsmem`, `nosectorender`, `soundcafedsp`... all already in [../formats/engine_options.md](../formats/engine_options.md) |
| `config-key` | 47 | 25 | 47 | project option keys: `SCR_ApplyPassDT`, `K3D_DefaultFoVDegree`, `SND_Rolloff`, `SND_Clustering_*`... |
| `k3d-name` | 50 | 27 | 50 | K3D managers (`K3D_VisibilityManager`, `K3D_TextProjectorManager`), visual types (`K3D_PARticule`, `K3D_EFFects`, `K3D_TRG`, `K3D_Ocean`, `K3D_SHProbe`), material classes (`K3D_material_BasicOpaque`...) |
| `shader-file` | 39 | 28 | 39 | `.fx` files the engine loads by name (`lighting/deferredLight.fx`, `rabbids/smog.fx`) |
| `shader-tech` | 145 | 57 | 145 | `tech_*` technique names the code selects |
| `render-target` | 26 | 9 | 26 | `RenderTargetID_*` |
| `script-op` | 199 | 4 | 199 | `SCR_eval_*`: the script evaluator's operators and types (`SCR_eval_KEYWORD_floatplus`, `SCR_eval_TYPE_matrix44`) |
| `native-absent` | 10 | 10 | n/a | AI-table natives with **no** name in the PS4 table (below) |
| `ps4-only` | 22 | 0 | **0** | the strings only the PS4 build has (below) |
| `module-name`, `module-path` | 4 | 2 | | the two modules' names and original paths |

**The AI natives.** 1,772 of the 1,782 `data/abi_map.csv` names are in the eboot, in 19 contiguous groups, one per registering module and in registration order, not index order (the sequence of table indices descends 645 times). The groups, with the first and last native of each, are a map of which natives one source file registers: `IO_`...`EDITOR_` (212), `WOR_` (35), `MDF_`...`ACT_` (145), `COB_`/`DST_` (69), `DYN_` (46), `EVE_`...`OCC_` (137, covering MSSG, NET, GRID, LIG), `PAR_`...`SKL_` (65), `TBL_` (15), `TXT_`/`DIAL_` (35), `VP_`...`VIS_` (70), `ZDE_` (21), `TRG_`...`GBV_` (79), `FIR_` (34), `State_`/`SNL_` (46), `SND_` (62), `SNF_` (12), the big `DBG_`...(454, with SCR, MTH, CAM), `OBJ_` (125) and `MOTION_` (108). 57 module prefixes occur; the largest are SCR 132, OBJ 126, MTH 121, ACT 115, IO 110, MOTION 108. The 10 absent names (`COB_FollowGroundRayCastFlagSet`, `COB_NavmeshMergeChunk`, `COB_TriGetParam`, `COB_TriSetParam`, `SCR_TaskPathIDGet/Set`, `TXT_LangGet/Set`, `VIS_GeoRLIGetMeshColor/SetMeshColor`) have 0 DLL call sites in `abi_map.csv`: table slots the gamecode never calls, dropped by the PS4 build. The PS4 table has no native the PC mapping lacks.

**Engine object types** (`ViD_ENGTYPE_*`, 48, each followed in the pool by its editor label). The spelling shows the short code of a module in capitals inside the word, and the long name: `SCRipt`, `MeSSaGe` (the `MSSG_` natives), `SKeLeton`, `TeXTs` (`TXT_`), `EVEnts`, `ACTions`, `LOOkat`, `EFFects`, `DYNamic`, `OCCluder`, `TRailGenerator`, `RenDerParams`, `REPlication`, `CAMera`, `PHYsics`, `NAVigation` ("Navmesh by Pilot"), `NavmeshMOB`, `DOMinapse` ("Dominapse Graph"), `GRId`, `GRouP`, `VISual`, `VIsualFarm`, `PARticule`; and plain ones: `Flexi`, `State` ("StateMdf"), `AINATIVE`, `LensFlare`, `Projector`, `LightmapLayer`, `ShapeSpriteGen`, `StaticLightingProbe`, `SoundBank`, `SoundFx` ("Sound Area"), `SoundLinker`, `SoundPrefetch`, `GlobalGizmo`, `GZone` ("Global Zone"), `GraphicBV`, `ViewPoint`, `ZDE` ("Event Zone"), `COB` ("Colmap"), `TBL` ("Object Table"), `FIRe`, `DesignStrucT`. These are the modifier families the data's worlds use (compare the component classes of [../formats/census.md](../formats/census.md)); only 5 of the 48 are in the repo.

**Interfaces.** The engine's services are named in pairs, `ns::Interface` (what the gamecode sees) and `ns::Implementation` (the engine side): 53 `...Interface` names (37 of the 44 slot names of `data/dll_interfaces.csv` appear as such; the other 7, such as `LyNUserManagerInterface`, `mem::AllocatorInterface` and `trace::MessageBoxInterface`, are spelled differently in the pool) and 38 `...Implementation` names. The `Implementation` names are new to the repo: `savegame::SaveImplementation`, `bootEnvironment::Implementation`, `navigation::Implementation`/`EditorImplementation`, `snf::`/`snk::`/`snl::Implementation`, `slib::EngineImplementation`, `mth::RandomSeedImplementation`, `io::Implementation`, `FIRe::FIRe_Implementation`, `CameraTracker::Implementation`, `lynutils::CommandLineImplementation`, `DisplayImplementation`, `UbiServicesImplementation`, `platform::PlayerImplementation`, `blackboard::UtilsImplementation`, `loa::Implementation`, `error::Implementation`, `cfg::Implementation`, the `rendezvous::` set (11), `gamenet::`, `session::`, `leaderboard::`. These are the original names for the classes behind our boundary (`Abi/`, `LyN/<Module>`): [I] our `savegame::Files` is the original `savegame::SaveImplementation`, our `boot_environment::Implementation` and `lyn::UserManager` (`LyNUserManagerInterface`) already carry theirs.

**The save state machine** [V], named `savegame::SM_Saving`, `SM_Loading`, `SM_LoadingInPlace`, `SM_SelectingDevice`, `SM_Enumerating`, `SM_Deleting`, `SM_CommittingWork` and **`SM_Initialize`**: the last is one of the three class names the PC build does not carry (the other two are `SLib::AudioOut`, `SLib::Streaming`). Our `Files` (`engine/src/LyN/SaveGame/`) implements the same operations under `zd_` names: `zd_SaveStart` is `Saving`, `zd_LoadStart` is `Loading`, `zd_Enumerate` is `Enumerating`, `zd_Delete` is `Deleting`, `zd_CommitWork` is `CommittingWork`.

**Other engine services** (`class` rows): `big::ImplementationFileSys`, `...FileSysOpt`, `...FileSysDA`, `...LinFS`, `...LinFSDA`, `...LinFSZ`, `...LinFSZDA` and `big::Link` (the seven BIG file-system variants: plain, optimised, "DA", linear `.lin.bf`, and the compressed `.lin.bfz`; `Patch.bf` is a file name in the pool), `loa::Preloader`, `loa::impPreload`, `loa::impThreadedPreload`, `task::Scheduler`, `DiskAccess::GenericScheduler`, `com::ClassManager`, `NOT::Notifier`, `expo::DataManager`, `worldquery::objCounter`, `loading::wogLoader`, `bink::BinkPlayer`, `award::` and `presence::` tasks (platform trophies/presence: `AvatarUnlockTask`, `SetPresenceTask`). 

**Launch switches and options**: the 49 switches (`checkfpsmem`, `fpsmem`, `mempools`, `skipmips`, `shareableSaveGame`, `forceaitarget`, `shaderlog`, `nodirectXhardware`, `fullscreen`, `CPUProfiler`, `GPUProfiler`, `vsync`, `maxdtframes`, `forcedtframes`, `projectid`, `TextureCapture`, `render`, `forward`, `deferred`, `lightprepass`, `nouniverse`, `nosectorender`, `nosectoapply`, `whiteambiant`, `nocpp`, `nocrashreporter`, `soundnoengine`, `soundstub`, `soundnodata`, `nosound`, `soundxaudio2dbglog`, `soundxaudio2dbgbreak`, `soundcafedsp`, `showTPInputs`, `jobthd`, `nouplaydummy`, `uplaydummy`, `RagdollMaxCount`, `hiresshadowbuffer`, `CheckMemory`, `socketSendBufferSize`, `socketRecvBufferSize`, `nopopup`, and the build names `debug release optimized final`) are all documented already; the PS4 build keeps the whole Windows list, including the XAudio2 and "cafe" (Wii U) switches, so the switch parser was shared unchanged. There is no cvar or debug-command table in either file: the only runtime-variable names are these switches, the 47 option keys and the `ZD_`-style variables that are our own.

**Version string pieces** [V]: `LyN v%d.%d.%d`, `-pre%d`, `-beta`, ` - CL Eng %d`, ` - CL Ai %d`, ` - CL Bf %d` (changelists of the engine, the AI/gamecode and the big file) and the identifier `LYN.0000000016.0000000001.0000000000.00000000976` (LyN 16.1.0, build 976); the Windows exe has the same.

**What only the PS4 build has** (the 22 `ps4-only` rows plus 3 classes and 4 paths; 29 names in all [V]): the PS4 platform back ends `GRD_VertexBuffer_ORBIS`, `GamePadOrbis`, `fxlist_ORBIS.fxl`, `keyList_ORBIS.kl` (the PC build has `HardwareGamePad`, `FxDescription_ORBIS.fxd`, `VS_defines.txt` and `PS_defines.txt` as well, so those are not new), `TextureVolatileResource`, `SLib::AudioOut`, `SLib::Streaming`, `Asynch`, `AsynchGeneric`, `thread_condition`, the texts `GPU memory reserved: %p to %p`, `System error number %d`, `I/O Error has occurred` and `Video decoding took too long >(%dsec)`, the check macro's `ASSERT FAILURE: %s(%s) at %s:%u` (the PC build has the shorter `%s(%u) : ASSERT FAILURE: %s(%s)`), the navmesh parameter labels `CenterPt`, `AxisDir0..2`, `AxisSize0..2`, `Vector4`, `b_Create`, and the one extra save state `SM_Initialize`. Nothing here is gamecode; none changes what we reimplement.

## 6. The gamecode library (`Rabbids.orbis.f.prx`)

| | Windows DLL | PS4 prx |
|---|---|---|
| `rabbids::` + `rabbids_save::` + `sharedLib::` names (`::`-qualified, nested included) | 715 | 715 (the same set) |
| top-level classes of those | 456 | 456 |
| `m_` field names | 2,999 distinct tokens | 2,997 (all in the DLL; the DLL's extra two, `m_id` and `m_objInstance`, occur in its code text, not in the registry) |
| other registered namespaces (`ai::`, `data::`, `example::`, `test::`, `rendezvous::`, `lynutils::`, `gamenet::`, `reflx::`, `navigation::`, `snf::`...) | the same | the same |
| identifier-like strings of 5+ characters in the prx that are not in the DLL | | 7, all code bytes |

Both files hold the same registry, class for class and field for field. (The plan's numbers, 610 classes and 2,993 fields, count by another rule, so the totals differ slightly; the point is the equality.) The first-look "PS4 classes" (`rabbids::s_doorBlocker`, `ai::Model`, `CameraTracker::Interface`, `m_...`) are all in the DLL; **there is no PS4-only class, no renamed class and no old name that differs.** Where the prx's string order differs, it is only the compiler's.

For naming the PS4 file gives nothing beyond the DLL for the gamecode. Matches between PS4 strings and names we gave ourselves (checked by comparing the pool with the repo's identifiers): the engine side ones of section 5 (`savegame::SaveImplementation`, `big::Implementation*`, the `*::Implementation` services, `ViD_ENGTYPE_*` for the modifier families). For the puppet and PAF/damage systems the PS4 strings give no new original name: those names are the gamecode's, and the gamecode is the DLL.

## 7. Asserts, prints and format strings

| What | Count in the eboot | Notes |
|---|---|---|
| `Assertion Failed (expr)` with `file(line)` | 89 | 69 EDGE (`edgeanim_ppu/spu/...int.cpp`: 15 files), 20 UbiServices/SimplEAL (`ealmem.cpp`, `simpleutils.h`, `eallog.cpp`, `systemChecker.cpp`) |
| `ASSERT FAILURE: %s(%s) at %s:%u` formats | 3 | the engine's own check macro prints this; the expression strings that fill it are the Hungarian member expressions in section 5's pool (`po_New->mpt_Shapes[0].getBox()`, `pt_Sec->getAABox()`, `zde->getSphereInternal()`): they show LyN's member naming (`mo_`, `mpo_`, `mpt_`, `mt_`, `po_`, `pt_` prefixes for object/pointer/type), nothing more |
| coded log lines | 3 | [lyn-log-codes.md](lyn-log-codes.md) |
| `Class::method` strings | 297 | 291 UbiServices (`JobLogin::sendRequest`, `UserClient::createUser`...); the other 6 are class names, not methods (LyN's `slib::ai`, `worldquery::objCounter`, `loading::wogLoader`, `loa::impPreload`, `loa::impThreadedPreload`; Sony's `sce::toolkit::np`): **no `__FUNCTION__`-style print from LyN** |
| engine texts | about 150 | navmesh manager errors (`Tried to destroy NavMesh with ID %lld, but no NavMesh with that ID exists in the manager.`, `The Navmesh is outside the partionner. Please increase the world size in Pilot::NavMeshManager::Init.`, `Triangle to Avoid Not Found ...`), the video player's (`Cannot seek from frame %i to frame %i.`, `Video finished normaly: %s`), physics debug labels (`Physics Main World`, `Mesh Triangle Index %d / `) |

The EDGE assertion expressions describe the animation library's preconditions (for instance the alignment of joint arrays to 16 bytes, `frameInteger <= intraFrameCount`, `animation->offsetPackingSpecs == 0`, `numSpus <= 6`) and the names of its entry points (`edgeAnimEvaluateSingle`, `edgeAnimProcessBlendTree`, `edgeAnimProcessCommandList`, `edgeAnimPoseStackPush/Pop`, `edgeAnimSpuInitialize`). They are Sony's library, not LyN's; they can be used as a cross-check of `LyN/EdgeAnimation` (invariants only) but not as a source of LyN names.

## 8. Licensing and limits

- Names and structure only (CLAUDE.md hard rules). The PS4 files are git-ignored and are read where they lie; the tools in `tools/ps4/` never write a slice or a dump of them, and nothing in the repository derives from the bytes except plain names, counts and short evidence strings (an offset and the sentence, trimmed to 80 characters). No decompilation of the PS4 code was done or is proposed: the files have no names to decompile *to*.
- The EDGE, Bink, OpenSSL, Scaleform, UbiServices and Sony names that appear here are named only to say what the strings are; none is a candidate for our code.
- `ps4-names.csv`'s `in_windows` column is `yes` when the same bytes are in the PC build's files: such a name's register source should be `exe-string` / `dll-string`, not a PS4 one.
- Limits: the SELF is a dump (not encrypted); the files may be a different patch level than the PC build (the 10 absent natives and `SM_Initialize` suggest a later or different code branch, **[I]**); strings that the compiler pooled by suffix are not separately visible; Itanium-ABI vtables of the game's classes exist in the data but without names.

## 9. What it enables, and the proposal

### What the PS4 build gives us

1. **The coded-log scheme** ([lyn-log-codes.md](lyn-log-codes.md)): the format, the 26 tags and their casing, the code families.
2. **The real casing and shape of LyN's source tree** (section 4): `Contrib\<TAG>\Sources\<Area>\<TAG>_<Name>.cpp`; useful for the plan's target tree (cleanup-plan 5.1): keep the folder tags as the engine spells them and class files as `<Tag>_<Name>` words.
3. **Name sources for engine-level things** the PC exe also has but the repo does not use yet (sections 5, 6): the `Implementation` classes behind each engine interface, the save state machine, the BIG file-system variants, the 48 engine object types, the 199 script-evaluator op names, the shader technique and render-target names, 22 option keys.
4. **Module grouping of the natives** (which natives one source file registers), from the table's group order.
5. **29 PS4-only names** (the platform back ends): irrelevant to the macOS port.

What it does **not** give: any function name, any new gamecode class or field, any new native, any dev assert of LyN, any new log condition, a table of cvars or debug commands, or LyN file names beyond 4.

### Proposed rows for `docs/names.csv` (wave 2; not applied here)

Wave 2's register takes the PC build's spelling as the source whenever it is there, so almost no row needs a PS4 source. Proposed, each `status proposed` and to be decided with the namespace and file renames of wave 2:

| Our symbol | Original name | Source | Evidence |
|---|---|---|---|
| type `savegame::Files` (`engine/src/LyN/SaveGame/SaveImplementation.h`) | `savegame::SaveImplementation` | `exe-string` | the PC exe and the PS4 eboot (`eboot+0xeeb77b`, CSV row `savegame::SaveImplementation`) |
| `Files::zd_SaveStart`, `zd_LoadStart`, `zd_Enumerate`, `zd_Delete`, `zd_CommitWork` | the states `SM_Saving`, `SM_Loading`, `SM_Enumerating`, `SM_Deleting`, `SM_CommittingWork` (state classes, not methods: name the methods `save`, `load`, `enumerate`, `remove`, `commit` and keep the state names in the header comment) | `exe-string` | same |
| the 7 `big::Implementation*` / `Link` names | file-system classes of `LyN/BigFile` | `exe-string` | to be matched to `Archive` / `Library` / `ChunkCache` by a reviewer |
| `lyn::UserManager`, `boot_environment::Implementation`, `BootSequence` | already the original names (`LyNUserManagerInterface`, `bootEnvironment::Implementation`, `BootSequence`) | keep rows (`new_name` = `old_name`) | |
| folders `LyN/Particles` (PAR/EFF) | `K3D_PARticule`, `K3D_EFFects` are K3D visual types: `vfx` has no original name | no row | the PS4 and PC pools agree |

New `source` values for `tools/cleanup_names.py`: **`ps4-eboot`** and **`ps4-prx`**, added to `SOURCES` and to `GAME_SOURCES` (the game's own spelling: `new_name` must equal the original; an original name is never renamed). Done in this change, with `test_validator_ps4_sources` in `tools/test_cleanup_tools.py` (35 tests pass). A row uses them only for a name that **no PC-build file has**: today that is the 29 names of section 5 and none of them corresponds to a symbol of ours, so no row is proposed with these sources. The column's meaning in [facelift-tools.md](facelift-tools.md) is updated.

### Proposal for the logging layer (wave 3)

- Keep `LOG_INFO/WARN/ERROR` and add a thin `logCoded(tag, severity, code, fmt, ...)` that prints `[Tag]SEV####: text`; a `LyNLogCode` table in `Gear/` holds the original text per code. Use it only at the places where our code mirrors a condition of the PC exe (the 3 shared lines and the Windows-only `[Sound]` ones need a [V] address first); the JD4 lines are a naming sample, not a to-do list.
- Spell tags as the code does (`ConFiG`, `WORld`, `BIGfile`).

### What would be needed for more

Nothing in the PS4 files will name a function. The path to LyN's own source file names remains the Just Dance 4 build (1,790 files) and the Wii U vtable names; this study confirms their scheme and gives the casing of the top two levels.

## 10. Reproducing the numbers

```
python3 -I tools/ps4/ps4_self.py references/ZOMBIPS4/eboot.bin          # section 2
python3 -I tools/ps4/ps4_nids.py references/ZOMBIPS4/eboot.bin           # imports and resolved names
python3 -I tools/ps4/ps4_names.py survey                                 # sections 3, 5, 6, 7 (reads the Windows build too)
python3 -I tools/ps4/ps4_names.py csv --out docs/after-finishing/ps4-names.csv
python3 -I tools/ps4/ps4_names.py logs                                   # the coded-line table
```

(`--ps4-dir` and `--windows-dir` give the locations when `references/` is not under the checkout; a worktree finds the main checkout's.)
