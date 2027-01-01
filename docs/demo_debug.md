# What the ZombiU demo (Wii U, Japan) says about the developers' tools

The maintainer added the Japanese demo of ZombiU (title `0005000210112301`, `WUP-T-AZUJ`) next to the Wii U release already in `references/`. This document is what a search of the demo for **debug, development and test leftovers** found, compared with the PC build ([debug_features.md](debug_features.md)) and with the Wii U release build ([wiiu_debug.md](wiiu_debug.md), [wiiu_map.md](wiiu_map.md)). Marks: **[V]** verified in the files (headless Ghidra 11.4.2 over a **fresh** project of the demo's binaries, Python scans of the raw code and data, read-only queries of the PC binaries, 2026-11-12), **[X]** matched by structure, **[I]** inferred. Confidence is stated per finding. Nothing here changes the game; no game bytes are in the repo.

## 0. Summary

1. **The demo is not earlier than the release build we have, it is later.** Its exe says `Nov 23 2012 19:25:19` and was built from a branch called `ZombiU_Demo` (`d:/Perforce/LyN/LynSources/ZombiU_Demo/production/LyN/...`); the release build says `Oct 11 2012 18:57:39` (`d:/Perforce/LyN/...`). The demo's data was binarized on 2012-12-18, the release data on 2012-10-11. It is a fork of the same engine and gamecode with about 7 % of the instructions different, a newer SDK (more imports), and a different set of levels (the Official Demo's nursery and safe house, the `Demo_Finale` cinematic, the ESRB / PEGI ratings screens).
2. **The demo adds no debug tool.** Every debug item the PC and the release build have is there in the same state: the printer pointer is never set, nothing posts game flow event `0xE`, the 227 debug natives are still bare `blr`, `AIFunctionsMapping.txt` is byte-identical to the release's (and to `data/abi_map.csv`'s), the Universe's cheat and debug bytes are never set, the exe's switches are the same, the pause menus, Debug pages and Cheat page are the same code. The previous quick string diff ("`rabbids::AutoTestPathNode`, `m_DebugBind_Index`, 'God Mode' only in the demo") was an artefact: the reflection strings are stored with preceding binary bytes, so the same name differs as a string; with the bytes stripped, all three are in the demo, the release and the PC gamecode.
3. **What the demo does reveal is the printer itself, in the exe.** `ZOMBI.exe` (and both Wii U exes) contain a complete on-screen text printer that nobody calls from the shipped gamecode: a built-in 256 x 256 bitmap font, a glyph-quad shader (`tech_debug_text`, `system/system.fx`), a printf-style front end `0x005B33D0` whose arguments are the DLL's printer call's (x, y, a mode that is 0 at every DLL call, foreground, background, format), a queue, and a flush every frame at the end of the scene. Section 3 gives the addresses, the font's metrics and the layout rules (fractions of the render size, 7 x 14 pixel glyphs). The printer's earlier "font, glyph size, alignment unrecoverable" ([wiiu_debug.md](wiiu_debug.md) 9, [debug_features.md](debug_features.md) 9) is wrong: they are in the exe.
4. **AutoTest is data only**: a 21-node chain (`NET_NightmareAutotest.net`, 21 `AutoTestPathNode` objects) in `Nightmare_AutoTest.wor`, which is in the PC data and the release data, **not in the demo**. No function of the DLL or the exe uses the class (the demo's reflection definition of the class is even emptied), so it can't be run faithfully (section 4).
5. **The data side is the same too**: 99.7 % of the demo's 54,072 resource keys are in the release's, 95 % in the PC's; only 161 keys are demo-only (the demo levels and screens). No new test, debug or cheat resource, no cheat flag set by any data; the demo's levels start from the developers' **fake save** (`MapOverwriter.m_HasFakeSave`), which is how the demo bypasses the profile.
6. **The shipped developer toolchain** (`glsl/`, `hio_server.exe`, the shader sources, `Cache/*GX2*`) is the Wii U shader pipeline (HLSL to GLSL to GX2 shader binary) and a host-IO file/command server; neither is a game debug tool, and the exes have no code or string that calls them. Section 6 documents the pipeline for our shader work.

| Question | Answer | Confidence |
|---|---|---|
| Is the text printer provider set in the demo? | No: the demo gamecode's printer global `0x10091B00` is read by the same 27 functions (33 loads) and written nowhere | high |
| Who posts game flow event `0xE` in the demo? | Nobody in the DLL: the two literal `14` posts in the queued post function are the Debug pages' own "back" (`0x022C8310`, `0x022C87FC`), the five at-once ones post to characters' own machines | high for the DLL, the exe side is not exhaustively excluded (as in the release) |
| Natives that exist only in the demo? | None: the AI table is identical; the 227 stubs (the PC's 204 + 23) are stubs | high |
| New command-line switches? | None; `/noonline` of the demo's `Cafe_CommandLine.txt` is **not a switch of either exe** (no such string) | high |
| Universe cheat / debug bytes set? | Only `m_DebugMode_DisplayedMapping = 0xFF` in the instance (all three builds); the constructor is identical | high |
| AutoTest in the demo? | Class registered, definition emptied, no map, no code | high |
| Debug renderers? | The same stubs; the debug / editor / picking `.fx` exist (PC ships the identical sources); only `debug_Rendering` and `rendertargetdebug` have compiled GX2 variants | high |

## 1. The demo

`references/ZombiU [Demo] [0005000210112301]/`:

| Path | What it is |
|---|---|
| `code/LyN-Standalone_f.rpx` (6.6 MB), `Rabbids_cafe_f.rpl` (4.7 MB) | the Wii U exe and gamecode, **final** builds (`_f`); the symbol table is **stripped** (40 symbols; the release keeps 52,000 function starts without names), hence the smaller files. `.text`: exe `0x00A9854C` bytes (release `0x00A9581C`), gamecode `0x007F9768` (release `0x007F5834`) |
| `code/app.xml`, `cos.xml`, `meta/meta.xml` | SDK 20806, `WUP-T-AZUJ`, region 1 (Japan), `drc_use` 2, `network_use` 0 |
| `content/lynfsatest/Cafe_CommandLine.txt` | `/linfszda BinCafe /projectid:Rabbids /Region:JP /vsync:2 /noonline` (the release: `/Region:US /vsync:2`) |
| `content/lynfsatest/BinCafe/` | 101 files: `Gen_Common`, `Mip0_Common`, `SndStream_Common`, `Video_Common`, 91 `Wor_*.lin.bfz`, `SoundHeaders.bin`, `data.inf` (`ZOMBIU_DEMO`, `50D03DD7`, `RunTimeData`), four `Binarize*.txt` logs |
| `content/lynfsatest/Shaders/`, `Cache/`, `glsl/`, `hio_server.exe`, `Zombification/F2DFILE.BIN`, `AIFunctionsMapping.txt` | section 6 |
| `content/assets/`, `devmenu/`, `acp/` | the Cafe SDK's sample assets (teapot, elephant, a Yoshi texture, `demoFont.gsh`) and scripts (`devmenu/init.scp` is the SDK's `sysmenuD` start script); the game never refers to them |
| `meta/Manual.bfma` | a SARC of the Japanese e-manual (`JPN_ja_texture.arc`, `JPN_ja_index.arc`, `BfmaInfo.xml`...): not development content |

The release's `lynfsatest` (`references/ZombiU/`) holds the same `Shaders`, `Cache`, `Zombification` and `AIFunctionsMapping.txt` (the `Shaders` are the demo's, copied there; `FxDescription_GX2.fxd` and `F2DFILE.BIN` are byte-identical, `fxlist_GX2.fxl` differs by 7,708 bytes).

