# What the Wii U build says about the developers' tools

[debug_features.md](debug_features.md) catalogues the developer features the PC release still holds and lists, in its section 9, what could not be traced. The Wii U release (`references/ZombiU/code/`: `LyN-Standalone_f.rpx`, `Rabbids_cafe_f.rpl`, the `lynfsatest` data of 2012-10-11) is the same engine and the same gamecode source built for another machine, so it is a second witness for each open point. This document is what it shows. The functions are matched in [wiiu_map.md](wiiu_map.md); how the binaries were read is in its section 1. Marks: **[V]** verified in the binaries (headless Ghidra 11.4.2 over **copies** of the Wii U files, plus read-only queries of the PC binaries, 2026-11-12), **[X]** matched by structure, **[I]** inferred. Confidence is stated per finding.

## 0. Summary

The Wii U release is a **final** build (`_f`), and **it has the same holes as the PC release**. The developers' overlay was never wired up in either; the Wii U adds a few more dormant texts and one dead log sink, but no live debug tool. Nothing was found that would let the PC game reach the developer pause or the printer through a Wii U mechanism.

| Item | Wii U build | Confidence |
|---|---|---|
| (a) the text printer provider | **not set**: the DLL's global `0x100917DC` is read at 27 functions, written nowhere, zero in the file; the exe registers no object with a printer; the call is printf-style with colours as byte quadruples | high |
| (b) who posts game flow event `0xE` | nobody: the only literal `14` posts go to the Debug pages' own machine; no home-button / combination code exists besides state `0xD`'s four-shoulder check | high for the DLL; the exe's side is not exhaustively excluded |
| (c) the 204 debug natives | **the same 204 are bare `blr` stubs on the Wii U** (and 23 more: file / mouse / string natives, `TJHConfig_Get*`); the debug renderers do not exist as natives | high |
| (d) the GamePad `m_DEBUG_*` fields | the same fields, the same consumers; every consumer draws through the printer, the DBG stubs or the engine text | high |
| (e) the Fly teleport list and the other cheats | the list is filled by nothing; `Invisible`, `SwitchWeapon`, `ForcePerk`, `Adrenalin`, `DoubleSpeed`, the XP and DRC levels have no readers outside the menu | high |
| (f) switches | one parser, the same switches; Wii U-only `/wifiKey`, `/wifiPrivacy`, `/wifiSSID`, `/lang`; the exe reads **`Cafe_CommandLine.txt`** and holds a dead default line ending in `/aicmd[MAPLAUNCHER]` | high |
| (g) other | Wii U-only developer texts, MP maps, the `Nightmare_AutoTest` and `09_Test_Menu` maps in the binarizer log | medium |

What the Wii U adds for the implementation is limited to three things: the printer's exact call contract (printf-style, colour bytes, flags always 0), a handful of Wii U-only draws that the PC DLL does not have, and confirmation that nothing else exists to be found. ~~The glyph size and font of the printer cannot be recovered from either build.~~ **Corrected by the demo work ([demo_debug.md](demo_debug.md) 3):** the exe (PC and Wii U) holds the printer's font (a 256 x 256 atlas, 7 x 14 pixel glyphs), its shader and its `vsnprintf` front end; only the provider pointer is missing.

## 1. How it was read

1. `tools/wiiu_rpx_to_elf.py` turned both files into plain ELFs (sections decompressed). The binaries keep their whole symbol table without names (about 52,000 functions with their sizes in each), which gave the function starts. Imports and the single export (`rabbids_Library_start`) were read from the RPL sections.
2. Headless Ghidra (`PowerPC:BE:32:default`), run on **copies** of two fresh projects in a scratch directory; the user's live GhidraMCP project was not opened, written or queried for the Wii U files (the PC binaries were only read through its read-only HTTP calls). A small server script (`tools/ghidra/WiiuServer.java`) answered decompile / xref / disassembly queries.
3. Python scans of the raw code and data for what the decompiler does not give (every `lis` + `addi`/`lwz`/`stw` reaching an address, every relocation, every data pointer).
4. The same AI function table: the Wii U `AIFunctionsMapping.txt` equals [../data/abi_map.csv](../data/abi_map.csv) name for name and index for index, so a native's index identifies it on both.

## 2. (a) The text printer provider

