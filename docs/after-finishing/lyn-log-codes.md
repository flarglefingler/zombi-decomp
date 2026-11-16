# LyN's coded log lines

What LyN prints when it complains, and how the lines are built. This is a reference for a future logging layer (cleanup-plan wave 3, `Gear/` diagnostics) and for naming; it is not behaviour the game needs today. Names and structure only, from strings the original builds carry ([ps4-names.md](ps4-names.md) section 8 has the licensing note).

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
| `SNK` | | 2 | ERR | 5007-5008 | `LyN/Sound/Snk` |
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