**Build information** [V strings]: exe `Nov 23 2012 19:25:19`, build id `LYN.0000000016.0000000000.0000000000.0000000000` (the release: `LYN.0000000015.0000000000.0000000001.0000175530`), sources `LynSources/ZombiU_Demo/production/LyN/...`, video player from `g:\Lyn\LynSources\LyN_Gen3\...` (the release: `g:\LyNFreaks\LynSources\...`). The demo links 56 more `coreinit` functions, 5 more `gx2`, 5 `vpad`, 3 `padscore`, 2 `nsysnet`, 6 `nn_save`, 7 `nn_act`, 6 `nn_fp`, 7 `nn_ac` than the release (the counts and the CRCs of the import tables differ; the names are in the stripped symbol table): a newer Cafe SDK.

## 2. The code

### 2.1 How the stripped binaries were compared

[tools/wiiu_diff.py](../tools/wiiu_diff.py) (new): `starts` derives function starts without symbols (`bl` targets, pointers in data, `lis` + `addi` pairs, `stwu` + `mflr` prologues): on the release gamecode, where the real list is known, 66.4 % recall at 99.8 % precision, and `tools/ghidra/WiiuServer.java` now has `/mkfunc` (and `/decompile`, `/disasm` create a function on demand) for the rest; `align` matches the two builds' `.text` section after masking every address immediate (the `bl` / `b` target, the 16-bit parts of a `lis` + D-form pair), by unique 8-instruction anchors and a longest increasing subsequence; `map` translates an address of the release into the demo's. The export `rabbids_Library_start` (release `0x02008620`) lands on the demo's export `0x020086F8`, which validates it.

Result [V]:

| | instructions (release / demo) | matched in 8,062 equal runs | differing |
|---|---|---|---|
| gamecode | 2,086,413 / 2,090,458 | 1,706,634 (81.8 %) | 8,057 regions: **66,293 instructions** changed inside same-length regions (a constant, a field offset, a register), **529 regions** with a different length (73,000 release / 77,000 demo instructions); about 6.7 % of the code |
| exe | 2,774,535 / 2,777,427 | 2,492,846 (89.8 %) | 8,297 regions, 281,691 / 284,582 instructions |