**The PC fact** ([debug_features.md](debug_features.md) 1): the DLL reads `DAT_10397C88` and calls vtable `+0x18` (this, x, y, 0, ARGB, 0, text) at 27 functions; nothing writes it.

**The Wii U, same global at `0x100917DC`** [V]:

- It is read by 27 functions (34 loads); the list is in [wiiu_map.md](wiiu_map.md) 4 and below. Every access is an `lwz`. No `stw`, no `addi` taking its address, no data word and no relocation holds `0x100917DC`; the word in the file is 0. The DLL exports one symbol, so the exe cannot write it by name either.
- It sits where it does on PC: the interface globals are written one after the other in `rabbids_Library_start` (`0x02008620`), and the printer's slot lies between `FIRe::FIRe_Interface` (`0x100917D8`) and `lynutils::DisplayInterface` (`0x100917E0`) on the Wii U, between `lynutils::UbiServicesInterface` (`0x10397C84`) and `lynutils::DisplayInterface` (`0x10397C8C`) on PC. It is a declared interface pointer whose acquisition is not in the final build; the `_d`, `_r` and `_o` DLL builds that `/forceaitarget` selects ([debug_features.md](debug_features.md) 6) presumably set it, and none of them is in the references.
- The exe provides no such object. Its registered interfaces (about 40, in `0x022CA538`: `mth::RandomSeedInterface`, `Drive::StringTools::Interface`, `lynutils::CommandLineInterface`, `lynutils::DisplayInterface`, `blackboard::UtilsInterface`, `LyNUserManagerInterface`, `cfg::Interface`, `FIRe::FIRe_Interface`, `TeXTs::DialogSDK_Interface`, `platform::PlayerInterface`, ...) are the same kind as the PC's. `lynutils::DisplayInterface` (vtable `0x1004AFB0`) is the window object (its virtual `0x44` is the HWND on PC; the Wii U's virtual 6, `0x0230FB40`, only sets bits of a flag word). The exe imports no on-screen text from the OS (no `OSScreen*`, no `DEMOFont*`): the debug overlay of the SDK was not used. The font the engine has is FIRe's (`fire::DynamicFont`) and the STR text system's.

So the answer to "what the Wii U exe sets there" is **nothing**. Confidence: high (all accesses enumerated). The residual doubt is a write through a computed address (an array index into the interface block); the neighbouring slots are all written by explicit stores in `rabbids_Library_start`, which argues against it.

**What the Wii U does show: the call contract** [V on 20 sites]. The Green Hills layout puts the function of virtual `n` at `vptr + 4 + 8(n+1)`, so PC `+0x18` is Wii U `+0x3C`:

```
print(this, double x /*f1*/, double y /*f2*/, int flags /*r4, always 0*/,
      const Color *foreground /*r5*/, const Color *background /*r6, always {0,0,0,0}*/,
      const char *format /*r7*/, ...)
```

- **printf-style.** The stamina line (`0x022460DC`) passes the value as an extra floating argument after y with the format `"BAT: %f"`, and the format is the text argument itself; the other sites format with `sprintf` first (`"Stance %s\n"` on PC, `"%s : %0.2f"` on both).
- **Colour** is four bytes in memory order `B, G, R, A`, passed by pointer on the Wii U, by value as the same dword on PC (`0xFFFFFFFF` white, `0xFF00FFFF` = bytes `ff ff 00 ff` cyan). Background and flags are never anything but zero: the printer has no shadow, outline or box argument. The Fly selector's three colours are written as dword constants, which differ between the machines' byte orders (cyan, magenta, yellow on PC; magenta, cyan and an alpha-0 white on a big-endian store of the same constants) [I]; a hint that the colour type's layout is a source-level detail the printer does not care about.
- **Coordinates** are fractions of the screen, `0..1` on both axes (every site: 0.05 to 0.9), origin top-left [I, from the values and the layout of the pages]. Whether `x` is the text's left edge or its centre is not in the call: the titles are at `x = 0.5`, the rows at `0.2` / `0.4`, the footers at `0.1` / `0.6` / `0.8`, so a centred title and left-aligned rows is the reading that gives a sensible page [I].
- **Text** is `char *`, ASCII.

