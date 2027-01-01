# Data optimiser: design (phase 1)

Status: 2026-11-18, read again 2026-11-30. Phase 1 (investigation and design) and phase 2 (the tool, `zd_pack`, section 12) are done, and so is the `.bfz` target (section 13, commit `b826eb13e`: the optimised data in the retail container, which the engine's own archive reader reads as it is); the pack format's own reader (on the parked `ios-spike` branch) and the residency policy (section 8) are a later phase. This is a plan for after the faithful game ([README.md](README.md)), not a spec of the original. Every number below was measured on the retail PC Data folder (531 archives, 21.06 GiB): the phase 1 numbers by single-threaded scratch programs run at `nice -n 19` outside the repository, and since phase 2 by `zd_pack stats`, which reproduces them (section 12). Claims about the exe are marked `[V]` (read in the code) or `[I]` (inferred), as in [../conventions.md](../conventions.md) section 3.

## 1. What it is for

A standalone program. It reads the retail `Data/` folder, which it never modifies, and writes its own optimised data folder somewhere else. That folder must:

- hold each unique file once;
- split textures into mip tiers that a later engine-side reader can stream;
- optionally store sound losslessly as FLAC and textures and geometry as zstd;
- rebuild every original file byte for byte (a verify mode proves this);
- for a `mobile` target, carry ASTC textures derived from the BC data.

The desktop package loads everything and ends up identical to retail.

The optimised folder is a derived artefact. It is never written into the repository, and no game data or audio is either.

## 2. How the engine reads data today

- **Archives** (`LyN/BigFile/Archive.cpp`). A `.bfz` (magic `ABE`) is laid out as:
  - a header;
  - a file table: per file `{u64 offset, u64 size, u32 key}`, then 0x60-byte name slots;
  - a folder table;
  - a chunk table: a chain of blocks, `0xC1BCE0`. Each row is `{u64 unpacked offset, u64 file offset, u64 checksum, u32 size, u32 packed size}`, and each chunk is one LZO1X block of at most 512 KiB.

  Files live in the archive's unpacked address space, and a chunk usually holds parts of several files. Format notes: `tools/zombi/bfz.py`.
- **Our loader** builds one global key index over every archive. `LyN::BigFile::Library::find` and `read` make the first archive's copy win, keep the others as fallbacks, and decode through the shared `ChunkCache`. `Archive::read(entry, offset, size)` is the ranged read that sound streaming uses (`LyN/Sound/SLib/SLibStream.cpp`, 32 KB at a time from `SndStream_*`).
- **The exe** looks a key up only in its context stack. `0xBA7AA0` is `big::ImplementationLinFSZ`, `+0x74`. The boot (`0xBA8580`) pushes `Gen_Common_*`, `Video_Common_*`, `SndStream_Common_*` and then `Mip0_Common_*`. A world's load pushes `Wor_<key>_*.lin.bfz` (`0xBA99C0`) and pops it again (`0xBA8B10`); see [../gameplay/flow/scripts.md](../gameplay/flow/scripts.md). That rule is why every level archive carries its own copy of everything it uses.
- **Textures.** The chain is `.tex` (`zd_TEX_LoadImageDesc` `0x54E730`, loader `0x54F420` → `0x54E8E0`) → `.tdt` (parser `FUN_0054F310` → `FUN_0054ECD0`), then upload: create `FUN_0054E170`, fill `FUN_0054DD70`. Format codes go through `zd_K3D_FormatToD3D` (`0x5BAA60`); see [../formats/material.md](../formats/material.md). Ours: `LyN::K3D::parseTdt` and `Host::Render::Renderer::Impl::uploadTexture` (`Host/Render/Metal/Resources.mm`). Ours creates the Metal texture with every level and uploads all of them.

## 3. Measurements

### 3.1 Duplication

| | count |
|---|---|
| archive entries (copies) | 326,258 |
| distinct keys | 213,235 |
| distinct contents (SHA-256 of the unpacked bytes) | 174,437 |
| keys whose copies differ | **0** |
| contents stored under more than one key | 8,527 |

Sizes in GiB. "Packed" is the retail LZO bytes, given to each file in proportion to its share of every chunk it touches.

| kind | unpacked | packed (disk) | unique unpacked | unique packed | copies, packed |
|---|---|---|---|---|---|
| textures `.tdt` | 14.56 | 10.24 | 3.18 | 2.19 | 8.05 |
| sound `.son` | 9.50 | 8.71 | 3.75 | 3.41 | 5.30 |
| geometry `.geo` | 2.01 | 1.30 | 1.11 | 0.72 | 0.58 |
| video `.bik` | 0.66 | 0.66 | 0.66 | 0.66 | 0 |
| everything else | 0.18 | 0.11 | 0.11 | 0.05 | 0.05 |
| **total** | 26.92 | **21.02** | 8.82 | **7.03** | 13.99 |

Archive files on disk add up to 21.06 GiB. Keeping one copy per content (7.03 GiB) is a little smaller than one copy per key (7.10, the 2026-11-14 figure) because of the 8,527 contents shared between keys.

### 3.2 Textures

There are 25,072 unique `.tdt`: 24,935 2D textures (kind 1) and 137 cube maps (kind 6).

- **Formats** (2D textures, count and MiB):
  - DXT1: 22,464, 2,074 MiB
  - DXT5: 1,999, 688 MiB
  - BC5: 436, 471 MiB
  - BC4: 25, 7 MiB
  - A8R8G8B8: 4, 7 MiB
  - L8 3, A8L8 2, DXT3 2, all tiny.
- **Mip chains.**
  - 725 textures have one level (46 MiB).
  - 24,204 have a full chain down to 4 px or 1 px.
  - 6 stop earlier.
  - Every block-compressed top level is a multiple of 4.
  - Every 2D `.tdt` parses exactly to its end.

**Bytes by the larger side of the top level** (the side rounded up to a power of two):

| up to | textures | MiB | share | cumulative |
|---|---|---|---|---|
| 64 | 13,534 | 17 | 0.5% | 0.5% |
| 128 | 3,838 | 41 | 1.3% | 1.8% |
| 256 | 2,490 | 102 | 3.1% | 4.9% |
| 512 | 2,404 | 424 | 13.0% | 18.0% |
| 1024 | 2,306 | 1,682 | 51.7% | 69.7% |
| 2048 | 353 | 977 | 30.1% | 99.8% |
| 4096 | 10 | 8 | 0.2% | 100% |

**Bytes by mip level**, over all 2D textures:

| level | share |
|---|---|
| mip 0 | 75.4% |
| mip 1 | 18.5% |
| mip 2 | 4.6% |
| mip 3 | 1.2% |
| below | 0.4% |

150,464 of the 177,770 levels are under 4 KiB.

**What a large level needs.** These are the unique texture bytes in a level's own archive, a rough upper bound on one level's texture set:

| | worst level (`Wor_ADD0B21E`, 895 textures) | median world |
|---|---|---|
| full | 505 MiB | 16 MiB |
| mip 1 and smaller resident | 128 MiB | |
| mip 2 and smaller only | 34 MiB | |

### 3.3 Compression samples

The samples are every 25th unique `.tdt` (1,002 files, 116 MiB), every 12th `.geo` (888 files, 85 MiB) and every 40th unique `.son` (244 files, 110 MiB of PCM). Sizes are percent of the unpacked bytes. Decode speed is single-threaded on the development Mac, in MB/s of output.

| | retail | LZO1X-1 | LZO1X-999 | zstd 3 | zstd 9 | zstd 19 | zstd 19, one frame per mip level |
|---|---|---|---|---|---|---|---|
| `.tdt` | 70.4% | 73.9% | 66.5% | 61.9% | 59.4% | 55.0% | 55.5% |
| `.geo` | 64.1% | 76.3% | 60.5% | 55.1% | 54.0% | 46.6% | n/a |

- **zstd 19 against retail.** Textures are 22% smaller (21% with a frame per level), geometry 27% smaller.
- **Decode speed.**

  | | LZO | zstd 19 | zstd 19 per level |
  |---|---|---|---|
  | textures | 875 | 854 | 833 |
  | geometry | 1,119 | 550 | n/a |

  So zstd costs nothing on textures and about half the speed on geometry, still far above disk speed. Splitting textures per level costs 0.5 points of ratio.
- **FLAC -8 on the PCM** is lossless; 20 of 20 round-trips were bit-exact. It comes to **45.4% of the PCM**, not the 23% in the brief: voice (`VO_`, `AI_`) 36%, music 63%, effects 43–64%. The sample happened to draw most of its voice from the level archives rather than `SndStream_*`, so the overall figure is an estimate from about 3% of the sound. The command-line decoder, including process start per file, runs at 87 MB/s, a lower bound for libFLAC; a voice streams at 64 KB/s.

### 3.4 Projected sizes (GiB)

| package | textures | sound | geometry | video + other | total |
|---|---|---|---|---|---|
| retail | 10.24 | 8.71 | 1.30 | 0.77 | 21.06 |
| one copy per content, retail LZO | 2.19 | 3.41 | 0.72 | 0.71 | **7.03** |
| + zstd 19 (textures per level) | 1.76 | 3.41 | 0.52 | 0.71 | **6.4** |
| + FLAC | 1.76 | ~1.70 | 0.52 | 0.71 | **~4.7** |
| mobile, BC, no mip 0 for tiered textures | ~0.55 | ~1.70 | 0.52 | 0.71 | **~3.5** |
| low-end, mip 2 and smaller only | ~0.25 | ~1.70 | 0.52 | 0.71 | **~3.2** |
| **measured, phase 2: the desktop pack** (zstd 19, FLAC, top level held back) | | | | | **4.44** |
| **measured: the same without the `mip0_*` segments** | | | | | **3.28** |
| **measured: the mobile pack** (ASTC from BC, otherwise the same settings) | 1.78 | 1.47 | 0.53 | 0.71 | **4.50** |
| **measured: the mobile pack without the `mip0_*` segments** | | | | | **3.30** |

The phase 2 pack (section 12) came out at 4.44 GiB (4.43 GiB of segments and a 12 MiB index), of which the held-back top levels are 1.16 GiB, so a package without them is 3.28 GiB, smaller than projected.

Corrections to the brief's estimates:

- "with FLAC about 4.5": nearer **4.7**.
- "with zstd about 3.9": nearer **4.7** (FLAC and zstd together).
- "mobile without the top mip about 2.5": not reachable losslessly. Sound is then about half the package. Only a lossy sound codec would close that gap, and that is a separate, non-faithful decision (section 10).

ASTC changes the texture column (section 7).

## 4. What the original does with a top mip (the Wii U path in the PC exe)

The PC exe carries the Wii U's top-mip streaming, but it is switched off. Everything below comes from a Ghidra pass (read-only); Ghidra's names are given as Ghidra has them.

- **The name.** The only `"Mip0_"` string is at `0xD14D34`, read by `FUN_00BACE70`, which picks an archive's I/O class parameters from its file-name prefix: Mip0_ (2,2,3,2), SndStream_ (2,1,4,1), Video_ (3,0,5,3), anything else (3,5,3,0). `[V]`
- **Pushed at boot, ignored.** The boot pushes the Mip0 archive as type 3 and ignores the result, so a missing `Mip0_Common` (as on PC) is harmless. `[V]`
- **No `.mip0` string** exists in the exe. `[V]`
- **The gate is a constant 0.** `DAT_00d93600` has two readers and no writer, and is 0 in the image. `FUN_0054F2F0` passes `DAT_00d93600 != 0` into the `.tdt` parser; `FUN_0045BE40` calls `FUN_00479D90` only when it is set. **On PC every `.tdt` loads in full and nothing is ever deferred.** `[V]`
- **What the gate would do.** With the flag set, `FUN_0054EC00` defers a texture's first kept level when that level is at least 128 in width or height and the texture has at least 2 levels. The level gets no allocation, its bytes are skipped, and its stream position is kept. `FUN_0054ECD0` then sets tex+0x34 and writes a 0x18-byte record at tex+0x3C: format, width, height, offset, stream position, the `.tdt` key. **The `.tdt` key and an offset locate the deferred level; no separate mip0 key is stored on PC.** `[V]`
- **Use counting.** `FUN_004A0E50` counts a texture's users in tex+0x38, only when +0x34 and +0x35 are set.
  - Count 0 → 1 (`FUN_00479E10`): if the texture is not resident (tex+0x36), its index (tex+0x48) is queued on the manager's request list (+0x1C); if it is resident, it is taken out of the manager's map at +0x38.
  - Count 1 → 0 (`FUN_00479EC0`): a resident texture is put into that map with `DAT_00d93db8` (a stamp, `[I]`); a pending one is unqueued and its request (tex+0x40) cancelled. `[V]`
  - That map looks like the eviction-candidate list `[I]`.
- **What triggers it.** Distance. `FUN_004BE980`, called from the per-frame visibility update `FUN_00480830`, queries the objects in a 6.0 sphere around the camera and tests them at 5.0. It double-buffers object flags `0x400000` / `0x800000` and adds or removes a use on every deferred texture of their materials: enter at 5 m, leave at 6 m `[I]`. No screen-size or mip-bias metric was found.
- **The manager** is `DAT_00d93db4` (constructor `FUN_004797E0`). Its budget at +0x48 defaults to 64 MiB and is set from `K3D_TextureMemorySize` (`FUN_00479C80`; read in `FUN_00600630`, default `0x40000` MB, effectively unlimited). No reader of the budget was found. `FUN_0047A3B0` is the load loop: for each texture, big vt+0x10 with the `.tdt` key and callback `0x54F2F0`, then create and upload (`0x54DD70`), then free the CPU copy (`0x54D590`). `[V]`
- **What is drawn while the level is missing.** `FUN_0054E170` creates the D3D texture once, full size, with (mips − skip) levels. The upload walks the level pointers (`FUN_0054DB70`), so a deferred level is presumably left empty `[I]`. No MinLOD or MAXMIPLEVEL clamp tied to the deferral was found, and no crossfade. When the level arrives the switch is presumably instant (pop-in) `[I]`. The code that services the request list (reads the tex+0x3C record, fetches the level, sets tex+0x36, fills level 0) is not in the PC exe (4.1).
- **Other knobs.** The `skipmips[:n]` command-line option (`FUN_005FEA10`, `DAT_00d93db0`) drops the top n levels through tex+0x58 (`FUN_00479A60`). `K3D_TextureLodBias` (`DAT_00d9726c`) is a global sampler LOD bias, applied by `0x54D430` → `0x54D970`. `[V]`
- **The `.tdt` header**, as `FUN_0054ECD0` reads it: u32 version, u8 format, u8 mip count, **u8 flags** (bit 1 cube, six faces; bit 8 an alternate one-blob path, `FUN_0054E6C0`), u8 unknown, a skipped byte, then a u8 face count when the version is above 1. [../formats/material.md](../formats/material.md) calls the two bytes after the mip count "u16 0"; that line should be corrected in a later commit. `[V]`
- **The Wii U data, compared read-only.** It is in `references/ZombiU/content/lynfsatest/BinCafe/`. `Mip0_Common_0/1.lin.bfz` hold 7,026 `<texture>.mip0` entries with sequential keys from `0x0F700001`. Those keys are not derived from the `.Cafe.tdt` keys, and neither the `.tdt` nor its reference table names them. How the Wii U maps a texture to its `.mip0` is open; tex+0x5C is the one unexplained `.tex` field. Nothing of the Wii U data is reused.
- **Footage.** No Wii U footage was checked frame by frame: none is on the development machine, and fetching some was outside phase 1's read-only scope. Pop-in versus crossfade stays `[I]` (pop-in) until a capture is examined.

### 4.1 The second look: the code that would load a held-back level (2026-11-18)

A time-boxed pass (about half an hour of the hour allowed) for the half of the mechanism the first pass didn't find: the code that services the pending list, reads the `+0x3C` record, fetches the level and marks the texture resident. **It is not in the PC exe.** What was searched, and what was found:

- **The manager has no function table.** Its constructor `FUN_004797E0` zeroes every field and sets the budget (`+0x48` = `0x4000000`, 64 MiB). Its methods are plain calls with the manager as `this`. The fields that matter here [V]:
  - `+0x1C`/`+0x20`: the pending list, u16 texture indices, and its count;
  - `+0x2C`/`+0x30`/`+0x34`: a second list of u16 indices, with count and capacity;
  - `+0x38`: the unused-but-resident map;
  - `+0x40`: a count of requests in flight.
- **The pending list.** Pushed by `FUN_00479E10` and removed from by `FUN_00479EC0`, both from the use counter `FUN_004A0E50`. The only other function that reads it is `FUN_0047A1D0`, which copies a pending texture's index into the second list. **`FUN_0047A1D0` has no reference at all**, no call and no data reference: the step that would hand a texture to a loader is unreachable [V]. The second list is otherwise only freed (`FUN_004798F0`).
- **The request in flight.** `tex+0x40` is a request object. `FUN_0054E690` cancels it (`FUN_00B75510`, whose only caller this is) and drops its count. `FUN_00479EC0` decrements the manager's `+0x40` when it cancels one. Nothing in the 229 functions searched (every function that references the manager `DAT_00d93db4`, every function of the manager's block `0x479000`–`0x47B200`, and every function of the texture block `0x54D000`–`0x550000`) stores a request into `tex+0x40`, or raises the manager's `+0x40` [V within that set].
- **The record.** The `0x18`-byte record at `tex+0x3C` (format, width, height, the level's stream offset, the stream position from the stream's vt+`0x28`, the `.tdt` key) is written by `FUN_0054ECD0` and read by no function of that set [V within that set].
- **The resident flag.** `tex+0x36` is only ever cleared: by the texture's constructor `FUN_0054D120` and by `FUN_004A0EE0`. A scan of the exe's code bytes for every `mov byte [reg+0x36], 1` finds two, both in other systems (`FUN_00AC95C0`, a list, and `FUN_00B40300`, a rasteriser) [V]. A store through a byte register (`mov [reg+0x36], al`) was not scanned [I].
- **The gate.** `DAT_00d93600` has its two readers (`FUN_0054F2F0`, `FUN_0045BE40`) and no writer [V, from the first pass].
- **The upload.** `FUN_0054DD70` (with its level-pointer reader `FUN_0054DB70`) is called by the load loop and by seven other functions (`FUN_004818C0`, `FUN_00484F20`, `FUN_004B7130`, `FUN_004B7AE0`, `FUN_00523F20`, `FUN_00798300`, `FUN_00798C50`). None of them reads the record or the resident flag; they build or refresh other textures (debug and placeholder textures, projector and video textures) [V].