None of the differing regions refers to a string the release does not have: the strings referenced from the regions are reflection field names of the same classes (the class definitions list their fields in another order or with other defaults), the main menu and game flow (`0x02418524` +2,483 instructions: the demo's flow, `START DEMO`, the end-of-demo screens) and tuning. [V] The demo's game flow machine posts events up to `0x22` (the release `0x21`): one more state; not examined.

### 2.2 Same as the release, checked one by one

- **The printer provider (`DAT_10397C88` on PC, `0x100917DC` release, `0x10091B00` demo)** [V]: found by position, between `FIRe::FIRe_Interface` (`0x10091AFC`) and `lynutils::DisplayInterface` (`0x10091B04`) in `rabbids_Library_start` (the 40 interface globals of the demo's table agree with the release's by name and order). 33 loads (`lwz`), 27 functions (`0x0206D868`, `0x02246C5C`, `0x022C6F00`, `0x022C74C4`, `0x022C7678`, `0x022C788C`..`0x022C8080`, `0x022CB168`, `0x022CB528`, `0x022CB6DC`, `0x022CB7C0`, `0x022CD774`, `0x022CDBC8`, `0x022CDEB4`, `0x022ED07C`, `0x02334FE4`, `0x024069F0`, `0x024071B4`, `0x024083E4`, `0x0242D1AC`, `0x024307F8`, `0x02430948`, `0x026B39BC`, `0x02750F94`), no store, no data pointer. The exe registers no object with a printer (its import and interface tables are the release's). **Not set in the demo either.**
- **Event `0xE`** [V, `tools` scan]: callers of the game flow's post functions (release `0x0202113C` queued and `0x0202104C` at once = demo `0x02021204` and `0x02021114`). Queued: 160 callers in the release, 166 in the demo; literal events 5..33 in the release, 5..34 in the demo; the literal `14` is posted at two places in both, the Debug pages' "back" handlers (release `0x022C7320`, `0x022C780C` = demo `0x022C8310`, `0x022C87FC`), on the page's own machine. At once: 204 callers in both; literal `14` at five places in both (demo `0x020C8ED4`, `0x020CC128`, `0x021EF500`, `0x0224853C`, `0x025F2E50`), characters' own machines. The new queued literals of the demo are menu events 18, 24, 25, 29, 34 (the demo's flow). **Nobody posts `0xE` to the game flow.**
- **The 204 + 23 stub natives**: all 227 release stubs translate to the demo (the exe aligns), and each is a bare `blr` there. Of the 1,772 AI table entries that have a Wii U native, 1,763 translate; the other nine lie in differing regions (`ACT_Node*`, `OBJ_ChildrenGet`, `SCR_MainActorGet`, `SNF_OcclusionUpdatePeriodGet`, `WOR_RenderParamWorldChange`, `LIG_SetViewportVisibility`) and none is a debug native. `DBG_*`, `RDP_DisplayDebugInfo`, `PHOTO_Dump`, `EVE_Skip`, `TIME_SetForceDT`, `EDITOR_*`, `PPF_GraphDisplay`: stubs. No native "becomes real" in the demo.
- **`AIFunctionsMapping.txt`**: byte-identical to the release's (1,787 lines).
- **The Universe**: the constructor (release `0x023E72A0`, demo `0x023E8D24`, object size `0xDE8` in both) writes the same bytes; `+0xDE3` (the map launcher, PC `+0x113A`) is 0 and written nowhere else; `+0xDE2` = Japan (region 2). The instance (`rabbids_Universe.reflx` key `2DD0068A`, 12,582 bytes, identical in the demo and the release) holds one debug field, `m_DebugMode_DisplayedMapping = 0xFF`, as on PC. The PC constructor (`0x1018F370`) stores the dword `0x01000100` at `+0x1081`, which sets `m_DebugMode_HudDisplay` (`+0x1082`) and `m_DebugMode_AllowBonus` (`+0x1084`) to **1** before the instance is applied; the Wii U constructors store the same (`+0xD6E = 1`): check that our start state matches (debug_features.md lists both as off).
- **Switches** [V strings]: the exe's switch strings are the release's (`/linfszda`, `/Region`, `/vsync`, `/projectid`, `/nocpp`, `/nouniverse`, `/wifiKey`, `/wifiSSID`, `/wifiPrivacy`, `/lang`, `/forceaitarget`, `/shaderlog`, `/CPUProfiler`, `/GPUProfiler`, `/fpsmem`, `/showTPInputs`, `/RagdollMaxCount`, `/nosound`, `/soundstub`, `/cfg-define`, `/jobthd`, `/LimitFrame`); the default line `0x10000280` still ends `/aicmd[MAPLAUNCHER]` and no code reads `aicmd`. The demo's `Cafe_CommandLine.txt` adds **`/noonline`**: there is no such string in the demo, release or PC exe, so the parser ignores it (an unknown word); its intent (the demo does not start the online services: `network_use` 0 in `meta.xml`) is a developer note, not a debug tool.
- **Strings of the gamecode**: all of `Start AutoTest (unavailable)`, `God Mode`, `Fly Mode (with LB + RB)`, `MAP LAUNCHER`, `m_DebugBind_Index`, `rabbids::AutoTestPathNode`, the Wii U-only developer texts (`BAT: %f`, `HEALTH : %d / %d`, `Starting Network`, `FUCK YOU !`, `COMMON THIS IS BULLSHIT !`) are in the demo and the release (the PC DLL has only the first five).
- **Debug / developer code in the demo's own extra regions**: none found by the strings they reference (section 2.1).

## 3. The text printer, found in the exe

The DLL's printer call (this, x, y, 0, ARGB, 0, text) has a counterpart in the PC exe [V, GhidraMCP read-only, `ZOMBI.exe`]:

| What | PC address | Detail |
|---|---|---|
| the exe's own vararg wrapper | `0x004C3380` | in a vtable at `0x00C69B08` (slot `+0x40`; the same entry is also `+0x18` of a vtable that would start at `0x00C69B30`, the offset the DLL uses on its printer pointer; no constructor writes `0x00C69B30`). Cdecl, `this` is the first stack slot and ignored: `[+0xC]` float x, `[+0x10]` float y, `[+0x14]` foreground dword, `[+0x18]` background dword, `[+0x1C]` the format, varargs from `[+0x20]`. It re-packs both colours byte by byte (ARGB to the vertex byte order), pushes a constant **mode 0** and calls `0x005B33D0` with the singleton `DAT_00D9B63C`. **One slot short of the DLL's printer call** (x, y, *a 0*, ARGB, 0, text): the DLL's call has the mode argument that this wrapper fixes at 0, so the provider the DLL expected is a sibling of this wrapper that passes the mode through [I]; which class that was is not settled |
| `vsnprintf` front end | `0x005B33D0` | `RET 0x1C`: (x, y, **mode**, foreground, background, format, `va_list`); formats into 2,047 bytes, calls the enqueue with `mode` as its last argument. **The DLL's call maps onto it one to one** (x, y, flags 0, ARGB, 0, text) |
| enqueue | `0x005B2220` | under the singleton's mutex (`+0x1060`), if enabled (`+8`, set to 1 by the constructor `0x005B2090`): copies at most 0x3F1 characters into a record of `0x40C` bytes (colours, x, y, length, `mode == 1` as a "timed" flag, a timestamp from `0x005B2A00` for a timed one, the text) and pushes it (`0x005B3390`) |
| flush | `0x005B17C0`, called by `0x005A9610` | **every frame at the end of the scene** (`0x005A9610` is `flush; device->EndScene()`): sets the render size (`DAT_00D9B4C4 + 0x6C70 / 0x6C74`), a projection `2/W`, `2/H`, builds the glyph quads (`0x005B2A80`) and draws them with the techniques below |
| font and technique set up | `0x005B2FC0`, `0x005B2330` | `0x005B2330` fills a 256 x 256 8-bit texture from the exe's `.rdata` (image at `0x00C79098`, 256 rows of 256 bytes) and a table of 256 glyph rectangles (`0x00C78098`, 16 bytes each: u0, v0, u1, v1 as floats); `0x005B2FC0` creates the vertex buffers (0x40 x 0x10300 bytes) and selects `system\system.fx` **`tech_debug_text`** |

**The font** [V, rendered to an image in scratch]: a monospace Windows-1252 bitmap font, 32 columns x 8 rows of 8 x 15 cells in the atlas, **glyph rectangles 7 x 14 pixels** (u: 0.02734 = 7/256, v: 0.05469 = 14/256); glyph `c` is entry `c` (so ASCII and Latin-1 accents; entries below `0x20` are blank). The same image and table are in the Wii U exes (`.rodata` `0x1002F9A4` / `0x1002E9A4` in the demo, `0x1002F95C` / `0x1002E95C` in the release, byte-identical to the PC's after the table's floats are swapped), and the constructor in the demo is `0x0223C564`.

**The layout** (the quad builder `0x005B2A80`, [V] read from the decompilation; the coordinate semantics follow from it and from the DLL's call sites, **[I]** where marked):

- x position in pixels: `(int)(W * x)`, W the render width: **x is a fraction of the width** (the DLL passes 0..1) [V]. y: `(int)((1.0 - (y + 0.025)) * H)` from the bottom: **y is a fraction of the height from the top, the line sits 0.025 H lower** [V].
- The advance of a character is `(u1 - u0) * 256 / scale` = **7 pixels** (the table's own widths, all 7), `scale` the singleton's `+4` (1.0 from the constructor `0x005B2090`); a new line moves down by `(v1 - v0)` of the glyph `A` times 256 = **14 pixels**; `\n` returns to the record's x; `\t` goes to the next multiple of `7 * 8` = 56 pixels; characters below `0x20` draw nothing [V].
- The vertex has two colours (foreground and background) and the pixel shader is `lerp(background, foreground, font.a)` (`system.fx`, `debugText_VS` / `debugText_PS`): the background colour the DLL passes is 0 (transparent black), so there is no box and no shadow [V]. The vertex carries 2D position, `COLOR0` and `COLOR1` (bytes, the order the wrapper re-packs into), `TEXCOORD0`; the blend states are those set in `0x005B2FC0` (not decoded: [I] alpha blend, source alpha / inverse source alpha) [I].
- A "timed" record (`mode` 1) is positioned with the clock (`y = +0x80C * y + the record's timestamp`: a scrolling message list) and kept across frames; every DLL printer call passes mode 0, so every DLL line is drawn for one frame [V for the 0, I for the lifetime].

What this changes for the implementation plan (section 8): the printer's size is **14 pixels of height at any resolution**, i.e. about 77 lines on a 1080-pixel screen, not 47; the glyphs are the exe's own font (read at run time from the user's `ZOMBI.exe`, never copied into the repo); the left edge is the text's x (no centring: nothing in the exe centres), so the DLL's "title at 0.5" is left-aligned at half the width [I, the exe has no centring code in this path]. `docs/debug_features.md` currently centres titles and uses a size of our own: both would change if the maintainer wants the original look.

## 4. AutoTest

- **Data** [V]: `Nightmare_AutoTest.wor` (key `ADD1D786`; `/07 Levels/LABO/MAPS_AutoTest/Nightmare_AutoTest/Nightmare_AutoTest.wor` in the release's binarizer log) holds `NET_NightmareAutotest.net` (a NET of **21 nodes**, a chain by key `ADD1E436`.. in node order 0..20) and 21 instances of `rabbids::AutoTestPathNode` (`NET_NightmareAutotest__000..020`, each an `.obj`, an `.ai` and a `.reflx`): nothing else (no geometry, no light, no script). It is in the PC data (`Wor_ADD1D786_0`) and the release data (`Wor_ADD1D786`), **not in the demo** (no `LABO` map in the demo's log, no `AutoTest` resource in its census). No `.wog` of the three census lists names it: it is binarized as a dependency of a level list that is not in the data.
- **The class** [V]: `rabbids::AutoTestPathNode` derives from `ai::Model` and has six fields (default values: two bytes 0, a float 1.0, a byte 0, a key `0xFFFFFFFF`, a float 0.0; the names are hashes not present in the binaries: `F6646F93`, `DFF2CD6B`, `8A86A7CC`, `89E1CD3D`, `2D7D0FCB`, `CC43D33B`); the 21 instances set a float to 10.0 (a dwell time of 10 s [I]), two bytes to 1, and node 0 one more byte. In the **demo** `rabbids_AutoTestPathNode.rflxi` is 32 bytes (the header only; 167 in the release and the PC): it is one of **25 class definitions emptied** against the release (the demo has 74 definitions of 32 bytes; 49 are empty in the release too). The emptied ones are classes with no instance in the demo's levels (`C4_Wall`, `CrateItem`, `Crystal`, `Ladder`, `QuickSpawner`, `RTSPickableObject`, `Sondra`, `AutoTestPathNode`...) [I: the binarizer drops the fields of classes the levels do not use], so the demo cannot deserialize the node.
- **The code** [V]: the string `Start AutoTest (unavailable)` is row 6 of the Debug > General page in the DLL (a table at `0x1002A068` in the demo), its action does nothing; no DLL function references the class's constructor or fields except the registration; no exe string names it. The consumer (a "test robot" following the NET with its dwell times) is in none of the three builds.
- **Can it run on our port?** Not faithfully: there is nothing to run. The data loads like any `.wor` and its NET could be built, but the 21 nodes are inert objects at the origin [the `.obj`s carry no transform beyond defaults: V on three nodes] and the walker does not exist; an automatic walk along the NET with 10 s pauses would be ours, not the game's ([I], section 8, item 6).

## 5. The data

`tools/wiiu_big_list.py` (new) reads the Wii U archives: **the container is the PC's** (little-endian: `ABE\0`, a 0x270-byte header with the version words 5, 5, 0xA where the PC has 5, 7, 3, the same file, name, folder and chunk tables, LZO1X chunks of 0x80000, the key `0xE11B27E3` at `0x68`), **not big-endian** as assumed: the resources inside are the PC's byte order too (floats `00 00 80 3F`; the `.oli` text is UTF-16 big-endian in the Wii U files, the one swapped payload seen; the `.reflx` trees lack the PC's `KUHC` header), and the gamecode and exe byte-swap on load. `list`, `summary`, `census`, `extract`, `strings`.

### 5.1 Census

| | demo | release | PC |
|---|---|---|---|
| archives | 95 (4 common + 91 `Wor_*`) | 526 | 531 |
| resources (entries) | 78,399 | 356,263 | 326,258 |
| distinct keys | 54,072 | 239,950 | 213,235 |
| keys also in the release / PC | 53,911 (99.7 %) / 51,414 (95.1 %) | | |
| unpacked bytes | 1.94 GB | 7.12 GB | |

The demo-only keys (**161**, none a debug item) are the Official Demo's levels (`Official_Demo_Nursery`, `_Safehouse`, `_NurseryMap`, `_START`, `_SafehouseMap`, `FinalDEMO`: wogs, wors, reflx, ai and zones), the `SEQ_OfficialDemo*` / `SEQ_Official_GameOver` sequences, tutorial triggers (`LD_ZDE_DemoOfficial_*`), the demo's pickups (`PFB_Pick_*` with `($DAD)` variants), `Demo_Finale.PC.bik` (46 MB) and `CIN_DemoFinale.Cafe.son`, `ESRB` / `PEGI` rating screens and `HUD_DIEDMESSAGE_D` / `HUD_HOWTOPLAYDEMO_D` / `HUD_WINDEMO_D` textures, and five menu texts (`START DEMO`, `Lifebar`...).

The demo's wor list (91, from `BinarizeMessage.txt`) is the kits (`_kit_*`: PC characters, weapons, VFX, NPCs, sound banks, projectiles, RDP, outgame, GPE animal resources), `MAP_kit`, `09_Test_Menu` and `09_Test_Menu_CINE`, `EngineProg/Zombification`, the REBIRTH and INTRO cinematics, the safe house, the nursery and its eleven cut-scene wors. `Nightmare_AutoTest` and the multiplayer maps (`MP Military Camp`, `MP Metro Safehouse`, `MP Abandoned Bunker`, `MP Stadium`, `MP Rooftops`, which the release logs list) are **not** in it.

### 5.2 Test, debug and developer names

Every name containing `test`, `debug`, `editor`, `cheat`, `autotest`, `dbg` in the demo (about 150 distinct names) is **also in the PC data** except one:

- `AI_TUTO_TUTODEBUG_01_01_TX_0015034.oli` (demo and release, not PC; the PC has the `_NEW_` variant): the text is an ordinary tutorial ("Press (A) to open the door") in nine languages, not a developer text.
- In all three: `DebugCam.obj` / `.ai` / `.reflx` in `_kit_PC_character`; `DEBUG_*` (`DEBUG_Basement2`, `DEBUG_Entrée_Zombies`, `DEBUG_01.mta`, `DEBUG_DRC_ICONS.mta`), `VFX_Debug_XYZ*` (a colour-coded axis mesh), `VFX_Zombies_Generic_FootStep_Debug`, `Editor_MenuBack*`, `HUD_FontDebug_DA` (a FIRe font page), `CustomDebugVisual.tex`, `MC1_ACT_W00_Door_Brcd_*.Editor.Cafe.son`, the test zombie / survivor families (`*_Reg_TEST`, `NURSE_Hit_Test*`), `crv_Door_Speed_testhak`, `rabbids_Test`, `rabbids_TestCSharp`, `test_HerrBean`, `example_ActorTest`, `example_PuppetTest`, `sharedLib_TriggerTest` (class definitions). **The same 435-name Test family as the PC census** ([debug_features.md](debug_features.md) 7).
- **FIRe debug clips**: the PC's `HUD`, `HUD_COMMANDER`, `HUD_DRC_APPLICATION`, `HUD_VIDEO`, `HUD_ONLINE_DRC` movies contain `mc_debug` / `TXT_DEBUG` / `displayDebug`; **the Wii U movies (demo and release alike) do not** (only `HUD_MENU.feu` keeps one `displayDebug`): the Wii U build stripped them. The PC has more debug in its HUDs than the console.
- `default.cfg` (`E11B27E3`): the demo's is byte-identical to the release's; against the PC's: `CFG_AvailablePlatformForEdition` lacks `ORBIS;DURANGO`, `K3D_TextureMemorySize 524288` (PC 768), `K3D_core_AnisotropopyLevel 4` (9), `FIR_LogVerbosityLevel=0` (1), `SND_DefaultScp = 0x87006f27`, and no `SND_MaxStream` rows for the PS4 / Xbox One; `SCR_Define = _DEBUGINFO_;_CHEATCODE_;_EDITOR_` is the same. (The PC's ORBIS / DURANGO traces, also `FxDescription_ORBIS.fxd` and `_ORBIS_` in its shader sources and exe, are the later PS4 / Xbox One branch.)
- The binarizer logs: the 91 wors binarized "successfully" with 0 errors; the demo's error file is localisation keys that reference a missing `0xF10C....` voice (`..._PREP_DRC_...oli`); `BinarizeWarning.txt` lists 14 files "still loaded in memory" (`CustomDebugVisual.tex`, the sound config files). The logs show the developers' machine paths (`C:\ZombiU\BinCafe`; the release `D:\ZombiU\BinCafe`) and the keywords the binarizer did not know (`BIG_DefaultRawDataDir`, `BIG_DefaultRawDataPort`, `SND_EmulationTime`).

### 5.3 The demo starts from a fake save

`Official_Demo_Nursery.reflx` and `Official_Demo_Safehouse.reflx` (the demo's level overwriters) set **`m_HasFakeSave = 1`** with an `m_FakeSave` profile (a long node tree of inventory and mission state; `ProtoMap.reflx` has the same fields, as 24 PC overwriters do): the developers' fake-profile facility ([debug_features.md](debug_features.md) 5, [firearms.md](gameplay/firearms.md)) is how the demo gives the player a loadout without a save. `m_Cheat_Buddha` is in none.

`ProtoMap.nav` is smaller in the demo (500,678 bytes; release 604,286; PC 606,838); `GameMenu.txd` 46,402 (release 40,905, PC 96,757); `ZombiU_Musics.sld` 8,120 (49,252 in both others): the demo's music list is cut to its levels. The 25 emptied class definitions (section 4) and 18 `.reflx` instances differ in size (the demo's older or reworked tuning of the nursery and the pad apps).

## 6. Shaders and tools

### 6.1 The shader sources

`Shaders/` (80 `.fx` / `.fxh`, `PS_defines.txt`, `VS_defines.txt`) is **also shipped by the PC game** (`Shaders/`, 80 files): the debug (`debug/debug_Rendering.fx`), editor (`editor/editor_Rendering.fx`, `picking_Rendering.fx`), `postprocess/rendertargetdebug.fx` files are **identical** to the PC's; 29 other files differ and every difference is a platform one: the PC set adds `_ORBIS_` (PS4) branches (`#elif defined(_ORBIS_)` instancing semantics in `CommonReg.fxh`, `#if defined(_PC_) || defined(_ORBIS_)` in `samplerConst.fxh`, `psConst.fxh`, `system.fx`). The Wii U path is the `_GLSL_` define (`#if !defined(_PS3) && !defined(_GLSL_)` guards every `technique` block; `ReadGBuffer.fxh` sets `NORMAL_X16Y16 0`, `SEPARATE_DEPTH 1`, `UNSIGNED_NORMAL 1`; `OpGeom.fxh` accepts `_PC_` or `_GLSL_` for the geometry-1 path).

What the debug shaders draw (all vertex + pixel, `vs_2_0` / `vs_3_0`; the engine's editor and a console debug mode, never the game):

| File, technique | Draws | Used by |
|---|---|---|
| `debug_Rendering.fx` `tech_BasicColor`, `tech_BasicColorNormal` | a coloured line or mesh (`VS_f4_ElemColor`, optionally times the vertex colour, a depth bias `f4_Bias`) | the exe's debug draw (the `DBG_Render*` natives, stubs) |
| `tech_BasicTex` | the same times a texture (`samp_EditorTexture`) | |
| `tech_Facet` | flat shading from `ddx` / `ddy` of the view position, `0.3 + 0.7 * |n.z|`; with `PS_b_EditorDrawSlope` a two-colour slope map (`PS_f_EditorSlope` degrees) | the collision / slope viewers |
| `editor_Rendering.fx` (41 variants on PC) | `BasicColor`, `BasicTex`, `BasicTexWithMask`, `Facet`, `TexelRatio` (a mip / grid overlay), `ShowUV2Mesh`, `ShowUV2Coverage`, `PixelNormal`, `SHProbe_Render`, `SHProbe_Picking`, `SHProbe_PickingZ`, `LensFlare_Picking(Z)` | the level editor (`EDITOR_IsEditorMode` returns 0 in the game) |
| `picking_Rendering.fx` `tech_Picking`, `tech_ZPicking` | an object id as a colour; a depth encoded as a float in RGBA (`1/z`, exponent in R) | editor object picking |
| `postprocess/rendertargetdebug.fx` | a render target shown on screen (5 variants) | a render-target viewer |
| `system/system.fx` `tech_debug_text` | the text printer's glyph quads (section 3) | **the printer, live code** |

**The compiled caches** [V, `Cache/fxlist_*.fxl` parsed (the Wii U one big-endian)]: the PC cache (1,838 variants) compiles `debug_Rendering` (2), `editor_Rendering` (41), `picking_Rendering` (9) and `rendertargetdebug` (5); the **GX2 caches (demo 2,668, release 2,664 variants) compile `debug_Rendering` (2) and `rendertargetdebug` (5) and no editor or picking variant**, though `FxDescription_GX2.fxd` lists the same 52 files and techniques as the PC's description. So the Wii U cannot draw the editor views; the debug-text and debug-colour paths are the only compiled developer shaders. Our renderer could reproduce the debug views faithfully (the sources are the PC's own) but nothing in the game selects them: `DBG_Render*` are stubs, the text printer is the only live one.

### 6.2 The HLSL to GLSL to GX2 pipeline (`glsl/`)

Notes for our shader work: how the Wii U shaders were derived from the same HLSL.

1. **Preprocess**: `glsl/tcc.exe -DPS_COMPILATION|-DVS_COMPILATION [defines] -I..\Shaders\ -E file.fx` (the Tiny C Compiler as a preprocessor; the compile scripts pass the variant's define list as extra parameters: this is the "define mask" of the fxd / fxl). `defines_glsl.h` (when included) maps the HLSL types and intrinsics: `float4/3/2` -> `vec4/3/2`, `half*` -> `vec*` (`half` -> `float`), `int4/3/2` -> `ivec`, `sampler` -> `sampler2D`, `tex2D` -> `texture`, `tex2Dproj` -> `textureProj`, `saturate(a)` -> `clamp(a, 0, 1)`, `lerp` -> `mix`, `frac` -> `fract`, `clip(a)` -> `if (a < 0) discard`.
2. **Convert**: `glsl\hlsl2glsl -b -f <PSentry> -if in -of out` for a pixel shader, `-b -x -v <VSentry> -iv in -ov out` for a vertex shader. `HLSL2GLSL.exe` is LyN's fork (`...\Tools\hlsl2glslfork` in its pdb path: a fork of the open-source HLSL2GLSL translator [I]) with Cafe additions: it emits `#extension GL_EXT_Cafe: enable` and `GL_ATI_shader_texture_lod`, and its attribute convention is the **location-numbered** one: inputs `layout(location=N) in vec4 glInColor0, glInColor1, glInTexCoord0..9`, outputs `glOutColor0..`, `glOutTexCoord0..` (semantics are mapped to fixed locations: `COLOR0/1`, `TEXCOORD0..9`; `POSITION` becomes the built-in `gl_Position`; the strings also hold `gl_FragCoord`, `gl_FrontFacing`). It carries the whole HLSL texture-function table (`tex1D/2D/3D/CUBE/RECT` with `bias`, `grad`, `lod`, `proj`) and rejects generic `sampler` typed two ways, sampler arrays and samplers as struct members.
3. **Clean the attributes**: `cleanAttributes.sed` strips the HLSL semantics after a colon (`: COLOR0..9`, `: TEXCOORD0..9`, `: POSITION`, `: DEPTH`, `: NORMAL`, `: BLENDWEIGHT`, `: BLENDINDICES`, `: FOGCOORD`, `: PSIZE`, `: TANGENT`, `: BINORMAL`) before the conversion, `convertToGLSL.sed` drops `# line` comment lines and `: register(...)` annotations, comments the `EntryPoint:` line and turns `static const` into `const`.
4. **Compile to GX2**: prepend `#version 330`, then the Cafe SDK's `gshCompile.exe -p|-v file -o output` (from `%CAFE_DIRECTORY%\system\bin\win32`, with `aticl.exe` on the path: the AMD shader compiler; `GPUShaderAnalyzer.exe` is AMD's GPU ShaderAnalyzer, bundled for the disassembly and ALU / cycle counts; `gshConvert.exe -a pune -t glsl -l 9` is the commented-out debug variant; `pune` is the target ASIC argument [I: the Cafe GPU's codename]). The output `.gsh` is the GX2 shader binary the cache stores (`Gfx2` blocks: vertex / pixel shader header + program).
5. **Scripts**: `GLSLCompilePS.bat` / `GLSLCompileVS.bat` take (output, input, errorfile, entry, disasm) and keep the preprocessed text for the disassembly; `compileRuntimeShaderPS.bat` / `VS.bat` take (file relative to `..\Shaders`, entry, output, errorfile, defines...) and are the ones meant to be run **on demand**: their name says "runtime", and `hio_server.exe` (6.3) is what lets the console ask the host to run them. **No string of either Wii U exe names these scripts, `gshCompile` or the `glsl` folder**, so in the shipped builds the shaders are only read from the cache; the exes' `/shaderlog` and `fxlist_GX2.fxl` / `FxDescription_GX2.fxd` names are all they have (the PC exe has the same `/shaderlog`, `_GLSL_` and `_GLSL_PC_` strings).

For our shaders (HLSL, built into Metal libraries): the PC `.fx` sources and the PC cache stay the authority ([formats/shader-audit.md](formats/shader-audit.md)); this pipeline only explains the Wii U's `_GLSL_` guards and why some techniques have no GX2 variant (`tech_debug_text` is `#if !defined(_GLSL_)` in `system.fx` and `FxDescription_GX2.fxd` lists it all the same: the description is built from the sources with the techniques visible, the conversion with `_GLSL_` on; which GX2 variants exist is in the fxl, parsed above).

### 6.3 `hio_server.exe`

A 572 KB Win32 program, built from `LyN\Tools\hio_server` (pdb path `G:\Lyn\LynSources\LyN_Gen3\production\LyN\Tools\hio_server\Debug\`), Winsock + PSAPI: "hio_server starting", "LyN HioServer started on keyword %s", "Reconnecting to WiiU", "Disconnected from WiiU", "connected to disk emulator", a Host-IO **channel `LyN_HioFile`** whose messages are `open` ("Opening File %s (%s) -> %s": a path, a mode and a host path), `close` ("Closing File"), reads and writes presumably [I], and **`command`** ("Executing %s", through `cmd.exe` for `.bat` / `.cmd`). So a development kit read the game's files from the PC over Host-IO (the "disk emulator") and could ask the PC to run a command: that is how the runtime shader scripts of 6.2 would have been called. It reveals no console, remote debugger or telnet channel of the game itself, and neither Wii U exe has a Host-IO string, and among the 690 names the release exe's symbol table keeps there is no `HIO*` import (it does import `OSReport`, `OSConsoleWrite`, `OSPanic`, `OSIsDebuggerInitialized`, `OSSetScreenCapturePermission`; no `OSScreen*`, no `DEMOFont*`). Confidence: high for what the server does, medium for "the shipped builds never call it" (the import names of the demo are not recoverable).

### 6.4 `Zombification/F2DFILE.BIN` (13.4 MB)

Not a debug file. It is the **Zombification** feature's data: the exe names `/vol/content/assets/FAST2D/RESOURCES/F2DFILE.BIN` and `Zombification/F2DFILE.BIN` next to `ZFACE1..4.tga`, `MASK_SKIN_ADD.tga`, `MASK_SKIN_MULL41.tga`, `PCA.BIN` (a face model: "PCA"), `TURNONSCREEN.tga`, `STARTSCREEN.tga`, `HUD_ZOMBIFYMEBACKGROUND_DA.tga`, `WIIU_VS.vsh` / `WIIU_%s.psh`, and imports `camera.rpl`: the GamePad camera "turn your face into a zombie" application (`EngineProg/Zombification/Zombification.wor` is its level). The file is 62 records `C0 DE CA F1`, size (big-endian), payload: the first a `Gfx2` shader pack (a vertex and a pixel shader header: the FAST2D renderer's shaders), the others raw blocks (mostly 256 KB plus a 44-byte header: textures / model data; not decoded). The same bytes are in the release; the PC has neither the file nor the code (`Zombification.wor` is in the PC data).

### 6.5 Other leftovers

- `Cache/FxDescription_GX2.fxd` is identical to the release's; `fxlist_GX2.fxl` is 7,708 bytes larger (4 more variants).
- `meta/Manual.bfma`, `content/assets/*`, `content/devmenu/init.scp`, `content/acp/*`: SDK or e-manual files, no game development content (6, section 1).
- The exe's `OSReport` sink (`0x020031BC` release, `0x02003244` demo), `platform::WriteProfileTask`, `debug/debug_Rendering.fx`, `tech_debug_text`, `SMOG_DEBUG`: as in the release.

## 7. Debug features known across PC, release Wii U and demo

| Feature | PC | Wii U release | Wii U demo |
|---|---|---|---|
| Printer provider global (`DAT_10397C88` / `0x100917DC` / `0x10091B00`) | read by 27 functions, never written | the same | the same |
| **Printer implementation in the exe** (font, `tech_debug_text`, printf entry `0x4C3380`, flush at EndScene) | **yes** (font `0xC79098`, table `0xC78098`) | yes (same font, `0x1002F95C`) | yes (`0x1002F9A4`, constructor `0x0223C564`) |
| Game flow event `0xE` posted (state `0x16`, developer pause) | never | never | never |
| Debug / Cheat pages, pause menu, map launcher row | code present, dormant | the same | the same (identical code) |
| Cheat flags set by data | none | none | none (the instance sets `DisplayedMapping` only) |
| `+0x1082` HudDisplay, `+0x1084` AllowBonus set to 1 by the Universe constructor | yes | yes (`+0xD6E`) | yes |
| 204 debug natives (PC) / 227 (Wii U) | stubs | stubs | stubs |
| `AIFunctionsMapping.txt` | `data/abi_map.csv` | identical | identical |
| Exe switches | the PC set | + `/wifi*`, `/lang` | the same; `Cafe_CommandLine.txt` adds `/noonline` (ignored) |
| AutoTest: class, data, map | class + 21 nodes + `Nightmare_AutoTest.wor` | the same | class registered, definition emptied, no map |
| `Start AutoTest (unavailable)` row | yes | yes | yes |
| Developer fake save (`m_HasFakeSave`) | 24 overwriters | (not read) | used by the two demo levels |
| FIRe `mc_debug` / `displayDebug` clips | in 5 HUD movies | stripped (1 left) | stripped (1 left) |
| `09_Test_Menu`, `_kit_*`, `MAP_kit`, `Zombification` levels | yes | yes | yes |
| Debug / editor / picking `.fx` sources | shipped | (the demo's copy) | shipped |
| Compiled debug (2), editor (41), picking (9), rendertargetdebug (5) | all | debug, rendertargetdebug | debug, rendertargetdebug |
| Shader toolchain (`glsl/`, `hio_server.exe`) | no | no | shipped by mistake |
| ORBIS / DURANGO (PS4 / Xbox One) traces | yes (cfg, sources, `FxDescription_ORBIS.fxd`) | no | no |
| `OSReport` sink, `Wii U` developer texts ("BAT", "HEALTH", "FUCK YOU !") | n/a | yes | yes |

What the demo reveals about the missing pieces: **the printer** has a complete implementation in the exe, reachable at the DLL's own call shape, so only the DLL's pointer, and the thin wrapper that passes the mode through, are missing (a debug gamecode build set it; the interface's registered name is not in the exe's interface table); **event `0xE`** is no clearer (the demo adds no poster); **the Fly list** has no source in the demo either (no `m_CheatMode_*` set, the editor natives are stubs); **AutoTest** is a dead class; the debug renderers are stubs on all three builds, with the debug-colour and debug-text techniques the only live developer rendering.

## 8. Implementation plan [I]

Same style as [wiiu_debug.md](wiiu_debug.md) 10, drawn call by call where the original gives the call. Everything stays off unless a switch (`ZD_DEBUG`) is on; the faithful default is unchanged.

1. **The printer as the exe's own facility.** Build `lynutils`-side (engine, not gamecode) a text queue with the exe's contract (the engine's names where invented, recorded in `docs/names.csv`):
   - Interface the gamecode reaches as `DAT_10397C88` (the DLL's call is exactly the argument list of `0x5B33D0`, so no argument is dropped or reordered): `print(this, float x, float y, int mode, uint32 fgARGB, uint32 bgARGB, const char *fmt, ...)`, cdecl, `this` ignored, `mode` 0 at every DLL call (1 = a timed message, not needed) [V `0x5B33D0`; the exe's own wrapper `0x4C3380` fixes mode at 0]; re-pack both colours to the vertex byte order (`0x4C3380`), `vsnprintf` into a 2,047-byte buffer, truncate to 1,009 characters [V `0x5B33D0`, `0x5B2220`], push a record {fg, bg, x, y, text} under the queue's lock if the printer is enabled (default on).
   - **Draw after the 3D view and the HUD, before the frame ends** (the original flushes in `EndScene`: `0x005A9610`), in the render target's size, with the original metrics: pixel x = `(int)(W * x)`, baseline from the bottom = `(int)((1 - (y + 0.025)) * H)`; 7-pixel advance, 14-pixel lines, `\n` back to x, `\t` to multiples of 56, nothing for `c < 0x20`; two triangles per glyph with the font atlas's `(u0, v0, u1, v1)`; the pixel is `lerp(bg, fg, atlas.a)` with alpha blending [I for the blend]; the glyph `c` is table entry `c`.
   - **The font**: read the 256 x 256 A8 atlas and the 256-entry table from the user's `ZOMBI.exe` at start (`.rdata` `0x00C79098` and `0x00C78098`; the table is little-endian floats on PC) the same way the engine reads other game data; do not copy them into the repo. A check compares the table with the exe's.
   - Retire our overlay's own font and sizing (T346 (3)): it centres titles and uses ~47 lines; the original has no centring (every line is left-aligned at x) and is 14 pixels per line. Keep the old behaviour behind a variable until the maintainer has compared both.
2. **The draw list**: unchanged from [wiiu_debug.md](wiiu_debug.md) 10 item 2 (positions, colours); with the exact printer the Debug pages' text would be tiny at 1080p (7 x 14 px), as the developers saw it on a 1080p debug build.
3. **The pause**: no new fact; keep F10 for event `0xE`. State `0xD`'s four-shoulder test stays optional.
4. **Do not add** the Wii U-only draws ("BAT", "HEALTH", "Starting Network", the resources manager) to the faithful branch.
5. **Fake save**: the demo's use of `m_HasFakeSave` is an authored start, already supported by the DLL's overwriter code; the two demo overwriters can be used as test data for the profile path (they need the demo's levels, not in the PC data).
6. **AutoTest**, if the maintainer wants it anyway: it is an enhancement, not recovered behaviour: (a) load `Nightmare_AutoTest.wor` with the Nightmare map (the PC data has it; no `.wog` includes it, so a launcher by wor key is needed), (b) an AI that walks the NET's chain of `AutoTestPathNode`s with the nodes' dwell floats (10 s), (c) `Debug > General > Start AutoTest` enabled. Mark it a deviation ([I]: no original code).
7. **Debug renderers**: nothing in the game selects `debug_Rendering` / `editor_Rendering` / `picking_Rendering`; our tools may draw wireframes with Metal equivalents of `tech_BasicColor` / `tech_Facet` (the PC sources are the reference), clearly as ours.
8. **Check** the Universe constructor's `HudDisplay = AllowBonus = 1` against what `docs/debug_features.md` says (both "off") and against `m_DebugMode_AllowBonus`'s readers.

## 9. What stays unreachable

1. The class and registration name of the printer object the DLL expects; the debug gamecode builds (`_d`, `_r`, `_o`) that set it.
2. Who enters the developer pause (event `0xE`): not in the DLL of any of the three builds, the exe's side not exhaustively excluded.
3. The AutoTest walker: in no build.
4. Real bodies of the debug natives: only in debug exes.
5. The import names of the demo's extra SDK functions (symbol table stripped); the demo's new game flow state (event `0x22`) and the demo's flow code, not read.
6. Whether the shipped exes ever call Host-IO: no import names to check in the demo.

## 10. Reproducing

- `tools/wiiu_big_list.py list|summary|census|extract|strings` (archives: `references/ZombiU [Demo] [0005000210112301]/content/lynfsatest/BinCafe/*.lin.bfz`).
- `tools/wiiu_rpx_to_elf.py` for the ELFs; `tools/wiiu_diff.py starts|align|map` for the stripped demo; headless Ghidra over a **fresh** project: `-import demo.elf -processor PowerPC:BE:32:default -preScript WiiuCreateFunctions.java <starts list> -noanalysis`, then `-process demo.elf -noanalysis -postScript WiiuServer.java <port>` ( `/decompile`, `/disasm`, `/xrefs`, `/callers`, `/funcs`, `/bytes`, `/mkfunc`).
- The printer: `ZOMBI.exe` read-only queries: `get_xrefs_to`, `decompile_function`, `disassemble_function`, `read_memory` at the addresses of section 3.