**Where each call sits** (identical numbers on both machines unless marked; the button texts differ because the Wii U's GamePad has other buttons):

| Draw | Wii U function / PC function | x, y | Colour |
|---|---|---|---|
| "LOADING..." | `0x02406B18` / `0x1019DA00` | 0.5, 0.05 | white |
| "LOADING OUTGAME MAP..." | `0x02405130` / `0x1019F950` | 0.5, 0.05 | white |
| start screen "Save disabled (you can't save your game progression)." | `0x024058E8` / `0x1019F440` | 0.5, 0.5 | white |
| "Refreshing save slots" / "Loading save slot" / "Erasing save slot" | `0x02428E70` / `0x0242C4DC` / `0x0242C62C` (PC `0x101ADBB0` / `0x101AC6E0` / `0x101AA460`) | 0.4, 0.7 | white |
| pause menu title "PAUSE", the list, and the OPTIONS page's list (`0x022CA7D0` calls the same rows) | `0x022CA6EC`, `0x022CA538` (PC `0x101230A0`, `0x10123620`) | title 0.5, 0.15; rows x 0.4, y = 0.3 + 0.08 i | selected cyan, others white |
| every Debug page: header, then page name | `0x022C6684` .. `0x022C7090` (PC `0x10121C60` ..) | "Pause" or "Pause -> Debug" at 0.5, 0.05; the page name ("DEBUG", "GENERAL", "DIFFICULTY", "DISPLAY", "TRACKING") at 0.5, 0.15 | white |
| Debug pages' rows | `0x022C64D0` (PC `0x10121F20`) | label x 0.2, value x 0.6, y = 0.3 + 0.06 i | the selected row's label cyan, values white |
| Cheat rows | `0x022CCBD8` (PC `0x101246B0`) | marker " \|" at 0.9, label x 0.2, value x 0.6, y = 0.3 + 0.04 i (+ the page's scroll offset `this+0x58`), "O" marks the selected row | selected cyan |
| footers | `0x022C5F0C`, `0x022CA178`, `0x022CC784` | y 0.9; x 0.1, 0.6, 0.8 | white |
| timers list "%s : %0.2f" | `0x02677F10` (PC `0x1028C660`) | 0.09, y = 0.67 + 0.025 i, then the same through the STR text `/jxr//S0.7/` | each timer's own colour |
| the AI director's four lines | `0x026AF5E0` (PC `0x1029F970`) | x 0.7, y 0.2, 0.25, 0.3, 0.35 | white |
| a trigger's timer | `0x0206D868` (PC `0x10034540`) | the trigger's `m_debug_PositionHorizontal` / `_Vertical` (defaults 0.5 and 0.9) | |
| a label over a 3D position | `0x02333FB8` (PC `0x101469B0`) | the object's position through `CAM_View3Dto2D` | red `ff0000ff`, white or magenta |
| **Wii U only** stamina "BAT: %f" | `0x022460DC` | 0.05, 0.9 | white |
| **Wii U only** "HEALTH : %d / %d" | `0x022EC5B0` | 0.05, 0.85 | |
| **Wii U only** "Starting Network" | `0x0274D000` | 0.8, 0.05 | white |
| **PC only** "Stance %s" | `0x10276320` | (0.01, 0.01) (`0x3C23D70A`) | the flag `DAT_1038BC6D` |

The Wii U's button texts: "Exit (- & A)" / "Confirm (B)" / "Back (A)" or "Leave (+)" on the Debug and pause pages, "Exit (- & B)" / "Confirm (B)" / "Change (A)" on the Cheat page; the PC DLL's are "Exit (Back & B)" / "Confirm (A)" / "Leave (Start)" and the like. We mirror the PC's.

## 3. (b) Who posts game flow event `0xE`

[V] The Wii U game flow has the same machine (`GF+0x34`, post functions `0x0202113C` queued, `0x0202104C` at once). Every call site of both was scanned for the event register's literal (`li r4,N`) and, where the event is a variable, read:

- Literal `14` (queued): `0x022C7320` and `0x022C780C`, in the Debug pages' "back" handlers (`0x022C7268`, `0x022C774C`: pad button 1 pressed, then `post(*this, 0xE)` on the **page's own machine**). They are the PC's `0x10121146`.
- Literal `14` (at once): five sites (`0x020C8F6C`, `0x020CC1C0`, `0x021EEBB4`, `0x0224799C`, `0x025EF104`) on a **character's own machine** (the player's `+0x480` in four of them, a behaviour's `+4` in `0x021EEBB4`; `0x020C8E10` picks `9` or `0xE` from a byte): not the game flow.
- Variable events to the game flow machine: the menus' delayed events (`0x02413A14`, `0x02413A6C`, `0x0242C62C`: a timer at `+0x25C`, the event at `+0x258`), written with literals 6 .. 31 by the menus; the writes of `14` are in the main menu's input handler (`0x0241A94C`, its own machine).
- The pause menu machine (state `0xD`, `0x022CAA48`): it posts `0xD` to itself when a pad holds **all four shoulder buttons** (masks `0x80`, `0x10`, `0x40`, `0x20` through the pad interface's `+0xEC`), which is the "Debug (-)" step; nothing in the DLL posts the event `0xC` that would enter state `0xD`, as on PC.
- No import for a home-button or `ProcUI` handler: the exe imports `OSEnableHomeButtonMenu` and `OSReleaseForeground` only. The game flow update `0x02409D34` posts events `0x16` and `0x17` on pad conditions; they are the flow's own events (the PC's state `0x17` is the home menu's enter, `0x1019CFC0`), not `0xE`.

**The Universe flags.** The map launcher byte is Universe `+0xDE3` (PC `+0x113A`): written only by the constructor (`0x023E72A0`: `+0xDE3 = 0`; `+0xDE1` / `+0xDE2` from the region), read by the top list (`0x02419444`, 7 or 6 rows) and the main menu's update (`0x0241A94C`: it posts `0xD` after `0.7` s, then lists `m_missionList`). The cheat and debug bytes (`+0xD57 .. +0xD78`) are written by the constructor's defaults (`m_DebugMode_DisplayedMapping`, the DRC display `+0xD6F` by `0x026D7454` / `0x026DB324`, the DRC manager's init) and by the Cheat page's toggles (`0x022CC4B0`); no other writer, no switch from the command line, no reader that sets them from data. `0x02121D44` (PC `0x10071D10`) writes bytes of the player manager, not the Universe.

So the Wii U gives the same answer as PC: nothing in the DLL enters the developer pause (state `0x16`) or the Debug / Cheat pages. Confidence: high for the DLL (every call site), medium for "nothing in the exe": the exe could call into the DLL through an interface the DLL implements; the DLL's registered classes were not enumerated for such an entry. What stays open: the data (a script or a MapOverwriter in the Wii U's `Gen_Common`, which this work could not open, section 9), and the `_d` builds.

## 4. (c) The debug natives

[V] 1,975 registrations of the Wii U exe were rebuilt from the stack descriptors at the 2,242 calls of the registry (`0x0221AAD4`) and joined to the AI table ([wiiu/native_map.csv](wiiu/native_map.csv)):

- **All 204 PC stubs are bare `blr` on the Wii U too.** `DBG_Trace*` (16), `DBG_Render*` (12), `DBG_Assert`, `DBG_Breakpoint`, `DBG_BreakpointDisable`, `DBG_CheckMemory`, `DBG_CopyVarsCurrentToInit`, `DBG_DeleteSpecialRender`, `DBG_Error`, `DBG_GlobalRender*` (3), `DBG_LogLineError`, `DBG_ObjSetType`, `DBG_Raster*` (2), `DBG_StrAppend*` (6), `EDITOR_DeleteObject`, `EDITOR_MapSave`, `EDITOR_SingleDisplayObject`, `EVE_Skip`, `PHOTO_Dump`, `PPF_GraphDisplay`, `RDP_DisplayDebugInfo`, `TIME_SetForceDT` and the MOTION body natives are the same set.
- **23 more are stubs on the Wii U**: `IO_FileClose`, `IO_FileCreateDir`, `IO_FilePutC` / `PutF` / `PutI` / `PutS`, `IO_MouseButtonMaskSet`, `IO_MouseEnable`, `IO_MouseMove`, `IO_MouseMoveGet`, `IO_MousePos`, `IO_MousePosGet`, `IO_MouseSensitivitySet`, `SCR_ArrayToString`, `SCR_DataSetNameGet`, `SCR_IntToString`, `SCR_IntToWString`, `SCR_int2string`, `SCR_string2int`, `SCR_unichar2string`, `SCR_widechar2wstring`, `TJHConfig_GetFloat`, `TJHConfig_GetOptionalFloat` (real on PC).
- The small ones agree: `DBG_DisplayInt` / `DBG_DisplayStr` return 1, `DBG_StrCreate` returns -1, `DBG_SelectedObjectsGet` returns 0, `EDITOR_IsEditorMode` and `EDITOR_GetPrefabComment` return 0; `STR_GroupDebugOnOff` and `DBG_CamViewFlagsGet` are real.

So **the Wii U exe has no real DBG renderers (wireframes, boxes, nav, physics, sound, AI, light and shadow views, RDP info, profilers, frame or memory statistics)**: the 227 stubs include every one of them, and the DLL's `m_Show*Debug*` / `m_DEBUG_*` draws go to those stubs or to the null printer. What else draws in the exe: the STR text displays (`STR_Display*`, real), the shader technique `tech_debug_text` (`0x0223C388`) and the `SMOG_DEBUG` define (`0x020EAC7C`), which are the same as PC's. The Wii U exe has navigation debug dumps that the PC exe lacks as strings: the Pilot library's `ActorDumpData`, `MarkingVolumeDumpData`, `NavlinkExclusionDumpData`, `NavLinkDumpData`, `WallVolumeDumpData`, `MultiStateVolumeDumpData` (functions `0x020384E4` .. `0x020393A8`) and a "[Pathfinding]" report ("Can Reach", "Cannot Reach", "LinkID: 0x%08X", `0x0208A0B4`): they print through the OS log (`OSReport`: 48 call sites in 18 exe functions, `OSConsoleWrite` in the C library's stdout), which a development kit shows [I] and a retail console does not.

Confidence: high. A dev build of the exe (a `_d`) would have real bodies; it is not here.

## 5. (d) The GamePad classes' `m_DEBUG_*` fields

[V] The reflection strings of the Wii U DLL name the same fields as the PC's. The ones in the GamePad's classes (the list is from the string table's class order, so a field may belong to a neighbouring class): `APPAim` (`m_DBG_Display_Virucide`, `m_Display_CCTV_Camera_Arrow`), `MiniMap` (`m_DBG_FireIcon`, `m_DBG_FireIconLocalOffsetX` / `Y`, `m_DBG_SonarForceGreenCircleScale`, `m_DBG_SonarDisplayRadius`), `MiniMap::EmptyParam` (`m_DBG_SonarDisplayInfos`, `m_DBG_CircleObjectiveRadius`, `m_DBG_SkipNavGeomGhostTestPos`, `m_DBG_Z_Floor`), `AppDoorPicking` (`m_displayReticule`), `AppSlider` (`m_TimeToWaitDisplayingZombie`), the Universe's `m_DebugMode_Drc*`, `_DisplayDRC_Touch`, `_DisplayWeaponsXP`, `_3Cs_*`; and the non-GamePad ones the Wii U shares (weapons: `m_DEBUG_Dispersion_Display`, `m_DEBUG_DiplayRay`, `m_DEBUG_DisplayRayLaser`; `PlayerItemTurret.m_ShowDebug*`; `BunnyActor.m_Debug*`; `GenericEnemy_*`; `EventTrigger.m_DisplayProximity`; `PlayableActor.m_Debug_MovementsHistory_Display`; `AI_Horde.m_DEBUG_*`; `SoundManager.m_DEBUG_DisplayInformation_Sound`; `RessourcesManager.m_debug_mode` / `m_debug_localMap`).

Readers: the Universe's `m_DebugMode_*` bytes (`+0xD6C .. +0xD78`) are read by the Debug pages' value getter (`0x022C6200`), the enemy count (`0x02690270`), the feedback display (`0x02666A94`, `0x02690270`, `0x026B3590`) and `0x022C6070` (Anim tracker); no GamePad screen reads them. The DRC display byte `+0xD6F` is written by the DRC manager (`0x026D7454`, `0x026DB324`) and read by nothing but the menu. There is **no GamePad debug screen** in the Wii U DLL that the PC DLL lacks: the DRC applications' debug flags feed the same printer / DBG / STR paths. The data may set them (not readable here, section 9). The one extra, Wii U-only code is the resources manager's display (`0x02713354`, `0x027137F4`: "RESSOURCES MANAGER", "GLOBAL registred spawners :", engine-text markup `/F00//CFF0000ff//S1.0//jxlyc/`), gated by `RessourcesManager.m_debug_mode`; the PC DLL has the field and no text.

## 6. (e) The Fly teleport list and the other cheats

[V] The Wii U's cheat code is the PC's (`0x022CC3C8` is `isGod`, `0x022CC450` `isFly`, `0x022CC4B0` the toggles, `0x022CC934` the values, `0x022CCEC4` the page). The field offsets (God `0xD57`, Buddha `0xD58`, Invisible `0xD59`, SwitchWeapon `0xD5A`, Fly `0xD5B`, AmmoUnlimited `0xD5C`, ForcePerk `0xD5D`, AdrenalinUnlimited `0xD5E`, DoubleSpeed `0xD5F`, StaminaUnlimited `0xD60`, WeaponXPLevel `0xD64`, DRCUpgradeLevel `0xD68`) were read from the toggle switch.

- **The teleport list**: the selector `0x02256458` (PC `0x100EC380`) reads the Cheat object's list at `+0x60` (count `+0x68`) and picks the nearest entry; **no function fills it**: of the 145 DLL functions that reach BasicGlobal (`0x10089A88`), the selector is the only one that reads the list (the other accesses at `+0x60 .. +0x68` in them are other objects'); no append was found. Same as PC: the list is empty, the selector shows nothing. The editor is no source either: the editor natives are all stubs or `li r3,0` (`EDITOR_IsEditorMode`, `EDITOR_GetPrefabComment`, `EDITOR_InstanciatePrefab` return 0; `EDITOR_DeleteObject`, `_MapSave`, `_SingleDisplayObject` are `blr`), and `DBG_SelectedObjectsGet` returns 0, so the "selected objects" of a level editor cannot reach the list through the engine. The vertical axis the free fly would need is not in the Wii U gamecode either (the same `0x02256458` ends the same way); see [devconsole_vs_game_tools.md](devconsole_vs_game_tools.md). Fly's readers are `isFly` (`0x022CC450`), called from three pad filters (`0x02245E98`, `0x02245F04`, `0x02245FBC`: a pad action test, ids 1, `0x18` and `0x1F`, combined with `isFly`) and the menu; a setter `0x022CC440` has no caller.
- **Readers outside the menu**: God: `isGod` (`0x022CC3C8`, ten callers); Buddha: ten functions (`0x02167A44`, `0x02178AA0`, `0x02179200`, `0x02184F00`, `0x02219D00`, `0x0223909C`, `0x0240932C`, `0x025DC4AC` ...); AmmoUnlimited: **about 60 weapon and player functions** (the PC has 28); Stamina: one (`0x02241EFC`); EnemyCount, Feedback: as section 5. **`Invisible`, `SwitchWeapon` (written by the page's opening, `0x022CD0B4`), `ForcePerk`, `AdrenalinUnlimited`, `DoubleSpeed`, `WeaponXPLevel`, `DRCUpgradeLevel` have no reader on the Wii U either** (the DRC level's setter `0x022CC460` re-tells the GamePad application and stores it). Confidence: high; a read through a pointer-to-Universe obtained by virtual calls would show as an `lbz` with the same offset, and none exists.

## 7. (f) Switches and configuration

[V] The Wii U parser is `0x022C077C` (PC `0x5FEA10`), called from the boot function (`0x02000438`) with the contents of **`Cafe_CommandLine.txt`** (the string at `0x10000160`; the file in the content folder reads `/linfszda BinCafe /projectid:Rabbids /Region:US /vsync:2`). The exe also holds an unreferenced default line, `0x10000280`: `/linfszda BinCafe /projectid:Rabbids /vsync:2 /aicmd[MAPLAUNCHER]`. No parser code reads `aicmd` and no code refers to the string: it is a leftover of a development-kit launch that started the map launcher through an AI command, evidence that the launcher was selected from the command line in the developers' builds. Nothing in the final gamecode reads such a command (the DLL asks for no `lynutils::CommandLineInterface`; the exe offers one).

The switch names compared with [debug_features.md](debug_features.md) 6:

- **Wii U only:** `/wifiKey=`, `/wifiPrivacy`, `/wifiSSID` (the network setup of a development kit [I]), `/lang` (a language override at `0x10045D44`).
- **PC only:** `/uplaydummy`, `/nouplaydummy`, `/hiresshadowbuffer`.
- **The same:** `/nocpp`, `/nouniverse`, `/wog`, `/wol`, `/Region:EU|US|JP|GER`, `/forcedtframes`, `/maxdtframes`, `/RagdollMaxCount`, `/nosectorender`, `/nosectoapply`, `/skipmips`, `/render:forward|deferred|lightprepass`, `/res`, `/fullscreen`, `/vsync`, `/msaa`, `/nodirectXhardware` (still in the Wii U parser), `/TextureCapture`, `/LimitFrame`, `/shareableSaveGame`, `/forceaitarget:debug|release|optimized|final`, `/cfg-define|undef|target`, `/shaderlog`, `/showTPInputs`, `/nocrashreporter`, `/nopopup`, `/CPUProfiler`, `/GPUProfiler`, `/fpsmem`, `/checkfpsmem`, `/mempools`, `/fullversion`, `/CheckMemory`, `/gobs`, `/jobthd`, the socket buffers, the `/sound*` switches (`/soundcafedsp` is for the Wii U's DSP), `/whiteambiant`, `/projectid`. The Wii U's `/linfszda` is not in this parser (the string `linfsz` is absent from the exe; the PC has it).
- **Config keys** (`K3D_*`, `SCR_*`, `FIR_LogVerbosityLevel`, `BIG_SwapKey`) agree; the Wii U's data root is `/vol/content/lynfsatest` (`0x021DA8F4`).

## 8. (g) Everything else that is debug, development or test

- **Wii U-only developer texts in the DLL** [V strings; gating not traced]: "HEALTH : %d / %d" (`0x022EC5B0`), stamina "BAT: %f" (`0x022460DC`), "Starting Network" (`0x0274D000`), "CurrentLife : %d%%" (`0x0223A9C4`, inside a large HUD function), "Capture progress" (`0x02249404`), "Last missile canceled" (`0x024A8DC8`, engine-text markup), the resources manager's display (section 5), `/S0.5//CFFAC33FF//F8/C` colour labels (`0x023C6824`), "TEST TUTORIAL" / "TEST TACTICAL TIPS", "KING OF ZOMBIES" (the multiplayer mode of the coop notes), "Corrupted Save Game" (`0x024710A4`), "MemFile^%08x^%s" (`0x0256F394`), placeholders ("PLACEHOLDER TITLE", the long "PLACEHOLDER DESCRIPTION" at `0x0250F9A0`, `0x02538954`), and two rude default-case messages, "FUCK YOU !" (`0x022CA340`, the pause menu's label function) and "COMMON THIS IS BULLSHIT !" (`0x02420E00`). The PC DLL has none of these strings.
- **The pause list's state `0xD`** is on the Wii U as on PC (`0x022CAA48`; "Debug (-)" with "Confirm (B)" and "Leave (+)" drawn through the engine text, grey `ff606060`, scale 0.8).
- **Not the game's:** `content/devmenu/init.scp` and `content/system_config_tool/init.scp` are the Cafe SDK's own scripts (sysmenuD), `content/fsademo` and `content/acp` are SDK samples.
- **The data**: `BinCafe/BinarizeLog.txt` and `BinarizeMessage.txt` list the 518 `.wor` the binarizer wrote, including `/07 Levels/VFX/09_Test_Menu`, `.../09_Test_Menu_CINE`, `/07 Levels/LABO/MAPS_AutoTest/Nightmare_AutoTest/Nightmare_AutoTest.wor` (the AutoTest map: the Debug page's "Start AutoTest", which is "Unavailable" in the DLL, and `AutoTestPathNode`), the `_kit_*` kits (including `_kit_RTS_Objects`, `_kit_RDP`, `MAP_kit`), and the multiplayer maps (`MP Military Camp`, `MP Metro Safehouse`, `MP Abandoned Bunker`, `MP Stadium`, `MP Rooftops`) that the PC data does not carry.
- **Logs:** the exe has an `OSReport("%s")` sink (`0x020031BC`) gated by a global that is statically 2, with no caller and no data pointer (dead), the online library's "This platform has logs enabled. Don't use it for shipping.", "Assertion Failed", "ASSERT FAILED %s in %s at %d" (Wii U-only strings with no code reference found), and FIRe's ActionScript `trace`, which is the Flash runtime's.
- **FIRe's `mc_debug`**: unchanged from [debug_features.md](debug_features.md) 7; not re-checked in the Wii U data.

## 9. What stays unreachable

1. The printer provider's pointer (and the exe class it names): in neither shipped binary. **Its font, glyph size, alignment and the lack of a shadow are in the exe** after all ([demo_debug.md](demo_debug.md) 3).
2. Who enters the developer pause: not in the DLL on either machine; possibly the exe (unexcluded), a script or MapOverwriter in the data, or the debug builds.
3. The Wii U data (`BinCafe/*.lin.bfz`, big-endian): the Universe object's instance values (are any `m_CheatMode_*` / `m_DebugMode_*` bytes set?), the `MapOverwriter`s, the scripts that could post `0xE`, the `09_Test_Menu` maps. This work did not open them; a big-endian BIG reader is the missing tool (the PC reader's byte-swap for the `.geo` GPU data is the only big-endian path in the repo).
4. Real bodies of the DBG natives: only in debug exes.
5. Gating of the Wii U-only texts of section 8 (which flags, which classes).

## 10. Implementation plan for the next agent

The Wii U confirms the PC catalogue and adds little. The faithful position for the retail look is unchanged: **everything stays off** (the printer null, the pause unposted) unless the user turns a switch on. To put the developers' tools on screen as the user asked, build in this order; none of it needs the Wii U binaries again.

1. **The printer provider, as a real interface object, not a host overlay.**
   - Give the gamecode a `DAT_10397C88` object whose virtual 6 (`+0x18` on PC) has the contract of section 2: `(this, float x, float y, int flags, Color fg, Color bg, const char *fmt, ...)`, printf-style (the PC's sites pass a finished buffer, the Wii U's stamina one passes a float for `%f`), colour = the dword `0xAARRGGBB` on PC (`0xFFFFFFFF` white, `0xFF00FFFF` cyan, the timers' own, the selector's `0xFF00FFFF` / `0xFFFF00FF` / `0xFFFFFF00`), `bg` 0 (ignored), `flags` 0.
   - Queue the text for the frame and draw it after the 3D view and before FIRe, in the viewport the exe uses (16:9 centred, [postprocess](formats/postprocess.md)); coordinates are fractions of that viewport.
   - Use the exe's own text path (STR / `STR_DisplayViewport_W`, [deviations.md](deviations.md) T109) rather than the developer console's monospace font, so the glyphs are the game's: font id 8 (`/F8/`) is what the minimap's dots use; scale `1.0` is the default of the markup, `0.65 .. 0.8` is what the developers chose for their STR debug text (enemy count `0.65`, timers `0.7`, state `0xD` `0.8`). **The printer's own size is unknown**: pick one value, mark it [I], and keep it in one constant.
   - Alignment: left-aligned at `x` for rows, centred for titles at `x = 0.5` ([I], section 2); keep both behind one flag until a retail PC build with the overlay is seen.
2. **The draw list**, from the PC functions (`0x10121C60` ..); the numbers are in the table of section 2 and are the same on PC: titles at y 0.05 and 0.15, rows at x 0.2 / 0.6 (Debug, Cheat) and 0.4 (pause), steps 0.06 / 0.04 / 0.08 from y 0.3, footers at y 0.9, selected = cyan. Our current host overlay already follows them ([debug_features.md](debug_features.md) 8); the change is the provider and the font.
3. **Do not add the Wii U-only draws** ("BAT", "HEALTH", "Starting Network", the resources manager, "CurrentLife", "Capture progress", "Last missile canceled") to the PC game: the PC DLL does not contain them. If the user wants them, they belong to the enhancements branch, not to the faithful one.
4. **The pause**: keep `F10` as the stand-in key. The one real input the Wii U shows is state `0xD`'s: all four shoulder buttons (masks `0x10`, `0x20`, `0x40`, `0x80`) held opens the list, then "Debug". If the user wants a combination rather than a key, that is it, behind `ZD_DEBUG` and marked [I] (the state is unreachable in the original).
5. **The data side**, if the user wants proof of how the developers entered it: write the big-endian BIG / BFZ reader, read the Wii U Universe object, MapOverwriters and scripts for any `0xE` post or any `m_CheatMode_*` / `m_DebugMode_*` byte set to 1.
6. **Tools**: `tools/wiiu_rpx_to_elf.py`, `tools/wiiu_map.py` and `tools/ghidra/Wiiu*.java` reproduce everything here; regenerate the CSVs with them rather than editing the tables.
