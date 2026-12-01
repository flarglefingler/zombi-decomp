# LyN's coded log lines

What LyN prints when it complains, and how the lines are built. It is the reference of the logging layer wave 3 built (`engine/src/Gear/Logging/Log.h`, `logCoded`; section 6 is the register of every coded line the code writes) and for naming. Names and structure only, from strings the original builds carry ([ps4-names.md](ps4-names.md) section 8 has the licensing note).

Evidence levels: **[V]** read in a build's string pool, **[I]** inferred from several such lines.

## 1. The line format [V]

```
[Tag]SEV####: text with printf and key placeholders
```

- `Tag` is the module that reports (`SNF`, `GRP`, `Loading`, `K3D`, `ACT`...). 2 to 12 characters.
- `SEV` is a three-letter severity; `####` a 3 or 4 digit code, unique within the tag and severity family.
- Placeholders: `%s`, `%d`, `%x`, `%i`, `%f` as printf; **`$k%08X` / `$k%x` is a LyN key** (the 32-bit hash that names an object, a file or a resource: `SwapRef file $k%08X can't be found in project`). So a log line names its object by key, and an editor can turn the key back into a name.
- Texts are English sentences, often with the original misspellings kept (`normaly`, `precated`, `instanciate`), and a trailing ` !` or `.` is not uniform. One line ends in `!n`: `Global SNF is not enabled on WORLD !n` (a `\n` whose backslash was lost; it is the same in the Windows build and the PS4 build).
- No timestamp is in the line itself. Gear has a logging module (`gear/logging/genericloggermanager.h` is in the PC exe's assert paths); whether it prefixes anything is not visible in the strings.

## 2. What each build has

| Build | Coded lines | Notes |
|---|---|---|
| PS4 `eboot.bin` | **3** | `[SNF]ERR1006`, `[Loading]ERR0006`, `[GRP]ERR5029`: exactly the three platform-neutral ones of the Windows build |
| `ZOMBI.exe` (PC) | 19 | the same 3, four `[Sound]ERR6000/6001/6002/6017` (XAudio2 start-up failures: Windows only), twelve `[Sound]MSG1532..1556: SPY:` (a sound spy trace: codes 1532, 1535 to 1542, 1554 to 1556) |
| `LynWiiRetail.elf` (Just Dance 4) | about 117 distinct | the large sample: it shows the scheme (section 4); names and structure only |

So the PS4 build adds no coded line the PC build lacks: its 3 are a subset. (A first quick count of "about 19 coded lines" in the PS4 file came from the exe-like set; the PS4 file's other bracketed lines are `[SSL Error]`, `[SimplEal]`, `[Resthandler]`, `[HEX DUMP]` and `[user_malloc]` of the third-party SDKs: no codes.)

### The 3 lines of the PS4 build [V]

| tag | severity | code | text template | our module |
|---|---|---|---|---|
| `SNF` | ERR | 1006 | `Global SNF is not enabled on WORLD !n` | `engine/src/LyN/Sound/Snf` (the world-bound sound binds, [../formats/sound.md](../formats/sound.md)) |
| `Loading` | ERR | 0006 | `SwapRef file $k%08X can't be found in project` | the loader that resolves swap references: `engine/src/Rabbids/Flow/Loading/LoadingManager.cpp` is the gamecode side; the engine side is `LyN/World` and `LyN/Resource` |
| `GRP` | ERR | 5029 | `GRP modifier $k%08X contains a hole.` | `engine/src/LyN/Objects` (the group modifier; documented in [../formats/world.md](../formats/world.md): a null member) |

## 3. Tags seen across the three witnesses [V]

(count = distinct coded lines in the Just Dance 4 build, the only large sample; `ps4` and `exe` are the builds above.)

| Tag | Casing note | JD4 lines | Severities | Code range | Where in our tree |
|---|---|---|---|---|---|
| `ACT` | 3 capitals | 8 | ERR | 5007-5532 | `LyN/Actions` |
| `BIGfile` | `BIG` + lowercase word | 5 | ERR | 1208-1227 | `LyN/BigFile` |
| `Bink` | | 5 | ERR | 0001-0006 | `LyN/Bink` |
| `ConFiG` | capitals mark the 3-letter code CFG | 1 | ERR | 0000 | `cfg::` (a DLL interface slot; no folder of ours) |
| `EVE` | | 6 | ERR, FAT | 5025-5504 | `LyN/Events` |
| `Flexi` | | 2 | ERR | 0003-0005 | `LyN/Skeleton` (flexible bones) |
| `GRI` | the GRID module's 3-letter code | 15 | ERR, WAR | 0001-0013 | no folder (GRID natives, [../formats/nav.md](../formats/nav.md)) |
| `GRP` | | **ps4, exe** | ERR | 5029 | `LyN/Objects` |
| `K3D` | | 22 | ERR, FAT, WAR | 0012-1600 | `LyN/K3D` |
| `LOC` | | 1 | ERR | 001 (3 digits) | `LyN/Texts` |
| `LiveMoveBank` | | 2 | ERR | 0006-0009 | `LyN/Motion` |
| `Loading` | | **ps4, exe**, 1 | ERR | 0002, 0006 | `LyN/World`, `LyN/Resource` |
| `OBJ` | | 3 | ERR, FAT, WAR | 4009-5011 | `LyN/Objects` |
| `PAR` | | 1 | WAR | 5100 | `LyN/K3D` (particles) |
| `SDP` | | 2 | ERR, WAR | 0000-0001 | not known: a modifier with a "Request Radius" and a "Destroy Radius" (a streaming/prefetch zone); no folder assigned |
| `SNF` | | **ps4, exe**, 4 | ERR, WAR | 1000-2001 | `LyN/Sound/Snf` |
| `SNK` | | 2 | ERR | 5007-5008 | `LyN/Sound` |
| `SUB` | | 8 | ERR, WAR | 0001-2020 | `LyN/Texts` (subtitles) |
| `Script` | mixed case, not `SCR` | 4 | ERR, FAT | 5003-5168 | `LyN/Script` |
| `Sound` | | **exe**, 1 | ERR, MSG | 1532-6017 | `LyN/Sound` |
| `TBL` | | 2 | ERR | 5046-5047 | `LyN/Tables` |
| `TOOdynpool` | `TOO` + `dynpool`: a tool-side allocator | 1 | ERR | 1002 | none |
| `VEG` | | 1 | WAR | 6100 | `LyN/K3D` (vegetation) |
| `VIS` | | 2 | ERR, WAR | 5083, 5501 | `LyN/K3D` |
| `ViD` | | 7 | ERR, FAT, WAR | 4013-4032 | `LyN/World` (world-list loading; `ViD::` is also the engine's ray-cast entry in [../formats/world.md](../formats/world.md)) |
| `WORld` | capitals mark the 3-letter code WOR | 4 | ERR, FAT | 0010-0103 | `LyN/World` |
| `ZON` | | 7 | ERR, WAR | 0003-0007 | `LyN/Zones` |

26 tags. The casing is the code's: a tag is spelled `ConFiG`, `WORld`, `ViD`, `BIGfile`, `TOOdynpool` where the capitals are the module's short code and the lowercase tail is the long name. The same habit is in `ViD_ENGTYPE_SCRipt`, `ViD_ENGTYPE_DOMinapse` and `K3D_PARticule` (the engine's object types, [ps4-names.md](ps4-names.md) section 5): LyN writes a name in words and capitalises the letters of its 3-letter module code.

## 4. The numbering scheme [I]

Severities: **ERR** (an error the engine survives), **WAR** (a warning), **FAT** (fatal: the engine cannot continue with this data), **MSG** (a message; only `[Sound]` uses it, for the spy trace). No `INF`, `DBG` or `TRC` line exists in any of the three builds.

The code's thousands digit looks like a *family of cause*, shared by all tags [I] (7 modules' lines agree; the rest are consistent with it):

| Range | Meaning (inferred) | Examples |
|---|---|---|
| `0xxx` | the module's own start-up and general problems | `Bink 0001..0006`, `GRI 0001..0013`, `Loading 0002/0006`, `WORld 0010`, `ZON 0003..0007` |
| `1xxx` | limits, I/O, platform and binding problems | `BIGfile 1208..1227` (shadow branch limits), `SNF 1000..1006` (bind overlaps and global SNF), `K3D 1002..1600` (video sync, visible sector maxima, char count), `Sound MSG 1532..1556` |
| `2xxx` | secondary / not-implemented conditions | `SNF 2001`, `SUB 2020` |
| `4xxx` | loading of objects and worlds | `OBJ 4009/4033`, `ViD 4013..4032` (references, cycles, async loading) |
| `5xxx` | modifier, script and runtime-data problems | `ACT 5007..5532`, `EVE 5025..5052`, `SNK 5007/5008`, `Script 5003..5168`, `TBL 5046/5047`, `VIS 5083`, `GRP 5029` |
| `5500..5599` | data-version problems: `FAT` "too recent for this LyN version", `WAR` "too old" | `EVE FAT 5501..5504`, `VIS WAR 5501`; the same text pattern at `K3D FAT 0012..0014/0216..0218`, `WORld FAT 0101..0103`, `ViD FAT 4021/4022` |
| `6xxx` | the platform audio and vegetation back ends | `Sound ERR 6000..6017` (XAudio2), `VEG 6100` |

Two rules the lines follow: a loader that meets a newer data version prints the *data version* and the *maximum supported* (`(data version : %d, max supported : %d)`), and a missing resource prints its key with `$k`. Both could be reproduced exactly with a `logCoded(tag, severity, code, fmt, ...)` helper whose output is `[Tag]SEVNNNN: text`.

## 5. What it enables

- **Names for the engine's modules and their casing**: the tag list above is the module-code list as the code spells it (`ConFiG`, `WORld`, `BIGfile`, `LiveMoveBank`).
- **A logging layer with the original lines** (facelift wave 3): `engine/src/Gear/Logging/Log.h` has `LOG_INFO/WARN/ERROR` with a free format. A `[Tag]SEV####` layer would keep the original text for the lines our code can reach. Only 3 of them are in the PS4 build and 19 in the PC build; the 117 of the JD4 sample show what the missing `final`-build lines look like, but a line is only added where our code mirrors the original condition (a `[V]` address in the PC exe), never from a text alone.
- **Not enabled**: knowing *when* a line fires. The conditions are in the code, not the strings; the PS4 file has no function names to find them.

## 6. The register: every coded line this port writes (wave 3d)

The layer: `Gear::logCoded(tag, severity, code, fmt, ...)` writes `[Tag]SEV####: text` and a newline to stderr ([../conventions.md](../conventions.md) section 8). A line the **original** has keeps its tag, code and text exactly; our own lines take the codes **9000 to 9999**, a range the original does not use in any tag. Fired where our code mirrors the original's condition, never from a text alone; the exe address is at the call. **Port logging deviation** ([../deviations.md](../deviations.md) 16 to 18): the exe's lines go to a sink that is empty in retail (`FUN_006DD740` formats into a local buffer through `FUN_006DD6F0` and returns; the spy wrappers call `FUN_00403CA0`, a bare `ret`), so none is ever visible in the original; this port writes them.

### 6.1 The 19 lines of `ZOMBI.exe`

| tag | sev | code | text | exe | our site | status |
|---|---|---|---|---|---|---|
| SNF | ERR | 1006 | `Global SNF is not enabled on WORLD !n` | 0x7383D4 (`FUN_007383B0`), 0x737E1D (`FUN_00737DB0`: per field, `flags & 0x40`) | `LyN/Sound/SoundWorld.cpp` `updateFields` (the field flag `0x40`) | **written**, once per field (the exe writes it at every update) |
| GRP | ERR | 5029 | `GRP modifier $k%08X contains a hole.` | 0x7E0FD4 (the group loader `0x7E0D40`: a member reference equal to the null key `DAT_00D93604` = 0; the key is the group file's) | `LyN/Objects/Object.cpp` (constructor) | **written** once per null member; tested by `zd_dump --check-log-format` |
| Loading | ERR | 0006 | `SwapRef file $k%08X can't be found in project` | 0xB88368 (`FUN_00B881F0`, the loader's key swap) | none | **not mirrored**: the loader's key swap from a `SwapRef` file is not in this port and no shipped data reaches it (deviations.md T260 (5), OT-0465: the resources hold no `.swp` file) |
| Sound | ERR | 6000 | `XAudio2 Init() has failed. Check your DirectX version !` | 0x5C195D (`FUN_005C1940`: the error code at `+0x1858`, anything but 2, 3, 4) | `Host/Platform/MacOS/Audio.cpp` (`AudioComponentInstanceNew` fails) | **written**; which CoreAudio step plays which XAudio2 step is [I] (deviations.md 18) |
| Sound | ERR | 6001 | `XAudio2 failed to create mastering voice !` | 0x5C196B (code 3) | the same file (the render callback, `AudioUnitInitialize` or `AudioOutputUnitStart` fails) | **written** [I] |
| Sound | ERR | 6002 | `XAudio2 failed to get device details !` | 0x5C1964 (code 4) | the same file (the stream format is refused) | **written** [I] |
| Sound | ERR | 6017 | `XAudio2 failed to find audio device !` | 0x45BC6D, 0x5C1972 (code 2) | the same file (no default output unit) | **written** [I] |
| Sound | MSG | 1532 | `SPY:<TAB>SCR SND_Play.` | 0xC330A7 (`FUN_00C33040`: after the instance is made) | `LyN/Sound/SLib/SlibAI.cpp` `play` | **written** under `ZD_SND_LOG` ([I]: the exe's spy has no traced switch) |
| Sound | MSG | 1535 | `SPY:<TAB>SCR SND_InstanceStop.` | 0xC32D6E (`FUN_00C32D60`, whatever the instance) | `SlibAi::stop(i32)` | **written** under `ZD_SND_LOG` |
| Sound | MSG | 1537 | `SPY:<TAB>SCR SND_InstanceParamSet idx=%d val=%.3f.` | 0xC32BC5 (`FUN_00C32B90`: ids `0x6E` to `0x7D`, idx = id - `0x6E`) | `SlibAi::instanceParamSet` | **written** under `ZD_SND_LOG`; the exe also tests that the instance exists (`0x5C4C70`), which the line's condition here does not |
| Sound | MSG | 1538 | `SPY:<TAB>SCR SND_InstanceOwnerSet $k%08X.` | 0xC32B3F (`FUN_00C32AF0`: after the destroyed-object test; the exe passes a literal 0 as the key) | `SlibAi::instanceOwnerSet` | **written** under `ZD_SND_LOG` (prints `$k00000000`, as the exe's) |
| Sound | MSG | 1539 | `SPY:<TAB>SCR SND_InstancePosSet (%.3f:%.3f:%.3f).` | 0xC32C54 (`FUN_00C32C10`) | `SlibAi::instancePosSet` | **written** under `ZD_SND_LOG` |
| Sound | MSG | 1555 | `SPY:<TAB>SCR SND_InstancePause.` | 0xC3295E (`FUN_00C32950`, whatever the instance) | `SlibAi::instancePause` | **written** under `ZD_SND_LOG` |
| Sound | MSG | 1556 | `SPY:<TAB>SCR SND_InstanceResume.` | 0xC32A1E (`FUN_00C32A10`) | `SlibAi::instanceResume` | **written** under `ZD_SND_LOG` |
| Sound | MSG | 1536 | `SPY:<TAB>SCR SND_InstanceInsertActivate idx=%d on=%d.` | 0xC3269B | none | **not mirrored**: the native is not implemented in `SlibAi` (OT-1228: 64 null table slots) |
| Sound | MSG | 1540 | `SPY:<TAB>SCR SND_InstanceSightSet.` | 0xC32CF8 | none | **not mirrored** (the same) |
| Sound | MSG | 1541 | `SPY:<TAB>SCR SND_InstanceBankingSet.` | 0xC32A68 | none | **not mirrored** (the same) |
| Sound | MSG | 1542 | `SPY:<TAB>SCR SND_InstanceHorizonSet.` | 0xC32AB8 | none | **not mirrored** (the same) |
| Sound | MSG | 1554 | `SPY:<TAB>SCR set seek time (%.3f).` | 0xC32CBA | none | **not mirrored**: `SND_InstanceSeekTimeSet` is not implemented (OT-1228) |

13 of the 19 are written, 6 are not mirrored (each with its reason above). The exe's own text ends with `\n`: `logCoded` writes the newline.

### 6.2 Our lines (the 9xxx range)

116 call sites (the 114 load and runtime warnings of section 9 of [target-structure.md](target-structure.md) the Pilot hinge frame, which a check script counts, and the function-table check of wave 8c) in 18 tags, 107 distinct codes. A key is `$k%08X` followed by its name in brackets where there is one; the exception text stays at the end. Two lines changed their severity on purpose: `[Script]ERR9001` (a script stopped at a word: was a warning) and `[WORld]ERR9003` (a world group not in any archive: was a warning). `[Pilot]WAR9018` is the one "isn't transcribed" note kept, because `tools/check_sound_navlinks.py` counts it. A line written once per call has the same code at every site that means the same thing (`[WORld]WAR9002` "object" at six sites).

| tag | sev | code | text | site | source |
|---|---|---|---|---|---|
| `WORld` | ERR | 9001 | `level state $k%08X: another level state can't be loaded (no swap)` | `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | WAR | 9001 | `object %s: component $k%08X (%s): %s` | `LyN/World/Objects.cpp` | ours |
| `WORld` | ERR | 9002 | `level state $k%08X: the swap failed` | `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | WAR | 9002 | `object $k%08X (%s): %s` | `LyN/World/Objects.cpp`, `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | WAR | 9003 | `world $k%08X (%s): %s` | `LyN/World/Objects.cpp`, `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | ERR | 9003 | `world group $k%08X (%s): not in any archive` | `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | WAR | 9004 | `render parameters $k%08X (%s): %s` | `LyN/World/Objects.cpp` | ours |
| `WORld` | WAR | 9005 | `world $k%08X: sectors not read: %s` | `LyN/World/World.cpp` | ours |
| `WORld` | WAR | 9006 | `world $k%08X: render settings not read: %s` | `LyN/World/World.cpp` | ours |
| `WORld` | WAR | 9007 | `world group $k%08X (%s): %s` | `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | WAR | 9008 | `kit world $k%08X (%s): %s` | `LyN/World/WorldGroup.cpp` | ours |
| `WORld` | WAR | 9009 | `prefetch: world group $k%08X (%s): %s` | `LyN/World/Prefetch.cpp` | ours |
| `K3D` | WAR | 9001 | `%s $k%08X (%s): %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | ERR | 9001 | `world $k%08X: %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9002 | `modifier $k%08X (%s): %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9003 | `kit world $k%08X: %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9004 | `group $k%08X (%s): %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9005 | `object $k%08X (%s): %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9006 | `render parameters $k%08X (%s): %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9007 | `event object $k%08X: %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9008 | `event tracks $k%08X (%s): %s` | `LyN/K3D/Scene.cpp` | ours |
| `K3D` | WAR | 9009 | `portal %s: fewer than 3 distinct vertices` | `LyN/K3D/Visibility.cpp` | ours |
| `K3D` | WAR | 9010 | `world $k%08X (%s): %s` | `LyN/K3D/WorldVisuals.cpp` | ours |
| `Sound` | WAR | 9001 | `zone $k%08X (%s): %s` | `LyN/Sound/SoundWorld.cpp` | ours |
| `Sound` | WAR | 9002 | `sound component $k%08X (%s) on %s: %s` | `LyN/Sound/SoundWorld.cpp` | ours |
| `Sound` | WAR | 9003 | `motion $k%08X: %s` | `LyN/Sound/SLib/System/Propagation.cpp` | ours |
| `Sound` | WAR | 9004 | `stream %s: %s` | `LyN/Sound/SLib/SLibStream.cpp` | ours |
| `Sound` | WAR | 9005 | `wave $k%08X (%s): %s` | `LyN/Sound/SLib/SLibStream.cpp` | ours |
| `Sound` | WAR | 9006 | `default.cfg: %s` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9007 | `propagation config: %s` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9008 | `micro config $k%08X: %s; no angle insert` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9009 | `scene mix $k%08X: %s; buses at 0 mB` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9010 | `switch variables $k%08X: %s; switches read 0` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9011 | `categories $k%08X: %s; playing limits unavailable` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9012 | `no SoundHeaders.bin in %s; wave headers are read from the archives` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Sound` | WAR | 9013 | `%s $k%08X (%s): %s` | `LyN/Sound/SLib/System/SLibSystem.cpp` | ours |
| `Pilot` | WAR | 9001 | `Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) %s not found` | `LyN/Pilot/NavLinks.cpp` | ours |
| `Pilot` | WAR | 9002 | `Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) source triangles not found` | `LyN/Pilot/EdgeLinkBuilder.cpp` | ours |
| `Pilot` | WAR | 9003 | `Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) destination triangles not found` | `LyN/Pilot/EdgeLinkBuilder.cpp` | ours |
| `Pilot` | WAR | 9004 | `Navlink [0x%016llX] not found` | `LyN/Pilot/Pathfinder.cpp` | ours |
| `Pilot` | WAR | 9005 | `Link [0x%016llX] already registered` | `LyN/Pilot/NavLinks.cpp` | ours |
| `Pilot` | WAR | 9006 | `Links not found` | `LyN/Pilot/NavLinks.cpp` | ours |
| `Pilot` | WAR | 9007 | `NavLinks not found.` | `LyN/Pilot/NavLinks.cpp` | ours |
| `Pilot` | WAR | 9008 | `Actor already registered : %d` | `LyN/Pilot/NavMeshManager.cpp` | ours |
| `Pilot` | WAR | 9009 | `Infinite loop detected in AStarNodeHashMap::FindNode, nodeType:%d BucketIndex:%u` | `LyN/Pilot/AstarWithFanning.cpp` | ours |
| `Pilot` | WAR | 9010 | `Error: Requested path with source position on non-navigable surface.` | `LyN/Pilot/AstarWithFanning.cpp` | ours |
| `Pilot` | WAR | 9011 | `Error: Requested path with dest position on non-navigable surface.` | `LyN/Pilot/AstarWithFanning.cpp` | ours |
| `Pilot` | WAR | 9012 | `%s` | `LyN/Pilot/NavMeshManager.cpp` | ours |
| `Pilot` | WAR | 9013 | `Tried to destroy NavMesh with ID %lld, but no NavMesh with that ID exists in the manager.` | `LyN/Pilot/NavMeshManager.cpp` | ours |
| `Pilot` | WAR | 9014 | `Tried to destroy NavMesh with ID %lld, but NavMesh associated with this ID is already NULL.` | `LyN/Pilot/NavMeshManager.cpp` | ours |
| `Pilot` | WAR | 9015 | `navigation modifier $k%08X (%s): its Pilot blob stopped at a mesh refused` | `LyN/NavigationModifier/NavModifier.cpp` | ours |
| `Pilot` | WAR | 9016 | `navigation modifier $k%08X (%s): %s` | `LyN/NavigationModifier/NavModifier.cpp` | ours |
| `Pilot` | WAR | 9017 | `world $k%08X (%s): %s` | `LyN/NavigationModifier/NavModifier.cpp` | ours |
| `Pilot` | WAR | 9018 | `a segment link's hinge frame (0x41B160) isn't transcribed` | `LyN/Pilot/Pathfinder.cpp` | ours |
| `Script` | ERR | 9001 | `$k%08X (%s) stopped at word %zu, opcode %08X: %s` | `LyN/Script/ScriptModifier.cpp` | ours |
| `AI` | WAR | 9001 | `class instance %s: %s` | `LyN/AiNative/AiNativeModifier.cpp`, `LyN/AiNative/Engine.cpp` | ours |
| `AI` | WAR | 9002 | `no %s in the archives` | `LyN/AiNative/Engine.cpp` | ours |
| `AI` | WAR | 9003 | `curve $k%08X (%s): %s` | `LyN/AiNative/UniverseConfig.cpp` | ours |
| `AI` | WAR | 9004 | `reflection: %s: %s` | `LyN/AiNative/UniverseConfig.cpp` | ours |
| `AI` | WAR | 9005 | `reflection: no %s for %s` | `LyN/AiNative/UniverseConfig.cpp` | ours |
| `AI` | WAR | 9006 | `AIFunctionsMapping.txt: %s is index %d in the file, %d in the table` | `LyN/AiNative/Engine.cpp` | ours |
| `COB` | WAR | 9001 | `game materials $k%08X (%s): %s` | `LyN/CollisionObject/COB.cpp` | ours |
| `COB` | WAR | 9002 | `collision mesh $k%08X (%s): %s` | `LyN/CollisionObject/COB.cpp` | ours |
| `COB` | WAR | 9003 | `collision object $k%08X (%s) of $k%08X (%s): %s` | `LyN/CollisionObject/COB.cpp` | ours |
| `MOTION` | WAR | 9001 | `mesh $k%08X (%s): %s` | `LyN/Motion/HitSurface.cpp` | ours |
| `MOTION` | WAR | 9002 | `game materials $k%08X (%s): %s` | `LyN/Motion/HitSurface.cpp` | ours |
| `MOTION` | WAR | 9003 | `hit material $k%08X (%s): %s` | `LyN/Motion/HitSurface.cpp` | ours |
| `MOTION` | WAR | 9004 | `hit material list $k%08X (%s): %s` | `LyN/Motion/HitSurface.cpp` | ours |
| `ACT` | WAR | 9001 | `action kit %s: %s` | `LyN/Actions/Action.cpp` | ours |
| `ACT` | WAR | 9002 | `action %s: %s` | `LyN/Actions/Action.cpp` | ours |
| `EVE` | WAR | 9001 | `$k%08X CINA track %zu cue %zu: target binding %u absent` | `LyN/Events/Tracks/CinematicTracks.cpp` | ours |
| `EVE` | WAR | 9002 | `$k%08X track %zu cue %zu: SCR %08X %s` | `LyN/Events/Tracks/Track.cpp` | ours |
| `FIRe` | ERR | 9001 | `unknown step '%s'` | `LyN/FIRe/FIRePlayer.cpp` | ours |
| `FIRe` | WAR | 9002 | `%s %#x not drawn` | `LyN/FIRe/Draw.cpp` | ours |
| `FIRe` | WAR | 9003 | `font $k%08X (%s): %s` | `LyN/FIRe/FIRePlayer.cpp` | ours |
| `FIRe` | WAR | 9004 | `can't set %s of '%s' to '%s'` | `LyN/FIRe/Movie.cpp` | ours |
| `FIRe` | WAR | 9005 | `localizer: %s` | `LyN/FIRe/Manager.cpp` | ours |
| `FIRe` | WAR | 9006 | `movie $k%08X (%s): %s` | `LyN/FIRe/Manager.cpp` | ours |
| `FIRe` | WAR | 9007 | `ActionScript: %s` | `LyN/FIRe/ActionScript/ActionScriptRuntime.cpp` | ours |
| `FIRe` | WAR | 9008 | `character %u can't be placed` | `LyN/FIRe/DisplayList/MovieClip.cpp` | ours |
| `PAR` | WAR | 9001 | `emitter $k%08X (%s): %s` | `LyN/Particles/ParticleSystem.cpp` | ours |
| `PAR` | WAR | 9002 | `particle system $k%08X (%s): %s` | `LyN/Particles/ParticleSystem.cpp` | ours |
| `PAR` | WAR | 9003 | `particle volume $k%08X: emitter $k%08X (%s): %s` | `LyN/Particles/ParticleVolume.cpp` | ours |
| `TXT` | WAR | 9001 | `text file $k%08X (%s): %s` | `LyN/Texts/DialogSDK.cpp` | ours |
| `TXT` | WAR | 9002 | `line $k%08X (%s): %s` | `LyN/Texts/DialogSDK.cpp` | ours |
| `SKL` | WAR | 9001 | `the Edge skeleton has %u joints for %u bones; not used` | `LyN/Skeleton/Skeleton.cpp` | ours |
| `Edge` | WAR | 9001 | `frame set %u is out of the animation` | `LyN/EdgeAnimation/EdgeAnimation.cpp` | ours |
| `BIGfile` | WAR | 9001 | `skipping archive: %s` | `LyN/BigFile/Archive.cpp` | ours |
| `SAV` | WAR | 9001 | `can't commit %s: %s` | `LyN/SaveGame/SaveImplementation.cpp` | ours |
| `Rabbids` | ERR | 9001 | `rabbids::PlayerManager: no actor or camera model object ($k%08X, $k%08X)` | `Rabbids/Player/PlayerManager/PlayerManager.cpp` | ours |
| `Rabbids` | ERR | 9002 | `%s: %s` | `Rabbids/Library/Library.h` | ours |
| `Rabbids` | WAR | 9002 | `reflection: a buffer: %s` | `Rabbids/Reflection/Reflection.cpp` | ours |
| `Rabbids` | ERR | 9003 | `%s: no field %s in the reflection data` | `Rabbids/Reflection/Reflection.h` | ours |
| `Rabbids` | WAR | 9003 | `save: %s: %s` | `Rabbids/Save/SaveManager/SaveManager.cpp` | ours |
| `Rabbids` | ERR | 9004 | `rabbids::PlayableActor: no m_MoveTweaks[0]` | `Rabbids/Player/PlayableActor/PlayableActor.cpp` | ours |
| `Rabbids` | WAR | 9004 | `save: %s` | `Rabbids/Save/SaveManager/SaveManager.cpp` | ours |
| `Rabbids` | WAR | 9005 | `rabbids::CharactersCyclingManager: no outfit manager for family %d (id %d)` | `Rabbids/Puppet/Outfits/CharactersCyclingManager.cpp` | ours |
| `Rabbids` | ERR | 9005 | `rabbids::PlayableActor: no m_RotationTweaks[0]` | `Rabbids/Player/PlayableActor/PlayableActor.cpp` | ours |
| `Rabbids` | ERR | 9006 | `rabbids::PlayableActor: no m_ViewTweaks[0]` | `Rabbids/Player/PlayableActor/PlayableActor.cpp` | ours |
| `Rabbids` | WAR | 9006 | `rabbids::PlayableActor: %s has %zu curves, expected %zu` | `Rabbids/Player/PlayableActor/PlayableActor.cpp` | ours |
| `Rabbids` | WAR | 9007 | `rabbids::PlayableActor: no m_flashLightTemplate ($k%08X)` | `Rabbids/Player/PlayableActor/PlayableActorFlashLight.cpp` | ours |
| `Rabbids` | ERR | 9007 | `rabbids::PlayerManager: the actor or the camera has no gamecode instance` | `Rabbids/Player/PlayerManager/PlayerManager.cpp` | ours |
| `Rabbids` | WAR | 9008 | `rabbids::PlayerManager: %zu keyboard slots, expected 128` | `Rabbids/Player/PlayerManager/PlayerManager.cpp` | ours |
| `Rabbids` | WAR | 9009 | `rabbids::PlayerManager: all %u touch zones are in use: the mouse won't answer` | `Rabbids/Player/PlayerManager/PlayerManagerInput.cpp` | ours |
| `Rabbids` | WAR | 9010 | `reflection: the class defaults: %s` | `Rabbids/Reflection/Reflection.cpp` | ours |
| `Rabbids` | WAR | 9011 | `sound trigger stock: %s` | `Rabbids/Triggers/Trigger.cpp` | ours |
| `Rabbids` | WAR | 9012 | `EVE trigger stock: %s` | `Rabbids/Triggers/Trigger.cpp` | ours |
| `Rabbids` | WAR | 9013 | `EVE dialogue stock: %s` | `Rabbids/Triggers/Trigger.cpp` | ours |
| `Rabbids` | ERR | 9014 | `rabbids::PlayerManager: no playable model object ($k%08X) for a remote player` | `Rabbids/Player/PlayerManager/PlayerManagerRemote.cpp` | ours |
| `Rabbids` | ERR | 9015 | `rabbids::PlayerManager: the remote player's actor has no gamecode instance` | `Rabbids/Player/PlayerManager/PlayerManagerRemote.cpp` | ours |
| `Rabbids` | WAR | 9016 | `co-op: the guest's player file: %s` | `Rabbids/Save/SaveManager/SaveManagerCoop.cpp` | ours |

(The tags are the original's habit: the module's code with its capitals, `WORld`, `BIGfile`, `FIRe`; the ones the original does not have are `Edge`, `PAR`, `SAV`, `SKL`, `TXT`, `Rabbids` and `AI`.)

### 6.3 The module registry (wave 8b-1)

`Gear/Logging/Module.h` is the table of the tags, one `Module` each, with the tag spelled as the lines spell it (compared without regard to case by `ZD_LOG` and by `logCoded`'s string form; a tag no module has is written as given and filed under `Host`). The original's 27 tags of section 3: `Actions` `ACT`, `BigFile` `BIGfile`, `Bink`, `Config` `ConFiG`, `Events` `EVE`, `Flexi`, `Grid` `GRI`, `Groups` `GRP`, `K3D`, `Localisation` `LOC`, `LiveMoveBank`, `Loading`, `Objects` `OBJ`, `Particles` `PAR`, `Sdp` `SDP`, `Snf` `SNF`, `Snk` `SNK`, `Subtitles` `SUB`, `Script`, `Sound`, `Tables` `TBL`, `DynamicPool` `TOOdynpool`, `Vegetation` `VEG`, `Visibility` `VIS`, `Vid` `ViD`, `World` `WORld`, `Zones` `ZON`. The tags only this port writes (section 6.2 and the single lines): `Pilot`, `AiNative` `AI`, `CollisionObject` `COB`, `Motion` `MOTION`, `Fire` `FIRe`, `Rabbids`, `Texts` `TXT`, `Skeleton` `SKL`, `SaveGame` `SAV`, `EdgeAnimation` `Edge`. Then `Shaders` (a place for the shader cache of wave 8d), `Gear` and `Host` (the plain lines and the channels with no LyN module). The trace channels are filed under a module too (`ZD_SCR_TRACE` under `Script`, `ZD_ZONE_TRACE` under `Zones`, the gamecode's under `Rabbids`...: `Trace.cpp`'s table), which is what `ZD_LOG` and the log file see. The plain lines (`LOG_INFO / LOG_WARN / LOG_ERROR`) take the module of their file's folder where the table of `tools/assign_log_modules.py` has one (wave 8b-2: `LyN/K3D` `K3D`, `LyN/FIRe` `Fire`, `LyN/Sound` `Sound`...) and `Host` otherwise. No code is renumbered.
