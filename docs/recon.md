# Recon: ZOMBI (PC, Steam depot 339231)

Binary identities, the engine/gamecode ABI and archive structure. Behavioural implementation specs live in the format and gameplay guides.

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
- Sony's Edge Animation runtime, linked in: its SPU job run on the CPU (`0xC2E340`), the decoder (`0xAA3E90` and neighbours) and the blend code (`0xC34750`…). Every animation is an Edge animation (`'EA05'` inside the `.trl`) on an Edge skeleton (`'ES03'` inside the `.skn`); the format and the evaluation have to be reimplemented from the exe ([formats/animation.md](formats/animation.md)).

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

#### Natives the DLL calls that have no slot here (OT-1228)

Of the 377 natives the DLL calls (the 5,015 call sites above), **270 have a member in `Abi/AiFunctionTable.h` and an assignment in `LyN/AiNative/function_table.cpp`; 107 have neither**, so their slots are the struct's null padding: 429 call sites in 161 DLL functions. 63 of the 107 are named nowhere in `engine/src`, 44 only in comments (`OBJ_PosSet`, `MTH_VecDotProduct`, `STR_Display_W`, `OBJ_ZoomSet`...). Nothing breaks, because the table is only ever called by the gamecode, and the gamecode here is not the DLL: `engine/src/Rabbids` is a reimplementation of the DLL's classes, which does the arithmetic of those natives itself (`Gear::` vector and matrix code, the object's own methods) where the DLL's function calls the engine for it, and it never reads a slot it has no member for (a call through a null slot would crash on the first use). Some of them the engine does have on its script side, as evaluators (`LyN/Math/MathNatives.cpp`, `r.add(...)`: `MTH_VecDotProduct` `0x1FD60000`, `COLOR_GetRed` / `Green` / `Blue`...: the exe's `exe_script` column); only the DLL-facing native entry has no slot.

How this was checked [V, 2026-11-16]:
- the call sites were recomputed with `tools/abi_map.py`'s scan, extended to print each site's address and its containing function (a scratch script): 5,015 sites, and every native's count equals `dll_call_sites` in `data/abi_map.csv`;
- the 107 are exactly the natives with `dll_call_sites` above 0 whose name is not a member of `Abi/AiFunctionTable.h`; `tools/check_abi_null_slots.py` (regress `abi_null_slots`) recomputes the set, compares it with the table below, and asserts that no source line under `engine/src` outside a comment names one (so no code reads a null slot);
- the 161 calling DLL functions were matched against the addresses cited in `engine/src`: 52 are cited by their entry address in the code that mirrors them, 109 (marked `*`) are not. That says only that the citation is missing: those 109 may be mirrored inside another function's code (a small helper inlined), be developer-only (the `STR_Display_W` call of `Test_ActorsInArea` is its `m_debug` drawing, `Rabbids/Triggers/trigger_test_actors.cpp`), or be unmirrored. **Not done**: reading each of the 109 against the gamecode. That per-function pass is what remains of OT-1228 ([open-traces/a-sound-misc.md](open-traces/a-sound-misc.md)); a caller found unmirrored becomes a row of its own.

<!-- null-slot natives: the table `tools/check_abi_null_slots.py` compares -->
| native (index) | call sites | DLL functions calling it (`*`: no address citation in `engine/src`) |
|---|---:|---|
| `ACT_ItemCurTimeRatioSet` (75) | 2 | `100CA5C0`* `100CAEB0`* |
| `ACT_NodeLayerWeightSet` (122) | 4 | `102F5280`* `102F5540`* |
| `ACT_NodeMixModeSet` (146) | 1 | `102F5540`* |
| `ACT_NodeMixWeightSet` (148) | 4 | `102F5410`* `102F5540`* |
| `COLOR_Blend` (249) | 2 | `100100F0` `1008FAB0`* |
| `COLOR_GetAlpha` (250) | 3 | `1006EF80`* `1008FAB0`* `100CC8D0`* |
| `COLOR_GetBlue` (251) | 7 | `1006EF80`* `1008FAB0`* `100CC8D0`* `102794E0` `1027A270` |
| `COLOR_GetGreen` (252) | 7 | `1006EF80`* `1008FAB0`* `100CC8D0`* `102794E0` `1027A270` |
| `COLOR_GetRed` (253) | 7 | `1006EF80`* `1008FAB0`* `100CC8D0`* `102794E0` `1027A270` |
| `COLOR_SetRGBA` (254) | 1 | `1027A0C0` |
| `DST_GetFloat1` (351) | 6 | `1013E900`* `1029C800` `102B6DF0` `102B71C0`* |
| `DST_GetFloat2` (352) | 1 | `1029C800` |
| `DST_GetFloat3` (353) | 1 | `1029C800` |
| `DST_GetFloat4` (354) | 1 | `1029C800` |
| `DST_GetInt1` (356) | 2 | `1029C800` `102B6DF0` |
| `DST_GetInt2` (357) | 1 | `1029C800` |
| `DST_GetInt3` (358) | 1 | `1029C800` |
| `DST_GetInt4` (359) | 1 | `1029C800` |
| `DST_GetInt5` (360) | 1 | `1029C800` |
| `GRP_ApplySet` (518) | 1 | `10142930` |
| `GRP_ObjGetByRank` (525) | 1 | `101D8B20` |
| `GRP_ObjGetCount` (526) | 1 | `101D8B20` |
| `GRP_OwnerPosSet` (530) | 1 | `10142930` |
| `GRP_RenderSet` (532) | 1 | `10142930` |
| `GRP_SightSet` (534) | 1 | `10142930` |
| `IO_JoystickButtonJustPressed` (553) | 7 | `101CE500` `1028C220`* `1028C480`* `102D1630`* |
| `IO_JoystickStickGet` (578) | 2 | `102D0BB0`* |
| `K3D_HeightGet` (601) | 1 | `101333D0`* |
| `K3D_WidthGet` (604) | 1 | `101333D0`* |
| `LIG_ColorSet` (608) | 1 | `1013C680`* |
| `MDF_Reinit` (666) | 1 | `100219A0`* |
| `MTH_ColorCurve` (738) | 1 | `1013C680`* |
| `MTH_FloatCurveMarkerSet` (747) | 12 | `100100F0` `1008F8D0`* `1008F9B0`* `100AB270` `1013F4E0`* `1027E180`* `1027E370` `1027FB50` `10280FE0` `10282610` |
| `MTH_FloatLimit` (755) | 6 | `10113F60`* `101D0520`* |
| `MTH_FloatSign` (768) | 8 | `100EFA70` `10131FF0`* `10136CB0`* `102AEA00` |
| `MTH_FloatSqrt` (770) | 3 | `1013E090`* `101CE960`* `1028C830`* |
| `MTH_M44BankingSet` (785) | 1 | `102B4280` |
| `MTH_M44HorizonGet` (790) | 1 | `101D8B20` |
| `MTH_M44HorizonSet` (791) | 1 | `102B4280` |
| `MTH_M44SightGet` (799) | 1 | `102E3CC0`* |
| `MTH_M44SightSet` (800) | 1 | `102B4280` |
| `MTH_VecAngle` (810) | 3 | `100EE740` `1010D930`* `10131D40`* |
| `MTH_VecCrossProduct` (813) | 1 | `1013F3B0`* |
| `MTH_VecDotProduct` (815) | 10 | `100EFA70` `10136CB0`* `10138210`* `101E8BB0` `101E9F10` `10204EE0`* `1029B3D0`* `1029D780`* |
| `MTH_VecNormalize` (824) | 4 | `100EFA70` `101E21C0`* `10204EE0`* |
| `MTH_VecNullToler` (827) | 2 | `10076760` `10077E10` |
| `MTH_VecProjSegmentOnSegment` (829) | 6 | `101123E0`* `101188D0`* `1011E1B0`* |
| `MTH_VecRotate` (830) | 4 | `100C8350`* `100EE740` `100EEBC0` `1013F4E0`* |
| `MTH_VecSetNormalize` (833) | 4 | `10131AD0`* `10131FF0`* `10137310`* |
| `MTH_VecSqrDistance` (836) | 6 | `1015C840`* `1015CCD0`* `1029D640`* `1029D780`* `1029E460`* |
| `MTH_VecSqrNorm` (837) | 3 | `101378B0`* `1013E090`* `10291620`* |
| `NET_LinkCapaGet` (906) | 6 | `1029B7B0`* `1029C800` `1029D780`* `1029E460`* |
| `NET_NearestNodeOfPos` (912) | 1 | `1029FF80` |
| `NET_NextRank` (914) | 4 | `1029C800` `1029D780`* `1029E460`* |
| `NET_NextSight` (915) | 2 | `10145450`* `10145A00`* |
| `NET_NodeLinkGetCount` (920) | 8 | `1029C800` `1029D780`* `1029E460`* |
| `NET_ObjGetNode` (922) | 7 | `10021350`* `10145A00`* `1029C800` |
| `NET_ShortPath` (926) | 2 | `1029C800` `1029EDE0`* |
| `NET_ShortSetParams` (928) | 1 | `1029EDE0`* |
| `OBJ_BankingGet` (1060) | 10 | `10131AD0`* `10131D40`* `10131FF0`* `10135E20`* `101361E0`* `10137140`* `10137780`* `101378B0`* `10138060`* |
| `OBJ_ControlGet` (1067) | 1 | `1029FF80` |
| `OBJ_CustomBitsTest` (1075) | 10 | `10030670`* `10062900`* `10063250`* `10063D30`* `10064B00`* `10069040`* `10069460`* `10084C40`* `101CB810`* `1029D780`* |
| `OBJ_Dist` (1078) | 1 | `1013E7A0`* |
| `OBJ_GRPOwnerGet` (1085) | 1 | `101434C0` |
| `OBJ_HorizonGet` (1093) | 6 | `10131D40`* `101361E0`* `10136CB0`* `10138060`* `10138510`* |
| `OBJ_HorizonSet` (1095) | 6 | `100C0AF0`* |
| `OBJ_MatrixGetM44` (1107) | 1 | `10169DB0` |
| `OBJ_MatrixSetM44` (1108) | 4 | `100BFFF0`* `10193060` `101D8520` `1026AE00` |
| `OBJ_OrientTo` (1117) | 1 | `1013E7A0`* |
| `OBJ_PosSet` (1120) | 27 | `10084E20`* `100C0AF0`* `101336B0`* `10135E20`* `10137140`* `10137780`* `101378B0`* `10145A00`* `1015C840`* |
| `OBJ_RotateGlobal` (1131) | 4 | `10240C90`* `10240E40`* |
| `OBJ_RotateLocalZ` (1138) | 1 | `101CCD60`* |
| `OBJ_Rotate_FromTo` (1139) | 1 | `10187F90` |
| `OBJ_SightSet` (1155) | 3 | `10137140`* `1013F4E0`* `10145A00`* |
| `OBJ_SqrDist` (1157) | 1 | `10030E50` |
| `OBJ_ZoomSet` (1163) | 4 | `1007AEC0` `101333D0`* `10135D30`* `10137140`* |
| `PAR_ResetOldMatrix` (1207) | 2 | `1005EFA0` `10060610`* |
| `SCR_IsUnivActive` (1369) | 2 | `10123DD0` `102DDC30` |
| `SCR_string2wstring` (1441) | 1 | `1028C220`* |
| `SKL_LocalTranslationGet` (1490) | 1 | `1015B4C0`* |
| `SKL_OwnerRotationGet` (1495) | 3 | `1005EE90`* `10078E90` `1008F350`* |
| `SKL_OwnerRotationSet` (1496) | 3 | `1005EE90`* `10078E90` `1008F350`* |
| `STR_Display_W` (1586) | 57 | `100324B0` `10033070`* `10033600` `10094AC0` `101210D0`* `10123110`* `101463B0`* `1014F950`* `10285A00`* `1028B6B0` `1028C220`* `1028C480`* `1028C660`* `1028C830`* `1028C9A0`* `10292D70` `1029FF80` |
| `STR_InsFloat` (1589) | 21 | `100D2D90`* `101463B0`* `1014E5A0` `1014F950`* `10161B70` `101D0460`* `101D19F0`* `101D2280`* `101E2510`* `101E2AB0`* `101E2D30`* `102033F0`* `10285A00`* `1028B6B0` `1029FF80` `102A5370` |
| `STR_InsHexa` (1592) | 10 | `100D2D90`* `1014F950`* `10161B70` `1028B6B0` `1028C480`* `1028C830`* `1028C9A0`* |
| `STR_InsInt` (1593) | 19 | `1003A1C0` `1011D580`* `101330A0`* `1014E5A0` `1014F950`* `101E2510`* `101E2AB0`* `102A4800` `102A5370` |
| `STR_Set3D` (1600) | 1 | `1014F950`* |
| `VIS_BVMaxGet` (1688) | 4 | `10048CF0`* `100C1A50`* `10113F60`* |
| `VIS_BVMinGet` (1689) | 3 | `100C1A50`* `10113F60`* |
| `VIS_NoRenderingTimeGet` (1760) | 1 | `10032E00`* |
| `ViD_ObjCountGet` (1780) | 2 | `102A4C00` |
| `ViD_ObjGetAt` (1781) | 1 | `102A4C00` |
| `WOR_MDFGet` (1811) | 4 | `10021350`* `10145A00`* `1029C800` |
| `ZDE_FlagsSet` (1832) | 2 | `100432B0`* `100435E0`* |
| `ZDE_LocalPosSet` (1840) | 3 | `100C1680`* `1013E7A0`* |
| `ZDE_SetMinMax` (1841) | 1 | `1013E7A0`* |
| `MTH_M44TranslationGet` (1952) | 3 | `101D8520` `101D8B20` `102E3CC0`* |
| `MTH_M44TranslationSet` (1953) | 2 | `101D8520` `102B4280` |
| `ACT_NodeSpeedMixSpeedSet` (2061) | 2 | `102F5540`* |
| `CAM_ViewRatioGet` (2391) | 1 | `101333D0`* |
| `SKL_ChannelByRankGet` (2459) | 3 | `1006EF80`* `1006FA80`* |
| `OBJ_VecLocalToGlobalNoScale` (2483) | 2 | `10268100` |
| `OBJ_VecGlobalToLocalNoScale` (2484) | 2 | `10267F70` |
| `VIF_IsUsed` (2628) | 1 | `101EDF30` |
| `VIF_InstanceVisibilitySet` (2648) | 1 | `101EDF30` |
| `ACT_TreeInterfaceGet` (2710) | 5 | `102F4FA0`* `102F5540`* |
| `MATANIM_DeclareNeededMaterial` (2723) | 3 | `10279B20`* `10279F80` `1027AA50` |
<!-- end of the null-slot natives -->

- **The types the DLL pushes** [V, call sites and natives]: the AI's integers are **64-bit** (two pushes; `DYN_FlagsSet(dyn, 0x40, 0, 0, 0)` is (dyn, i64 set, i64 clear); results come back in EDX:EAX, and the DLL tests both, e.g. after `DYN_HasGroundReport`); floats are 32-bit (a float pushed; results in ST0: `MTH_FloatCurve`, `TIME_GetDT`); vectors and matrices go by pointer. Bone ids are name hashes pushed sign-extended (`0xF60647E5` as 0xFFFFFFFF:F60647E5). Natives the scanner missed, from their registrations: `SKL_GlobalGet` 0x7158E0, `SKL_OwnerGet` 0x719480 (0x713190), `DYN_WallCosAngleSet` 0x7B5510 (0x7B7130), `IO_KeyboardKeyPressed` 0x6BDD80 (0x6C2D50).

### The start and the interfaces [V]
- The exe loads each AI library in 0x61F240 ("Loading dynamic libraries [ai::Manager::LoadContext::firstTime]"), naming the export `"%s_Library_start"` and the library `"%s::Library"` (0x61DC20): `rabbids_Library_start`, `rabbids::Library`.
- `rabbids_Library_start(unused, ctx)` (0x1000C320, cdecl, returns 0): `ctx+0` is the registry (kept in 0x1039A0C4); for each name it calls the registry's vt+0x20 and keeps `[[result]+0xC]`; `ctx+8` is kept in 0x10356328 (the library argument of every class registration); at the end it writes its own descriptor 0x1039A0A8 to `ctx+4`, takes the AI function table from `ai::EngineInterface` vt+0xC into 0x1035C308, and runs 0x102FDE30 (fills the random table 0x10397CA0) and 0x102FDE80. The globals: `ai::EngineInterface` 0x1035C2E4, `physics::Interface` 0x1039A0B8, `big::Interface` 0x1035C2F4, `reflx::ClassRegistratorInterface` 0x1035C2F8, `reflx::IdentifiableServicesInterface` 0x1035C2E8, `io::Interface` 0x1035C2FC, `slib::ai` 0x1039A0DC, `lynutils::DisplayInterface` 0x10397C8C (the rest in the same function).
- **Classes** register with `reflx::ClassRegistratorInterface`: vt+0x1C(hash) asks whether the class is registered, vt+0x24(library, hash, name, size, 0x1C, constructor, 0x10034EF0, field descriptors, fn) registers it; the fields follow (name, offset, type; 0x100D78D0 and siblings). PlayableActor 0x100E88A0 (hash 0x6AFBA810, 0x1038 bytes), HumanPuppetFPS 0x1007BC20, CAM_PlayableActorCamera 0x10195CD0, CharactersCyclingManager 0x102BD9F0 (0x83AC1D0B, 0x100), PlayerManager 0x102DE340 (0xA6D45444, 0x11F0). So the engine holds the class and field tables and applies an object's `.reflx` into the instance itself; the DLL computes the name hashes (0x1000B040, 2,260 callers).
- **`ai::EngineInterface`**: vt+0xC the table; vt+0x2C an AI modifier's instance (`ai::Model`); vt+0x20(class, hash) a class's callback by name hash; vt+0x48(modifier, id, aiModifier, class, callback) hooks a callback onto a modifier (0x1000B2E0 hooks the puppet's `Callback_Action_AfterApply` onto its action kit with id 0x2FFFF). `ai::Model`'s vt+0x1C is the update with dt (0x10251910 calls vt+0x48, +0x4C, +0x50 with it); vt+0x14 the init.
- **Objects** are the engine's C++ objects (vtable 0xC94070); besides the table the DLL calls vt+0x18 (the position), vt+0x24 / +0x2C (the rotation rows), vt+0x3C / +0x40 (the matrix get and set, as `OBJ_MatrixGetM44` / `SetM44`), vt+0x80 (duplicate), vt+0xA0 (0x631CF0: copy another object's modifier of a class and ID, found by 0x633930, into the list at a position), vt+0xB0. `OBJ_MDFGet(obj, type, index)` (0x754850 → 0x633A10) counts the modifiers of a class; a modifier's class and ID come from its file's header (0x6ECC80: `mu16_MDF_Version`, `mu32_Flags`, `u16Type`, `mu16_ID`).
- **Files**: the DLL makes one call through `big::Interface` (vt+0x34, from 0x10301A30, called by 0x102A2B10) and reads no file through it; its reflection data is applied by the engine (above). `io::Interface` vt+0xA0 gives the pad's buttons to the key test 0x10001A80, which reads the keyboard and mouse through `IO_KeyboardKeyPressed` / `IO_MouseButtonPressed` (a slot's key from 0x10001710; Tab is ignored while a Shift is held, and only while the game's window is active, `lynutils::DisplayInterface` vt+0x44).
- **An AI instance's life cycle** [V]: an object's re-init (`0x632250`, run by `0x632560` over the objects `0x6306C0` queued [I: when a world loads]) calls each modifier's vt+`0x1C`; the AI modifier's (`0x7032B0`) serialises its data into the instance (`0x704790` [I]), calls the instance's **vt+`0x10`** (the reset) and arms vt+`0x18` for its first apply (`0x702FA0`). Doors need their vt+`0x10` before their vt+`0x14` ([gpe/doors.md](gpe/doors.md) 4).
- **More object methods** [V]: vt+`0x24`, +`0x2C` and +`0x34` return the transform's X, Y (sight) and Z rows (`0x7107E0`, `0x710970`, `0x710780`: the block at `+0x74`, + `0x40` / `0x50` / `0x60`). `OBJ_PosInitGet` / `OBJ_SightInitGet` / `OBJ_BankingInitGet` (1119 / 1154 / 1061) read the initial transform copy objects with control flag `0x80` keep.
- **`snf::Interface`** (DLL global `0x1039A120`, exe vtable `0xC90010`) [V]: vt+`0x28`(field, layer, point, 1.0) (`0x6DD8F0`) finds the layer's bind whose door shape holds the point (−1 none); vt+`0x1C`(field, layer, bind, level) (`0x779A90`) sets that bind's open level (`+0x60`, 0..1), which the door progression reads (`0x84C080`). Doors drive it ([gpe/doors.md](gpe/doors.md) 9.2).
- **`FIRe::FIRe_Interface`** (DLL global `0x10397C80`, exe vtable `0xC9D7C8`) [V]: the HUD, menus and GamePad screens are Flash 8 movies (`.feu`) played by FIRe, the exe's Flash player; the DLL drives them from 1,088 places, 462 of them vt+`0xC`, an event (player, `L"…Event"`, count, wide-string arguments) to a player's movie, whose ActionScript reacts ([formats/fire.md](formats/fire.md)).
- **`navigation::Interface`** (DLL global `0x1039A0BC`, exe `navigation::Implementation`: constructor `0xB99A30`, vtable `0xD1242C`) [V]: the zombies' pathfinding, over **Pilot** 3.18.01 (navigation middleware linked into the exe). The DLL calls vt+`0xC` (a new path object: vt+8 computes a request **synchronously**, A* on the navmesh's triangles; vt+`0x18` length, vt+`0x20` / +`0x24` / +`0x2C` points, vt+`0x30` projection), vt+`0x10` / +`0x18` (create / remove a link), +`0x1C` (a link's info), +`0x20` (enable), +`0x28` / +`0x2C` (a link's state bits), +`0x34` (the next link id), nothing else. The navmeshes are world modifiers (`.nav`, [formats/nav.md](formats/nav.md)), Pilot's locate, A* and corners its section 3 (the engine's: `engine/src/LyN/NavigationModifier`, `navigation`, `pilot`); the gamecode's side is [gameplay/zombies.md](gameplay/zombies.md) 6.
- **Damage between actors stays in the gamecode** [V]: a "paf" message (`0x10010780`, `0x58` bytes: type, direction, damage, impulse, position, weapon type, sender, body parts) goes to the listeners of the target's rank-0 modifier, the Actor's `Callback_Paf`; no engine function is involved ([gameplay/melee.md](gameplay/melee.md) 5.2).
- **`ACT_KitMerge`** (ABI 95) is exe `0x7FBC10` (script wrapper `0x7FB6B0`) → `0x8062D0` [V]; `abi_map.csv` has it since 2026-11-11 (the registration scan now reads 8-bit frame offsets: 161 more rows filled, 10 stay empty because the exe doesn't register them).
- **MOTION through `physics::Interface`** [V]: vt+`0x2C`(an `.mtn` modifier) gives its entity (vtable `0xCA22A8`: vt+`0x24` the body count, vt+`0x28`(i) a body); a body wrapper's (vtable `0xCA2038`) vt+`0xAC`(on) calls each shape's vt+`0x68` (`0x728D40`).
- **Animation** [V]: the `ACT_*` natives take the action kit component and 64-bit node handles (a node's address: the puppet keeps its root action node's at `+0x110`/`+0x114`; 0 means the component's own tree); `ACT_TreeGet` returns an item's tree, whose variables `ACT_TreeVarFloatSet` sets by key. The puppet asks for actions by number, or by generic id through its own map (`0x100D14C0`), and sets its blend weights every frame ([formats/animation.md](formats/animation.md) 5).

## Data

- 531 `.bfz` archives: 22.6 GB packed, 28.9 GB unpacked, 326,258 files, 972 worlds (`.wor`).
- Container format is fully documented in `tools/zombi/bfz.py` (magic `ABE`, file/name/folder/chunk tables, LZO1X chunks of 512 KB).
- **Every file has a unique 32-bit key**, in the file table field ZOMBI-Manager skipped. Keys are what files use to reference each other. What ZOMBI-Manager called "key" is just a previous-file index.
- 213,235 distinct keys across 326,258 entries. 32,017 keys appear in several archives, always as the same file (same name and size), because shared assets get packed into multiple archives.
- **Names aren't unique:** 20,565 names map to more than one key (localized voice lines, duplicated models, etc.). Never resolve by name.
- The chunk table is a chain of blocks: header field 0x20 is the number of blocks (`0xC1BCE0`; the file and folder tables' counts are 0x18 and 0x1C, 1 everywhere). 18 archives have two chunk blocks, the second (linked from the first block's header) mapping one file each: five textures, four sounds and the `.nav` of four mission worlds (`ADD11DFE`, `ADD11FC1`, `ADD120F7`, `DAD00B9D`). Both readers follow the chain, and every file of every archive reads.
- Wor archives are named `Wor_<KEY>_<part>.lin.bfz`, where KEY is the world key from the build log ("Wor Descriptors.txt" in ZOMBI-Manager). All 486 Wor archive keys appear in that log. Maps are split into layers: `_LA` level art/geometry, `_LD` level design, `_LGT` lighting, `_SND` sound, `_VFX` effects, plus `_Common`.
- Most common types: `.tex` 59k, `.tdt` 43k, `.obj` 42k, `.vii` 28k, `.son` 27k, `.mta`/`.mtn` 19k, `.geo` 17k, `.mat` 9k, `.set` 9k, `.ai` 8.2k, `.reflx` 8.2k.

## Tooling

`tools/abi_map.py` reconstructs the registration map, `tools/abi_table.py --coverage` reports implemented
DLL-facing calls, and `tools/ghidra/` applies names to the reference binaries. Reflection and AI instance
binding are documented in [formats/reflection.md](formats/reflection.md); SCR/Ai2Cpp behaviour is covered
in [gameplay/flow/scripts.md](gameplay/flow/scripts.md). Archive reading is implemented in `big/` and
`tools/zombi/bfz.py`; repacking is outside the runtime.

## Just Dance 4 Wii ELF

`LynWiiRetail.elf` shipped in Just Dance 4 (Wii) unstripped. It has 29,726 named functions, full relocations and a little DWARF. It's an older LyN branch: same C-style modules (`OBJ_`, `WOR_`, `VIS_`, `COB_`, `SCR_`…) and the same K3D renderer classes (`K3D_visual`, `K3D_geometric`, `K3D_material`, `K3D_VisualInstance`…). Its serializer differs from ZOMBI's (no `big::RefSerializer`), so it's a source of **names and structure**, not byte layouts. It may also contain Just Dance-specific code. It lives in `references/JD4/` (git-ignored). Names we borrow from it are recorded in `docs/names.csv` (source `lyn-jd4`), since they're matched by hand; they carry no prefix (the Ghidra database's names for the exe's functions still start with `zd_`).