**Verdict.** The PC exe carries the requesting half of the Wii U's streaming: the hold-back (`FUN_0054EC00`), the record, the use counts, the pending list, the cancel and the bookkeeping. It does not carry the loading half: the hand-off to a loader, the fetch of the held-back level, the fill of the level and the resident flag. Presumably that half was a platform file left out of the PC link, and the one function that called into it (`FUN_0047A1D0`) is left behind without a caller [I]. **The engine side will be written fresh**, modelled on what is there:

- `FUN_0054EC00`'s test for which level to hold back;
- `FUN_004BE980`'s camera distance for when to want it (5 m in, 6 m out);
- `FUN_004A0E50`'s use counts and the pending list for which textures wait;
- the manager's budget (`+0x48`, set from `K3D_TextureMemorySize`) for how much may be resident.

What is drawn while a level is missing, and whether the original popped or crossfaded, can't be read from the PC exe. It stays open: there is no Wii U footage to check (section 11).

**Consequence for the design.** The original's mechanism is per texture:

- one deferred level, the first one, when it is at least 128;
- a stream position into the texture's own pixel file;
- use counting from a camera-distance query;
- a manager with a budget and an eviction list.

We extend that mechanism and do not build a second one:

- **deferral depth.** Defer one level (as the exe does) or two levels (mip 0 and mip 1).
- **class policy.** The exe defers every texture of 128 or more; our classes (section 6) keep some textures whole.
- **tiers.** The deferred levels' bytes live in tier segments instead of in the `.tdt`'s own stream.
- **residency.** Requests are prioritised by distance within a memory budget.

The desktop target never sets the gate, so its path is the retail one.

## 5. The on-disk layout

Built in phase 2 (section 12); the code is `engine/src/Host/DataPack`, whose headers say the same in more detail.

### 5.1 The folder

```
<output>/
  zdpack.index          the index (below), written last, under a temporary name, then renamed
  base_000.seg ...      every non-texture content, every texture's header, and the always-resident levels
  mip1_000.seg ...      tier Mip1: the half-size level, when two levels are held back
  mip0_000.seg ...      tier Mip0: the top level of tiered textures
  video_000.seg ...     .bik, stored as is
```

- **Segments** are append-only files of at most 1 GiB, so a store or file system with size limits copies them easily.
- **Grouping** is by tier and kind. A reduced package (`--omit-held-back`) has no `mip0_*` (or `mip1_*`) segments: the index still lists those chunks, marked absent.
- **An unfinished run** leaves segments and no index, so it is never taken for a pack; the next run removes our segment files (and only those) first. A folder holding a finished pack is refused unless `--replace` is given.

### 5.2 The index

One file: a 16-byte header (magic `ZDPK`, version 1, packed and unpacked sizes) and one zstd frame of little-endian tables (`PackIndex`, `DataPack/PackIndex.h`).

- **Header.** The target (`desktop` or `mobile`), the package settings (held-back levels, FLAC, the lossy flag and its quality, the zstd level, whether held-back levels were left out), the texture policy table as it was used (section 6, as text), and the source summary: archive count, total bytes, a SHA-256 over the sorted (archive name, size) list.
- **Segments.** File name and size.
- **Archives.** One row per original `.bfz`: its name and its run of entries. With the maintainer's decision (5.4: files, not archives), the archives' raw headers and tables are not kept; the rows keep each key's archives, which is what the exe's per-archive lookup rule needs (section 8).
- **Entries.** One per archive entry (326,258): key, name, content.
- **Contents.** One per unique content (174,437): SHA-256 of the original bytes, the original size, the size the reader returns (different for a transformed content), the kind (texture, sound, geometry, video, other), the transform (none, ASTC from BC, lossy sound), the texture class, the `.tdt` format byte as stored, and its run of chunks.
- **Chunks.** One per stored piece:

  | field | |
  |---|---|
  | segment | `0xFFFFFFFF` when the package left it out |
  | offset, stored size, original size | |
  | codec | raw, zstd, FLAC, Vorbis |
  | role | whole, texture header, texture level, texture tail, wave prefix, wave PCM, wave suffix |
  | tier | Base, Mip1, Mip0 (Mip2 and smaller are Base: always resident) |
  | mip level | for a texture level |
  | XXH64 of the stored bytes | |

### 5.3 How each kind is stored

- **Textures.** The `.tdt` is cut at its own level boundaries:
  - one chunk for the 0x20-byte resource header and the 14-byte `.tdt` header;
  - one chunk per mip level (and per cube face's level), including the level's 4-byte size prefix;
  - one chunk for the tail (the reference table), when there is one.

  Each chunk is a zstd frame, or raw when zstd is not smaller. The tier is a property of the chunk row, not of the layout, so moving a tier boundary later moves pieces between segment families and never changes the format. A cube map's faces stay in Base.
- **Sound.** A `.son` is split three ways:
  - the 0x20-byte resource header plus every RIFF byte up to the `data` payload (`LySE` and `fmt ` included);
  - the PCM payload as a FLAC stream (level 8) with a seek table of one point per second;
  - any bytes after the payload.

  Rebuilding is concatenation, and it is exact because FLAC is lossless on 16-bit PCM (the multichannel stems of 3 to 6 channels fit FLAC's 8). A ranged read decodes from the seek point before the range (`flacDecodeRange`), which is what a streamed wave's 32 KB reads need. The optional `--lossy-sound Q` stores the payload as Ogg Vorbis at quality Q instead, for evaluation only; it is never the default, and its contents are marked as transformed.
- **Geometry and the rest.** zstd frames of at most 512 KiB each, so a ranged read decodes only what it touches.
- **Video.** Raw. Bink is already compressed and no `.bik` is duplicated.

### 5.4 Hashes and verify

- **Identity** is SHA-256 of each original file's bytes (CommonCrypto on macOS; a portable implementation elsewhere, which the tests check against the published vectors and against CommonCrypto). **Load integrity** is XXH64 per stored chunk, checked on every read.
- **`verify`** rebuilds every content from its chunks and compares its SHA-256 with the digest the index recorded from the original. A transformed content (ASTC, lossy sound) is checked by its chunks' checksums and by parsing as a `.tdt` or wave; a content with a tier left out is counted as absent. With `--data`, every retail archive entry is read again through `LyN::BigFile::Archive` and its SHA-256 compared with its content's digest, and the archive list with the index's: the pack against the source, not only against itself.
- **Decided (2026-11-18): every original file, byte for byte, not every `.bfz`.** The retail archives can't be rebuilt byte for byte without the retail compressor: no stock LZO setting reproduces the retail chunks (LZO1X-1, 1_11, 1_12, 1_15 and LZO1X-999 at levels 1–9 were tried on sampled chunks; retail lies between LZO1X-1 and LZO1X-999 level 1), and the chunk table's `u64 checksum` (a 32-bit value) is neither CRC-32 nor Adler-32 of the packed or unpacked chunk. The game reads files, so files are what is proved.

## 6. Texture classes and the tier rule

The class of a texture is decided by what references it, read from the reference tables of every resource (section 2 of [../formats/material.md](../formats/material.md)) and, for materials, from the parsed `.mta` (`tools/zombi/material.py`, layer classes and slots). File names are not used.

**The graph.** Every `.tdt` is referenced only by `.tex` (25,306 of 25,306). A `.tex` is referenced by:

| referrer | `.tex` count | what it is |
|---|---|---|
| `.lml` | 19,720 | lightmaps |
| `.mta` | 4,807 | materials |
| `.feu` | 730 | FIRe UI |
| `.lig` | 167 | light cookies |
| `.lns` | 14 | lens flares |
| `.reflx` | 15 | gamecode reflection |
| `.rdp` | 7 | render parameters |
| `.tre` | 6 | event lists |
| nothing | 12 | the fonts' pages, which a `.ffd` loads by name; the launch screen; a debug texture |

A `.mta` is referenced by `.mat` and `.reflx`. A `.mat` is referenced by `.geo`, `.vii`, `.mtn` and `.lod` (world), by `.pam` (particles) and by `.reflx` (gamecode-spawned: decals, impacts). The 3,714 `.mta` reached this way all parse.

**The rule.** A texture used in several ways takes the strictest class. Order, strictest first:

`ui`, `screen`, `unreferenced`, `gamecode`, `material-other`, `particle`, `lightcookie`, `world`, `lightmap`

The table below is the policy, written as data in the tool (`kTexturePolicy`, `DataPack/TexturePolicy.cpp`). The counts are `zd_pack stats`' (phase 2): every texture including the 137 cube maps; "unpacked GiB, all copies" counts each copy's bytes before LZO. They differ a little from phase 1's scratch script, which stopped reading a material at its first class it didn't know: the engine's own material reader (`LyN::K3D::parseMaterial`) reads every layer, so 21 more textures meet a screen-space layer, and the cube maps (which the lights' `.lig` name) are now counted as light cookies.

| class | detected by | rule | textures | MiB unique | unpacked GiB, all copies | held back (one level) |
|---|---|---|---|---|---|---|
| `ui` | `.tex` referenced by `.feu` | whole, Base | 690 | 36 | 0.04 | 0 |
| `screen` | `.rdp`, `.lns`, `.tre`, or a material with a `PostProcessMask`, `LDRBloom`, `Refraction` or `SimpleSprite` layer | whole | 114 | 73 | 1.01 | 0 |
| `unreferenced` | no referrer (font pages, launch screen) | whole | 12 | 4 | 0.00 | 0 |
| `gamecode` | only `.reflx` (spawned decals and impacts, a HUD font) | whole, for now | 58 | 96 | 0.40 | 0 |
| `material-other` | material used only by an `.mta` library or other referrers | whole | 15 | 8 | 0.51 | 0 |
| `particle` | material reached only through `.pam` | whole up to 512, tiered above | 79 | 76 | 0.30 | 20 (50 MiB) |
| `lightcookie` | `.lig` | tiered | 151 | 11 | 0.01 | 14 (2 MiB) |
| `world` | material on `.geo`, `.vii`, `.mtn`, `.lod` | tiered | 4,345 | 2,570 | 11.91 | 4,286 (1,925 MiB) |
| `lightmap` | `.lml` | tiered | 19,608 | 386 | 0.38 | 6,381 (277 MiB) |

The particle threshold of 512 keeps 49 particle textures (about 8 MiB) whole and tiers 30 large atlases (about 68 MiB, mostly the 2048 blood and debris sheets).

**The size floor is the exe's own.** A level is held back only if it is at least 128 in width or height and smaller levels follow it, which is `FUN_0054EC00`'s test; a cube map is never tiered. With one held-back level, 10,701 textures have their top level held back (2,253 MiB of level bytes); the rest of the texture bytes, 998 MiB of 3,251 (30.7%), stay resident.

**How many levels are held back is a package setting** (decided 2026-11-18): `--held-back N`, 0 to 2, default **1**, the top level only, as the exe defers one level. 2 holds back the half-size level too (tier Mip1), for the low-end package of 6.1. The index records the setting.

**So yes: classification is possible from the data alone.** Every texture reaches a class through reference tables and material parsing. Only `gamecode` is conservative: a reflected field's name would tell a HUD texture from a decal, and refining that is a phase 2 option.

### 6.1 How many tiers

Over the tiered textures' bytes:

| level | share |
|---|---|
| mip 0 | 75.0% |
| mip 1 | 18.7% |
| mip 2 | 4.7% |
| mip 3 and smaller | 1.6% |

| resident set (all textures, floor 128) | share of texture bytes | worst level |
|---|---|---|
| everything | 100% | 505 MiB |
| without Mip0 | 27.4% | 128 MiB |
| without Mip0 and Mip1 | 9.2% | 34 MiB |
| a fourth tier: mip 3 and smaller only | 4.7% | not measured per level |

**Recommendation: three tiers (Mip0, Mip1, Mip2+).**

- **Two tiers** remove the low-end option: 27% resident instead of 9%.
- **A fourth tier** saves 4.5 more points of texture bytes at one-eighth resolution, which looks broken even on a phone.

Because every level is its own chunk, moving to two or four tiers later is a policy change, not a format change.

## 7. Target formats

- **`--target desktop`** keeps every BC byte as retail. It is the master and the verify path.
- **`--target mobile`** decodes each BC level exactly to RGBA8 (BC1–5 decoding is specified, so this step is lossless) and re-encodes it as ASTC per level. The BC master stays the source of truth; ASTC is a second, lossy generation.

### 7.1 Block sizes, measured

ASTC 4×4 is 8 bits per pixel (BC1 is 4), 5×5 is 5.12, 6×6 is 3.56, 8×8 is 2. The policy table's block sizes (per class, and per role for normal maps and `_ENC` maps; `DataPack/TexturePolicy.cpp`) were measured in phase 2 with `zd_pack astc-sample --every 25`: 998 BC textures, each level decoded from BC and encoded with astcenc 5.7.1 at effort 60 (medium), the top level decoded again and compared with the BC decode. Sizes are every level's; "ratio" is ASTC over BC.

| class, role, retail format | n | ASTC | ratio | PSNR mean (min), dB | other |
|---|---|---|---|---|---|
| world colour, DXT1 | 72 | 6×6 | 0.90 | 40.2 (28.8) | cut-out alpha: 0 texels flip at 0.5 |
| world colour, DXT5 | 12 | 6×6 | 0.45 | 36.3 (30.0) | alpha 37.9 dB |
| world normal, BC5 | 19 | 5×5 normal layout | 0.64 | 42.9 (34.2) | mean normal error 0.93° |
| world normal, DXT1 (RGB) | 23 | **6×6** (was 5×5: 1.29×, 44.0 dB) | 0.90 | 41.7 (32.1) | |
| world `_ENC`, DXT1 | 45 | **6×6** (was 5×5: 1.29×, 46.1 dB) | 0.90 | 42.5 (33.8) | |
| world `_ENC`, DXT5 | 5 | **6×6** (was 5×5: 0.64×, 45.6 dB) | 0.45 | 42.0 (39.3) | |
| lightmap, DXT1 | 748 | 6×6 | 0.91 | 40.5 (29.8) | |
| lightmap, DXT5 | 36 | 6×6 | 0.45 | 38.5 (29.6) | |
| particle, DXT5 | 2 | 5×5 | 0.64 | 39.7 (37.1) | |
| ui, DXT1 / DXT5 | 8 / 20 | 4×4 | 2.00 / 1.00 | 68.8 / 49.9 | |
| all 998 | | | **0.80** (0.91 before the 6×6 rows) | | 1.38 s per megapixel of top level, one thread (every level included) |

What it says:

- **ASTC gives little size saving over BC (0.80×).** Its purpose is that iOS and Android GPUs can sample it; the mobile package's size comes from leaving tiers out, not from the format.
- **The 6×6 rows (decided 2026-11-18).** The `_ENC` maps and the RGB normal maps stored as DXT1 came out 1.29× larger at 5×5 in the first run, because a 4-bit-per-pixel source gains nothing from a finer block. They are 6×6 now (the role rows of `kTextureRoles` match on the source format: a BC5 normal map keeps 5×5 in the normal layout), at 0.90× and 42 dB. `zd_pack_tests` checks every row of the table.
- **The cut-outs.** `zd_pack cutouts` lists the 385 textures that an alpha-tested layer (BasicRabbids or SplashRabbids flag `0x40`, USE_ALPHATEST) uses as its diffuse: 214 DXT1, 170 DXT5 and 1 DXT3; 344 are world textures. `zd_pack astc-sample --cutouts` encodes all of them and counts the texels whose alpha test at 0.5 gives another answer after ASTC:

  | format | flipped texels |
  |---|---|
  | DXT1 (214) | **0** |
  | DXT5, world | 0.35% |
  | DXT5, particles | 0.12% |
  | DXT5, screen | 0.52% |

  BC1's one-bit alpha comes through ASTC exactly. The DXT5 cut-outs move by a texel where their alpha is soft. **They still need a look on screen** (section 11). The list for that look is the tool's output; it is not in the repository.
- **Time.** A full mobile pack would encode about 4.2 gigapixels of top levels, about 80 minutes on one thread or about 10 on eight, at effort 60. The full mobile pack has not been run; the unit tests pack and verify a synthetic mobile pack.

**Encoder.** Arm's `astcenc` (Apache-2.0), built from the 5.7.1 release into `~/.cache/zdecomp` (outside the repository) and linked statically when found. Basis Universal (UASTC, KTX2) would give one package that transcodes to ASTC or BC7 at load; it isn't needed, because desktop keeps BC exactly, and it adds a run-time transcoder. It stays an alternative only.

### 7.2 What the renderer would need (described only; nothing changed)

- **A format table from the format byte to a Metal pixel format.** `metalFormat` and `srgbFormat` in `Host/Render/Metal/Resources.mm` map the exe's codes (0, 9, 10, 11, 18, 19, 31, 32). ASTC needs new codes outside the exe's set. The pack uses 0x80 plus the block size for colour (0x84, 0x85, 0x86, 0x88) and 0x90 plus the block size for a normal map in ASTC's normal layout (0x94 to 0x98), ours (`DataPack/TextureLayout.h`); each maps to `MTLPixelFormatASTC_{4x4,5x5,6x6,8x8}_LDR` and its `_sRGB` form. The sRGB rule (tex flags, `0x54E170`, `0x5A9630`) is unchanged.
- **Normal maps.** The shaders' BC5 path (`USE_NORMALMAP_BC5`: `convertNormalMap` mode 2 in `engine/shaders/rabbids/basic.hlsli`, `kSfxBc5` in `SfxMat.hlsl`, `kProjBc5` in `ProjectorMaterial.hlsl`) reads `.rg` and rebuilds z. ASTC "normal" mode stores X in RGB and Y in alpha, so the read becomes `.ga`. The cleanest fix is a texture swizzle in `uploadTexture` (`MTLTextureSwizzleChannelsMake(Red, Alpha, Zero, One)`), which leaves the shaders unchanged. The DXT1 RGB normal maps switch to mode 2 only if they are converted to two-channel ASTC; otherwise they stay mode 1 with RGB ASTC.
- **`DXT1_ALPHATEST`.** BasicRabbids flag `0x40` with a DXT1 diffuse (`0x4FFDC0`) assumes BC1's 1-bit alpha. Measured (7.1): no DXT1 cut-out texel flips its alpha test after ASTC, so the variant needs no change; the DXT5 cut-outs move by a texel at soft edges, and both want a look on screen.
- **BC4 and L8 swizzles** (`rrr1`) stay as they are, on the ASTC luminance texture.
- **Partial residency.** On Metal, a level that was never filled must not be sampled. Section 8 covers this.

## 8. What the engine would need (a later phase, not built now)

- **A pack reader in `LyN/BigFile`** with the `Library` interface: `find`, `read`, `nameOf`, `keyByName` and the ranged `Archive::read`. It is chosen at start-up when the data folder holds `zdpack.index`, and reads chunks through the existing `ChunkCache` with a zstd or FLAC decoder in place of LZO. Nothing above `BigFile` changes for the desktop target: every read returns the original bytes.
- **Faithful visibility.** The index keeps each key's archives, so the reader can still apply the exe's "commons plus the current level" rule if a check needs it. Our loader today uses a global index.
- **Texture tiers.** The PC exe has the requesting half of the original's mechanism but not the loading half (4.1), so the loading half is written fresh, on the requesting half's model:
  - the `.tdt` parser takes the deferral path (`FUN_0054EC00`'s test, plus our class policy and a deferral depth of 1 or 2 levels);
  - the texture records which levels are missing;
  - use counts come from the same camera-distance query (`FUN_004BE980`: 5 m enter, 6 m leave), extended by a priority (distance, then size);
  - the manager (`DAT_00d93db4`'s budget and eviction map) promotes Mip1, then Mip0, within a byte budget and demotes on a low-memory event.
- **Residency policy, to be specified then.**
  - Base and Mip2+ are always resident.
  - Mip1, then Mip0, are promoted nearest-first within the budget.
  - A low-memory event (`didReceiveMemoryWarning` on iOS, `os_proc_available_memory()` below a margin) demotes Mip0 first, then Mip1, from the farthest texture first.
  - The budget is measured on the device, never assumed.
- **What is drawn while a level is missing.** Matching the exe means no crossfade. On Metal the clean form is a texture view over levels 1..n (`newTextureViewWithPixelFormat:textureType:levels:slices:`), or the sampler's `lodMinClamp`, swapped when the level arrives: instant, as the exe presumably does.
- **The fidelity rule.** The desktop target never sets the deferral gate, so its code path and its renders are the retail ones. The object-code fingerprint and a renders regress prove it when the reader lands.

## 9. One library, two front ends

The packer is a library, `Host/DataPack` (namespace `Host::DataPack`, ours), used by:

1. **The command-line tool**, `Host/Tools/Pack/` (`zd_pack`; built with the engine when the codecs are installed, or on its own in `engine/build-pack`; section 12).
2. **Later, an in-game first-run flow.** The player picks a Data folder; the game writes its pack into `Host::Platform::userDataDir()`. On macOS that is `~/Library/Application Support/zdecomp` today; on iOS, Windows and Linux it is SDL's `SDL_GetPrefPath`.

The API, as built (the headers in `engine/src/Host/DataPack` are the reference):

```
SourceScan scanSource(path data, const ScanOptions&, const ProgressSink&, const CancelToken&);
std::vector<TextureDecision> classifyTextures(const SourceScan&, u8 heldBackLevels);
PackPlan planPack(const SourceScan&, const std::vector<TextureDecision>&, const PackOptions&);
PackResult pack(const SourceScan&, const std::vector<TextureDecision>&, const PackOptions&, const ProgressSink&, const CancelToken&);
VerifyResult verifyPack(path pack, const VerifyOptions&, const ProgressSink&, const CancelToken&);
PackReader reader(path pack);  // contentOf(key), readContent, readContentRange, nameOf
// PackOptions: output, target, heldBackLevels (default 1), zstdLevel, flacSound, lossyVorbisQuality (optional),
//   omitHeldBack, astcQuality, threads, replace
// ProgressSink: phase, items done / total, bytes done / total, current name; called from worker threads, throttled
// CancelToken: stops at the next item; a cancelled pack has no index
```

- **Disk space** is computed, not hardcoded (`PackPlan`):
  - the **bound** is every unique content stored as it is, a codec allowance and the index;
  - the **estimate** encodes a deterministic sample of each kind (up to 48 MiB of originals per kind) with the run's own options and applies each kind's ratio;
  - the **free space** of the output's volume. `zd_pack pack` stops before writing when the estimate doesn't fit.
- **Deterministic.** Contents are encoded on worker threads in windows and written in content order, so a source and a set of options give the same bytes whatever the thread count (a unit test compares a one-thread pack with one on all the machine's threads).

## 10. Risks

- **Byte-exact `.bfz` rebuild** is not attempted (decided: files, not archives; 5.4).
- **Sound stays about 1.7 GiB** losslessly (FLAC is 45% of the PCM, not 23%). A smaller mobile package would need a lossy codec; `--lossy-sound` exists to evaluate one (Vorbis), off by default, and using it in a package would be a deviation of its own.
- **The streaming service in the exe was not found** (section 4). The design extends what was traced; what the original renders while waiting stays `[I]`.
- **Classification.** `gamecode`, `material-other` and mixed uses are kept whole, which is safe and costs about 110 MiB unique.
- **ASTC.** Normal maps need the swizzle (7.2), and two policy rows want 6×6 (7.1); no full mobile pack has been run.
- **The plan's estimate** came out 8% under the real pack (4.08 against 4.43 GiB), so the tool asks for the estimate plus a quarter of free space before it writes.
- **Disk.** A desktop pack is 4.44 GiB, plus the source. The volume had 59 GiB free on 2026-11-18.

## 11. Decisions and open questions

Decided by the maintainer on 2026-11-18:

1. **Rebuildable byte for byte** means every original file, not every `.bfz` (5.4).
2. **astcenc** is installed into a scratch location outside the repository (`~/.cache/zdecomp`), and the tool links it when it finds it (7.1).
3. **Sound stays lossless.** Lossy is an optional flag (`--lossy-sound`), to evaluate later.
4. **The number of held-back levels is a package setting**, default the top level only (6).

Decided on 2026-11-18, in the second round:

5. **The `gamecode` class stays whole** (full quality; 96 MiB).
6. **ASTC 6×6 for the `_ENC` maps and the DXT1 normal maps**; the other rows as they were (7.1).
7. **The `.tdt` header correction** is applied ([../formats/material.md](../formats/material.md)).

Still open:

8. **Pop-in or crossfade** when a held-back level arrives. There is no Wii U footage to check, and the PC exe doesn't have the code that would say (4.1). The engine side will do what the exe's design implies: an instant switch.
9. **The cut-out textures on screen.** `zd_pack cutouts` lists the 385, DXT1 first (7.1). Someone has to look at them in the mobile target once a reader exists.
10. **The exe points left open:** tex+0x5C (the one unexplained `.tex` field), tex+0x35 (the second enable flag), `DAT_00d93db8` (the stamp the resident map is keyed by: one reference, never written, so presumably constant), and a store of 1 to `tex+0x36` through a byte register, which the byte scan didn't cover.

## 12. Phase 2: the tool

`zd_pack` (`engine/src/Host/Tools/Pack`, over the library `engine/src/Host/DataPack`, section 9).

**Build.** On its own, in its own build directory:

```
cmake -S engine/src/Host/Tools/Pack -B engine/build-pack -G Ninja && ninja -C engine/build-pack
```

or with the engine, which includes `Pack.cmake` at the end of `engine/CMakeLists.txt` and skips the tool with a message when its codecs are missing. It needs zstd, libFLAC, libvorbis and libogg through pkg-config (Homebrew's); astcenc is optional (`ZD_ASTCENC_ROOT`, default `~/.cache/zdecomp`, holding `astc-encoder-src/` and `astc-encoder-build/`), and without it there is no mobile target. It changes nothing the game reads: no existing source file changed, and the engine's targets are as they were.

**Commands.**

```
zd_pack stats  --data DIR                       the numbers of sections 3 and 6
zd_pack plan   --data DIR --out DIR [options]   the disk space a pack needs, before writing
zd_pack pack   --data DIR --out DIR [options]   write the pack
zd_pack info   --pack DIR                       a pack's stored bytes by kind, tier and texture class
zd_pack verify --pack DIR [--data DIR]          rebuild and check every content (and against the source)
zd_pack astc-sample --data DIR [--every N | --cutouts]   the mobile target measured on a sample (7.1)
zd_pack cutouts --data DIR                      the cut-out textures to check on screen (7.1)
zd_pack pack   --format bfz --data DIR --out DIR [--profile compatible|compact] [--lzma-textures]
                                                a Data folder of retail-format archives (section 13)
zd_pack info   --bfz DIR                        its archives, codec types and sizes
zd_pack verify --bfz DIR --data DIR             every retail key read back from it and compared (13.6)
zd_pack codec-sample --data DIR                 the .bfz chunk codecs per content kind, one thread (13.7)
options: --target desktop|mobile  --held-back 0..2 (default 1)  --omit-held-back  --zstd-level N (default 19)
         --no-flac  --lossy-sound 0..1  --astc-quality 0..100 (default 60)  --threads N  --replace
```

**Tests.** `zd_pack_tests` (330 checks, all passing; 257 before the `.bfz` target's, 232 before the ASTC table's) runs on synthetic inputs only (`SyntheticData`: archives with literal-only LZO chunks that the engine's own `LyN::BigFile::Archive` reads):

- the hashes against published vectors;
- FLAC round trips (stereo and six channels) and ranged decodes from unaligned offsets;
- Vorbis lengths;
- the BC1, BC4 and BC5 decoders on known blocks (BC1's transparent mode included);
- the `.tdt` and wave layouts;
- the scan (copies, one content under two keys) and the classes (UI never held back, the 128 floor, held back 0, 1 and 2);
- whole packs:
  - a desktop pack verified against itself and the source, with every key read back whole and in ranges;
  - a one-thread pack byte-identical to a many-thread one;
  - a finished pack refused without `--replace`;
  - an unfinished run's segments removed while other files stay;
  - a flipped segment byte caught;
  - a reduced pack with two held-back levels left out (the tiered textures absent, the rest exact, a read of an absent one refused);
  - a lossy pack (the waves derived);
  - a cancelled pack leaving no index;
  - a mobile pack (the BC textures re-encoded, verified as derived, the 6×6 level sizes);
- the `.bfz` target (section 13): the LZO encoder's round trips through the engine's decoder (76 inputs: the run-length boundaries, long-distance repeats), LZMA chunks (and a truncated one refused), the FLAC sound chunks (a wave starting mid-frame, a chunk cut in two), the top-level split and join; archives of each codec read back by `BfzReader` and the LZO one by `LyN::BigFile::Archive`, the header and capacity as retail has them; whole folders verified: desktop compatible (the dedup into Gen_Common, two keys on one offset, the same bytes on a second run, a full folder refused without `--replace`), compact (7 parts of 4 codecs), mobile (the top levels joined from Mip0_Common) and mobile without Mip0_Common.

The tests found one real bug before the full run. The reader had gone through the engine's process-wide open-file pool, which is keyed by path, so after a pack was replaced it went on reading the deleted segment. The reader now keeps its own descriptors.

**The full run on the retail data** (2026-11-18, eight threads at `nice -n 10`, output at `~/zdecomp-packs/desktop`, outside the repository):

| step | result | time |
|---|---|---|
| `stats` | 531 archives, 326,258 entries, 213,235 keys, 174,437 contents, 0 keys whose copies differ; the tables of sections 3.1 and 3.2 reproduced exactly | 26 s |
| `plan` | 8.82 GiB in; at most 9.10 GiB; about 4.08 GiB; 60 GiB free | |
| `pack --target desktop` (held back 1) | 174,437 contents in 366,862 chunks: 4.43 GiB of segments (base 2.61 GiB, mip0 1.16 GiB, video 0.66 GiB) and a 12.0 MiB index: **21.06 GiB to 4.44 GiB** | 211 s |
| `verify --data` | **OK**: 174,437 contents rebuilt byte for byte (8.82 GiB); 326,258 retail entries (26.92 GiB) read again and matched | 23 s |
| `astc-sample --every 25` | 998 textures, section 7.1 | 51 s |
| `pack --target mobile` (held back 1) | the same 366,862 chunks: 4.49 GiB of segments and a 12.0 MiB index, **4.50 GiB**; textures 1.78 GiB (the desktop pack's BC textures are 1.72: ASTC blocks compress less under zstd), held-back top levels 1.20 GiB, so **3.30 GiB** without them | 1,234 s (20.5 min) |
| `verify --data` on the mobile pack | **OK**: 149,374 contents byte for byte (all but the BC textures; the 9 uncompressed textures stay as they are), 25,063 textures derived (ASTC from BC: checksums and parse), 326,258 retail entries matched | 29 s |
| `info` (desktop) | stored per kind: textures 1.72 GiB (0.54 of the original), sound 1.47 (**0.39**: FLAC on all the waves, against the 0.45 of the phase 1 sample), geometry 0.53 (0.48), video 0.66, other 0.05 | |

**Not done** (the maintainer decides when):

- the engine-side reader and the residency policy (section 8; the loading half of the held-back levels is written fresh, 4.1);
- the first-run screen (section 9);
- the evaluation of the lossy sound flag;
- a look at the cut-out textures on screen in the mobile target (7.1), which needs the reader;
- the iOS stage.

## 13. The .bfz target: retail-format archives (2026-11-18)

The pack format of sections 5 and 12 needs a reader of its own (on the ios-spike branch: `PackArchive`, `ZD_DATA_PACK`). The `.bfz` target writes the optimised data in the retail container instead, so the engine's `LyN::BigFile::Archive`, `zd_dump`, `tools/zombi` and third-party `.bfz` tools read it as they read the retail folder. `zd_pack pack --format bfz` writes it, `verify --bfz` proves it, `info --bfz` lists it (`Host/DataPack/Bfz*`). The pack format keeps working until this one replaces it.

### 13.1 The feasibility check (four questions)

- **The chunk checksum.** Nothing checks it. The exe's chunk decoder (`FUN_00C18D20`) copies the row's checksum and never compares it; our reader and ZOMBI-Manager's ignore it. The retail values are no CRC-32 or Adler-32 of the packed or unpacked bytes. `[V]`
- **The codec types.** The header word at +0x08 is the archive's codec: `FUN_00C17D80` passes it to `FUN_00C17A00`, which hands it to `FUN_00C19290`, which stores it at the decoder's +8; `FUN_00C18D20` switches on that: 1 stored (memcpy), 2 bitwise NOT, 4 to 7 `lzopro_lzo1x_decompress` (LZO Professional, `0xC3415A`), 8 `FUN_00C2EC00` → `FUN_00C31680`, the LZMA SDK's `LzmaDecode` (the chunk's first 5 bytes are the LZMA properties, the stream follows). The PC archives say 7, the Wii U's 5. The decoder lives in one of ten I/O pools (`DAT_00DF8178`, 0x18 bytes each) chosen by the archive's class, and the first archive opened sets the pool's type: in the exe every archive of a class must share a codec. `[V]` A codec is per archive, not per chunk, so no tool "skips" a new one: ZOMBI-Manager LZO-decodes every chunk whatever the type.
- **A clean-room LZO1X encoder.** Written from the stream format alone (the instruction ranges in `LyN/BigFile/Lzo.cpp`), with no LZO library code; our decoder is the judge. On 7,840 retail chunks (3.9 GiB: the common archives, a sound-stream archive, 1 level archive in 25) every block decodes to the original, and 114 synthetic edge cases (empty, the run-length boundaries 17/18/19/238/239, long-distance repeats) too. It comes out 1.7% smaller than retail (0.822 of the unpacked bytes against 0.836) at about 65 MiB/s per thread. The retail blocks themselves came from LZO Professional, which nothing free reproduces.
- **The Wii U's Mip0.** Each `<texture>.mip0` of `Mip0_Common_0/1` has a same-named `<texture>.Cafe.tdt` in Gen_Common. The `.Cafe.tdt` is a list of `BLK{` blocks, and the top level's image block (type 0x0C) is replaced by an 8-byte stub, `key:` and the `.mip0`'s key big-endian (at 0x12E in every texture sampled); the `.mip0` holds the level's raw pixels. 79 textures also have a second copy with the level kept inline. On PC the `.tdt` is a plain level list (`docs/formats/material.md`), so the PC split keeps a valid `.tdt` instead of a stub (13.5).

### 13.2 The container as written

`BfzFormat.h` has the layout; every field is the retail archives' own value, checked on every name slot of `Gen_Common_3` (3,115 files) and `Wor_38D021AA_0` (176):

- the header: `ABE\0`, 5, the codec type, 3, the chunk size 0x80000, 3, 1, 1, 1, padding, the three tables' offsets, the counts (file count, 1 folder, the chunk table's capacity, both counts again, the chunk count), four -1 words, the constant 0xE11B27E3;
- the file table in ascending offset order; the name slots (the name, a NUL, 0x7F up to byte 0x3E, a 0; the size, 0, the flags 0x80, the previous file's index); the one folder `Root` (its last file's index, 0x10, the chunk capacity);
- one chunk table block whose capacity is (3 × chunks − 1) / 2, as retail (74 → 110, 418 → 626), the unused rows 0xF8;
- the data from the end of the chunk table on, at the same offset in both address spaces, cut every 0x80000 bytes.

Ours: keys holding the same bytes share one offset (retail never does; our reader and the Python one read it; `[I]` for the exe, which reads a file by its row); the chunk checksum is the XXH64 of the chunk's unpacked bytes, which `BfzReader` checks.

### 13.3 Dedup, parts and profiles

- **Dedup.** Every unique content is stored once. A content found in one family (an archive's name without its part number: `Gen_Common`, `SndStream_Common`, `Video_Common`, `Wor_<key>`) stays there; one found in several goes to the first common family it is in, or to Gen_Common. Its keys follow it. The exe looks a key up in the commons (always pushed) and the current level's archive (2), so every key stays where the exe finds it; our loader indexes every archive anyway.
- **Parts.** A family's contents in first-occurrence order, cut at 256 MiB of source bytes into `<family>_<N>.lin.bfz` (retail parts are at most 253 MiB).
- **compatible**: every archive LZO (type 7), our encoder. Every reader takes it.
- **compact**: each family's contents grouped by codec into parts of their own: textures LZO, waves the FLAC sound chunks (type 16, ours, 13.4), video stored (type 1), everything else LZMA (type 8, the exe's). `--lzma-textures` makes textures LZMA too. Only zd_pack's `BfzReader` decodes type 16; `tools/zombi/bfz.py` reads types 1, 2, 4 to 7 and 8 and names type 16 in its error. The engine's `Archive` decodes LZO only (unchanged in this step).
- **The loose files** (`SoundHeaders.bin`, `data.inf`) are copied as they are.

### 13.4 The FLAC sound chunks (type 16, ours)

A chunk is cut into segments: the waves' PCM as FLAC (whole sample frames counted from the wave's first sample, at least 4 KiB, kept only when smaller), everything else (the waves' headers, a PCM edge) stored. `u32` segment count, then per segment `u8` codec (0 stored, 1 FLAC), 3 zero bytes, `u32` unpacked size, `u32` stored size and the bytes. A chunk decodes on its own, so a streamed wave's 32 KB ranged read decodes one chunk as it does from an LZO archive.

### 13.5 The held-back top level (mobile only)

The desktop target holds nothing back: the Mac engine doesn't load `.mip0` yet, so its textures stay complete. The mobile target splits each texture the policy tiers (section 6, the top level only):

- **the reduced `.tdt`** keeps its keys: the mip count one lower, the header's width and height the second level's (whose 4-byte size prefix goes), the resource header's section size smaller by what left. It is a valid `.tdt` that the exe and our loader read as a texture one level smaller, so a package without Mip0_Common runs as it is.
- **the `.mip0`** goes to `Mip0_Common_<N>.lin.bfz`: the level as the `.tdt` holds every later level, `u16` width, `u16` height, then its pixels. One entry per key of the texture, all on one offset, named `<texture>.mip0` (`<texture>.<KEY>.mip0` when another texture already has the short name), with new keys counted from **0x0F700001**, the Wii U's own range. Checked against every retail key: none of the 213,235 is in the range (the nearest are 0x0F0011EA below and 0x10000043 above, about 16 million keys apart); the planner refuses a `.mip0` key a retail key has.
- `joinTopLevel` puts the two back together byte for byte; the engine side (finding a `.mip0` by its name and joining or streaming it) is not written.

### 13.6 Verify

`zd_pack verify --bfz DIR --data DIR`: every chunk decoded and its checksum checked; every retail key found in exactly one archive and read back (through `LyN::BigFile::Archive` when every archive is LZO, through `BfzReader` otherwise) and its SHA-256 compared with the retail content's; a reduced texture joined with its `.mip0` first; an ASTC texture checked by parse (the retail size, levels and faces); every other key a used `.mip0`; the loose files byte for byte.

### 13.7 Measurements (2026-11-18, Apple M4, output in `~/zdecomp-packs`, outside the repository)

**Sizes** (retail 21.06 GiB; the pack of section 12 for comparison):

| folder | archives | size | time | verify |
|---|---|---|---|---|
| pack, desktop (section 12) | | 4.44 GiB | 211 s | |
| **bfz desktop, compatible** (all LZO) | 487 | **6.91 GiB** | 91 s | OK: 213,235 keys exact through `LyN::BigFile::Archive`, 18,397 chunks; 42 s |
| **bfz desktop, compact** | 687 (125 LZO, 460 LZMA, 99 FLAC sound, 3 stored) | **4.72 GiB**: textures 2.11, sound 1.47, LZMA 0.48, video 0.66 | 143 s | OK: 213,235 keys exact through `BfzReader`, 18,538 chunks; 46 s |
| bfz desktop, compact with `--lzma-textures` | 571 | 4.19 GiB (textures 2.06 with the rest of LZMA) | 213 s | OK |
| pack, mobile (section 12) | | 4.50 GiB, 3.30 without the top levels | 1,234 s | |
| **bfz mobile, compatible** (all LZO; ASTC; 10,701 textures split) | 489 (9 of them Mip0_Common) | **6.78 GiB**, **5.45 GiB** without Mip0_Common (1.34) | 1,285 s | OK: 187,938 keys exact, 25,297 derived (ASTC), the 10,773 keys of the split textures joined with their `.mip0` (865 `.mip0` names with the key), through `LyN::BigFile::Archive`; 38 s |
| **bfz mobile, compact** | 689 | **4.59 GiB**, **3.26 GiB** without Mip0_Common | 941 s | OK, the same counts through `BfzReader`; with Mip0_Common moved aside, OK with the 10,773 counted held back; 49 s |

**Per kind, one thread** (`zd_pack codec-sample`: a sample of up to 64 MiB of each kind laid out as an archive lays it, cut into 512 KiB chunks; MiB/s of unpacked bytes; the decode speed is the load-time cost):

| kind | LZO ratio | LZO decode | LZMA ratio | LZMA decode | FLAC sound ratio | FLAC decode |
|---|---|---|---|---|---|---|
| textures | 0.663 | 1,166 | 0.489 | 48 | | |
| geometry | 0.634 | 1,202 | 0.401 | 53 | | |
| sound | 0.902 | 2,319 | 0.736 | 30 | **0.367** | 257 |
| other | 0.357 | 2,287 | 0.275 | 90 | | |
| video | 0.987 | 4,917 | 0.966 | 29 | | |

Encoding runs at 43 to 92 MiB/s for LZO, 7 to 10 for LZMA (preset 6, a 512 KiB dictionary) and 76 for the FLAC chunks. The M4's performance cores are a generation or two ahead of the iPhone 15's A16; on the phone the single-thread figures are expected somewhat lower `[I: not measured on the phone]`.

**Which archives should use LZMA** (the recommendation):

- **sound: no.** The FLAC sound chunks are both far smaller (0.37 against 0.74) and 8 times faster to decode than LZMA. Sound archives take type 16.
- **geometry and the rest: yes.** LZMA saves 37% on geometry and 23% on the rest, at 53 to 90 MiB/s per thread. A level's geometry is tens of MiB and the chunk cache decodes on several workers, so it costs a fraction of a second.
- **textures: no**, by default. LZMA would save another 0.53 GiB on the desktop folder, but textures are most of a level's bytes, and at 48 MiB/s per thread (against 1,166) a level's few hundred MiB of textures would add seconds to every load. `--lzma-textures` stays for a download-size-first package.
- **video: stored** (Bink is compressed already; LZMA saves 3% at 29 MiB/s).

This is what the compact profile does by default.

**Load time, compatible against retail** (the Mac build of main, `ZOMBI --data … --wog <state> --play --screenshot`, the whole process from launch to the first rendered frame: the boot, the archives opened, the level loaded; the mean of 4 runs, interleaved):

| level | retail | bfz compatible |
|---|---|---|
| M01M02_SafeHouseRoomSASS | 3.02 s | 2.55 s |
| M06_PalacetoPalaceSAS1 | 2.51 s | 2.19 s |
| M04M05_FrontSwamptoFrontGates | 2.52 s | 2.29 s |

The compatible folder loads 9 to 15% faster: fewer archives and entries to open, and a third of the bytes to read.

**Other readers on the compatible folder.** ZOMBI-Manager's reader (its `bfz` utility module, unchanged, run read-only) read 133 files from 8 archives, every one the retail bytes; `tools/zombi/bfz.py` read 138 files from the compact folder's stored, LZO and LZMA archives, every one the retail bytes, and names type 16 in its error. (ZOMBI-Manager's `key` is name-slot +0x58, the previous file's index; the key is the file row's.)

### 13.8 The regress sample on the compatible folder

The full `tools/regress.sh` (texts and renders, never `--update`) ran from the main checkout with `ZD_DATA` the compatible folder and `ZD_BIN=engine/build` (main's Mac build; each case with its own temporary `ZD_SAVE_DIR` and `ZD_CONFIG_DIR`): **907 cases, 898 identical** (every render within the threshold).

The folder has to sit in the retail install's layout: the checks read `ZOMBI.exe`, `Cache/`, `AInative/` beside the Data folder and `--map` reads `ZOMBI-Manager-main/Wor Descriptors.txt` three folders above it. The first run, from a bare folder, failed 20 more cases on those paths alone; from a mirror of the install (the other files linked, `~/zdecomp-packs/install-bfz/app_339230/depot_339231/Data`) they are identical.

The 9 that differ are tool censuses whose output depends on the archive layout, not on the game:

- `animation_item_spans`, `motion_check`, `sound_kit_triggers`: they count archive entries, so the retail copies counted again (`.skm`: 2,006 entries, 1,985 keys in retail; `.mtn`: 18,831 and 18,780; the folder has each key once);
- `sound_census`, `sound_mixer`, `sound_mic_angle`, `motion_files`: they take the first matching file in archive order as an example or a control (the checks themselves still pass);
- `lights_initial`, `texts_check`: the same lines in another order.

None of the game's renders or headless outputs changed.

### 13.9 What this replaces on the ios-spike branch (not changed)

All of it is in one commit, `48e25ca2f` (checkpoint 2), mixed with work that stays, so no commit reverts whole:

- **no longer needed** (a partial revert of `48e25ca2f`): the branch's `PackArchive` (in LyN's BigFile folder) and the `#if ZD_DATA_PACK` branches of `Archive.cpp` (and the README line); `PackArchiveSource` (in Host's DataPack folder); the `ZD_DATA_PACK` option in `engine/CMakeLists.txt` and `Host/App/Main.cpp`'s Mac override; the reader-side changes to `PackReader` and `Verifier` (absent segment files); their register rows; the pack parts of the deploy script (the marker, the folder copy) become a copy of a `.bfz` folder. The branch's DataPackReader CMake file shrinks to libFLAC (and liblzma) for the compact profile, or goes with the compatible one.
- **still needed**: the iOS platform (the IOS platform folder, its CMake file, the deploy folder); the ASTC upload (`LyN::K3D`'s texture ASTC codes and `sourceFormat`, `Resources.mm`, `Projectors.mm`); `LibraryLoading.cpp`; the packer's repeated-format-byte rule in `TextureLayout` (`rewriteTextureHeader` keeps the retail format in the `.tdt`'s skipped byte), which the `.bfz` mobile textures need just as much and get through `AstcTexture`; the packer's loose files while the pack format lives.
- **new on the engine side** for the compact profile only: a codec switch in `Archive.cpp` (LZMA, the FLAC sound chunks). The compatible profile needs no engine change.

### 13.10 Not done

- the engine side of the `.mip0` (finding one by name and joining or streaming it) and the compact profile's codecs in `LyN::BigFile::Archive`;
- `zd_dump` and the gamecode tools on a compact folder (they read through the engine's reader, which decodes LZO only);
- a run on the phone (the compatible mobile folder needs only the ios-spike's ASTC upload).
