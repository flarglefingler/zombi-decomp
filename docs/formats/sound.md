# Sound

Status: the engine plays what ZOMBI plays on its own, without gamecode: each room's ambience bed and room scene mix from the sound fields (`.snf`), cross-faded through doors, and the emitters (`.skm`) that start by themselves on objects applied at load. The room mixes route their aux sends to a functional reverb using their shipped presets. Set filter inserts apply their distance-driven low and high cutoffs; snapshot group type-1 inserts move a bus's low-pass toward their shipped frequency. The original's 3D attenuation, bus levels, volume rules, category voice limits, pan matrix and positioned wall/door propagation are heard from the camera. Every sound resource the levels use parses (sets, multi-players, banks, scene mixes, switch variables, waves, kits, zones, fields, categories, propagation config). For the gamecode it offers what the player's sounds need ([The gamecode's interface](#the-gamecodes-interface)): bank items by index (`SND_Play`), switch variables per owner and global, instance and global parameters, the user inserts' volume and pitch targets with their state machine, instance lists, and scene-mix snapshots' bus levels. The music runs: the SNL component and its description's transitions, asked for by the gamecode's music manager and players ([Music](#music)). Remaining: multiple active micros and output layouts, plus the remaining gamecode methods used by some kit triggers. Actor and script-driven sounds run on their reached paths. Code: `engine/src/engine/sound/snd` (after SLib; the music in `snd/snl/`), `obj/zone.*`, `platform/macos/audio.cpp`.

Addresses are in `ZOMBI.exe` (image base 0x400000). Names in `code` are the loaders' serializer labels. "UNVERIFIED" marks what the data suggests but no code was traced for.

## The engine

There's no middleware. Sound is Ubisoft's own **SLib** (the same library as Just Dance 4's `SLib_*` classes, which is where class names come from), on **XAudio2 2.7** created through COM (`0x5C1700`, on the "SLib Init XAudio2 Thread"): a 48 kHz mastering voice with the device's channel count, and XAPO effects for reverb. The engine object is `DAT_00D9B7A4` (0x1878 bytes, constructor `0x5C1150`, created by `0x5C0700`). Its vtable +4 creates an instance of a sound resource (sets, multi-players), +0xC stops one; the factory by SLib type is `0x5C2E10`.

What plays what:

```
object ─► sound kit (.skm, component 22) ─► set (.set) or multi-player (.smp) ─► waves (.son)
       ─► sound field (.snf, component 23) ─► ambience bank (.snk) item per room ─► set ─► waves
                                           ─► mix bank (.snk) item per room ─► scene mix (.smx)
actors, scripts ─► banks (.snk) by (bank, index): SND_Play, ACT_CurSignalSoundBankGet
```

The engine replaces XAudio2 with its own mixer (`snd::Mixer`) and a CoreAudio output (`platform::AudioOutput`), and keeps every level in millibels like SLib (see [Volumes](#volumes)).

## Files

| ext | tag / version | SLib type | count | what |
|---|---|---|---|---|
| `.son` | `SON` 0 | 10 (wave) | 9,790 | PCM wave |
| `.set` | `SET_` 22 (57 are 21, 2 are 17) | 3 | 3,834 | sound set |
| `.smp` | `SMP_` 6 | 7 | 480 | multi-player |
| `.smx` | `SMX_` 0x100B | 5 | 120 | scene mix: bus levels, aux (reverb) presets |
| `.mic` | `MIC_` 0 | 6 | 6 | listener ("micro") config |
| `.snk` | `SNK_` 0 | bank | 228 | sound bank |
| `.sva` | `SVA_` 1 | 8 | 1 | switch variables (`Variables_SWITCH.sva`) |
| `.skm` | `SNK` 17 | component 22 | 1,985 | sound kit (emitter) |
| `.snf` | `SNF` 10 | component 23 | 53 | sound field |
| `.zde` | `ZDE` 7 | component 19 | 2,607 | event zone |
| `default.cfg` | `CFG_` 1 (text) | | 1 | project config |

Counts are unique keys over the 531 archives. The `SndStream_Common_0..13.lin.bfz` archives (5,387 entries: voice, AI barks, music, a few ambience beds) are ordinary archives in `Data/`; the exe tags archive kinds by name (`0x4645F0`; `0xBACE70` tests `SndStream_`) and streams from those.

**Keys in sound resources.** In the reference table of a sound resource, a reference with flags 1 carries the target's SLib type in its role (10 wave, 3 set, 5 scene mix, 7 multi-player); one with flags `0x10000001` has, as in other resources, the byte offset of the key inside section 1. The loaders read keys through `big::RefSerializer`, so the engine takes a key stored in the data from the reference table when one points at its offset (`res::Resource::keyAt`).

### Waves (`.son`)

The 0x20-byte resource header, then a complete RIFF/WAVE file:

```
"RIFF" size "WAVE"
"LySE" 16: u32 1, u32 16, u32 X, u32 0        X: 0x7F on all voice, 0x3F on most music (export setting; no reader)
"fmt " 18 or 40: PCM (1), or EXTENSIBLE (0xFFFE) with a PCM subtype and channel mask 0
"fact" 16: u32 frames, "LyN ", u32 4, u32 Y
["cue " n x 24]    standard cue points (37 files): dwPosition at 32 kHz, dwSampleOffset at 48 kHz
"data" PCM16 little-endian, interleaved
```

Every PC wave is uncompressed PCM16: 8,920 mono and 847 stereo at 32 kHz, one mono at 48 kHz, and 22 multichannel files (3 to 6 channels, mask 0) which are music stems (for example 3 stereo layers), not surround. Data bytes always equal frames × channels × 2. Looping doesn't use the cues (see the set's file flags).

`Data/SoundHeaders.bin` (loader `0x5D15F0`) indexes every wave's header so a voice can be set up without touching the archive: `u32 count`, then per wave `u32 key, u32 size, u8 header[size]`, where the header is the file up to the data chunk's size field (126 bytes for most, up to 234 with cues); file size = header size + data size. `snd::SoundHeaders` loads it.

### Sound sets (`.set`)

Loader `0x5E9970` (type-3 vtable `0xC8C4A0` + 0x18). Section 1 is `u32 version` (8..0x16), then `{u16 tag; payload}` until tag 0, then 8 bytes (and 12 more on 863 localized sets, ignored). Each tag read sets bit `tag` of the override mask (`+0x144`).

| tag | payload | field |
|---|---|---|
| 1, 23 | u32 slot (low 16 bits) + FileDesc | `u_IndexAndVersionTag`, `u_FileIdxAndVersionTag` |
| 2 | i32 | `mi_Volume` (mB) |
| 4 | u32 | `mu_Group`: the bus |
| 5 | u32 key | parent set |
| 6 | u32 | `mu_FileCount` |
| 7 | u32 | `me_PlayMode` (8 is read as 0) |
| 8, 9, 10 | u32, u32, i32 | `mu_FileLoopBegin`, `mu_FileLoopEnd`, `mu_FileLoopCount` |
| 11 | u32 | `mu_ModeFlags`: 2 / 4 no-repeat for the random modes |
| 12, 13 | i32 | `mi_VolRandomMax`, `mi_VolRandomMin` (mB) |
| 14, 15, 16, 17 | f32, u16, u16, u32 | `mf_PriorityScale`, `ms_Priority`, `mu_PlayingMaxCount`, `me_PlayingLimitation` |
| 18 | u32 type \| version << 16, then the insert's data | an insert (effect) |
| 19 | u32 | `u_Tag` |
| 20 | u32 `u_TagSlotAndVersion` (the slot in the low 16 bits, the version above: below 1 the set's flag `0x40`), then the send (`0x5F6EA0`): version, flags, i32 level, [v < 2: u32], curve key, [v < 2: u32] | aux send (reverb / echo) on the slot (`0x5E9E27`: `+0xD4` + slot × 4, its bit in `+0x188`) |
| 21 | u32 `u_TagSlotAndVersion` | no send on the slot, nor the parent's (`0x5E9EA4`: its bit in `+0x18A`) |
| 22 | u16 | `us_Flags` (masked 0x3F9C) |
| 24, 25, 26, 27 | u32 | `mu_CategoryId`, `m_xfadeDurationOverloading`, a curve (`+0x44`), `mu_MicroMask` |
| 28 | u32 id, i32 | `mai_MicroSend[id]` |

FileDesc (6 × 4 bytes): `f_BlankDuration, f_Chance, f_Delay, f_DeltaDelay, f_Volume, u_Flags`. `u_Flags` bit 1 is **loop** (every ambience bed and looping emitter has it; it gives the XAudio2 loop flag in `0x5CA2F0`); bits 0 and 2 put the key in two lists (`0x5D1F80`, `0x5EA430`), probably resident / streamed (UNVERIFIED). `f_Volume` is dB: `0x5C6EB0` adds `round(f_Volume × 100)` mB to the wave for every mode but the chains (2, 3). The start delay is `f_Delay ± f_DeltaDelay`, at least 0 (`0x5C9510`).

**The files aren't in the tag stream**: every reference the loader resolves whose role isn't 3 becomes the next file slot (`0x5E9560`), the role being its SLib type. 19,863 wave references point at keys that don't exist: cut content and 31 of the 32 language slots.

**Inheritance** (`0x5E9040`): a set naming a parent takes every field whose override bit isn't set from it (play mode, loop region, mode flags, volume and its random range, priority fields, bus, category, micro mask, cross-fade, curve, flags). Inserts: the parent's inserts of a type the child doesn't have are added. Aux sends: a slot the child neither sends on (tag 20) nor removes (tag 21) takes a copy of the parent's send (`0x5E1130` / `0x5E1050`). The file count and files are always the child's own. **The Safe House loudspeaker's voices** (the Prepper's `…_PREP_SAF_….set`, bus 35) are children of `DIAL_PrepperSafeHouseSpeakers_Mod.set`, which sends on aux 0 (the room's reverb) at −25 mB and on aux 1 at −588 mB (the slot the `…_REV_ECH` room mixes send their echo on), both with flags 2: the Prepper sounds as if he speaks through the room's loudspeakers. The engine had read every set's slot word whole (`0x10000` + slot), so no set's send was kept, nor inherited, until 2026-10-15 (`--inspect-set` lists a set's sends; regress `sound_intercom_sends`); the echo slot isn't implemented (Not done, below).

**Play modes** (the file selection in the set-instance start, `0x5C7980`; the cursor `+0x34` and weights `+0x3C` live on the set, so they're shared by all its instances):

| mode | behaviour | engine |
|---|---|---|
| 0 | play slot `+0x34`, then advance with wrap-around | exact |
| 1 | play slot `+0x34`, then draw the next by `f_Chance` weights (`0x5CA5E0`); with mode flags 6 the current slot's weight is zeroed first (no repeat), weights refill from the chances when they run out, flag 2 restores the previous weight | exact (the first play is slot 0, as the cursor starts there) |
| 2, 3 | chains (`0x5E2250`, `0x5E2BC0`): intro / loop region × count / outro queued on one voice, gapless | exact: `snd::ChainSource`, below |
| 4 | every file plays at once if `rand × 100 <= f_Chance` | exact |
| 5, 6 | sequences (`0x5E3C50`, `0x5E3FE0`; update `0x5E3E60`, `0x5E41F0`; stop `0x5E3E20` / `0x5E3CB0`, `0x5E41B0` / `0x5E40D0`): each file its own voice, started the update after the last one ends, with delays and blanks | exact: sorted (5) and random (6), below |
| 9 | a random sequence that cross-fades two children (`0x5E47B0`, update `0x5E4B50`; needs the set's cross-fade curve, `+0x44`: without one it plays nothing) | **no shipped set uses it** (census below); plays as mode 6 without the cross-fade [I] |

**Which modes the data uses** (`zd_sound --scan-modes`, the 3,834 sets' effective modes, parents' fields inherited): mode 0 1,116 sets; 1 1,693; 2 13; 3 1; 4 33; 5 45; 6 56; 7 877; **8 and 9 none**. The chains: mode 2's 13 are the cages' and the portcullis' loops, the elevators' and the sonar's, the Safe House speaker's static, a flare's explosion and the fear / escape music loops (`Mus_Fear_Palace`, `Mus_Escape_Tower_M10_Lp`…); mode 3's one is the crows' wing flaps (`Amb_Sfx_Crow_WingFlap_Medium_lp01`: 5 files, loop region 0..4 × 7, no repeats). Mode 5's 45 are the physics friction loops (`GPE_PHY_*_Friction_LP`, children of `GPE_Physics_Friction_Sequence`), the bells, a few ambience sets, `Mus_Credits` and the scanner's `HUD_DRC_Scanner_Lp_StartStop`; mode 6's 56 are the run, recovery and crouch breaths (`ONO_*_BREATH*`), the flies and electric loops, the sparrows, dogs, door booms, the zombies' feast and the distant screams.

**Sequences (5, 6)** and **chains (2, 3)** share a loop region: the files `mu_FileLoopBegin..mu_FileLoopEnd` (`+0x20`, `+0x24`) played `mu_FileLoopCount` (`+0x28`) times, −1 for ever, 0 none; the files before it are the intro, the ones after it the outro. The instance's state (`+0x29C`) is 1 in the intro, 2 in the region, 3 after it (0 without a loop count). The mode flags (`+0x2C`): 2 / 4 the random modes take no repeats (a file's weight is zeroed once it is drawn), 8 a chain's stop cuts at once, `0x100` a sequence's stop lets the file playing end, and what follows a stop: `0x10` the rest of the intro, `0x20` the region (once), `0x40` the outro. The random modes draw by weight (`0x5CA5E0`: `f_Chance` copied per instance, `0x5C8110`; a draw over `[from, to)` is −1 when the weights add up to 0.1 or less).

**A random sequence** (mode 6; `0x5E3FE0`, `0x5E41F0`) [V]. The first file is drawn from the whole set when there is no loop count (state 0), from the region when it starts at file 0 (state 2), else from the intro (state 1). Each time a file ends: state 0 draws from every file and ends after `fileCount` files; state 1 draws one file from the region (state 2); state 2 counts the region's **files** (`+0x284`), not its passes, and once `loopCount` of them have played draws one outro file (state 3; the set ends when there is none), else draws from the region (when every weight is spent they are all put back, the file that just played excepted unless the region is that one file); state 3 ends. So the recovery breath (`ONO_RUN_BREATREC_NORM_SRVM1`, 4 files, region 0..0, one loop) plays its loop take once and then one stop take: **2 files**, not the 8 the earlier approximation played ([../player.md](../player.md), open question 15). With the mode flags 2 / 4 a drawn file's weight is zeroed (`0x5C8260`), so a set with no loop count and no repeats (`Amb_Sfx_SafeHouse_ZmbDistant_Rd1_Hits`) plays each file once, in a random order. The stop (`0x5C85F0` → `0x5E41B0`, or `0x5E40D0` with `0x100`) stops the file at once, then picks the next by the state and the flags as mode 5's does, from the weights: state 1 with `0x20` the region (state 2), then with `0x40` the outro; state 2 with `0x40` the outro; state 0 nothing.

**A chain** (modes 2, 3; `0x5E2250`, `0x5E2BC0`) [V]. SLib doesn't start a voice per file: it queues the whole run of files and blanks as XAudio2 buffers on one voice (the first file with a wave gives its format, `0x5CA270`; the nodes `0x5C7EC0` adds are a file's wave, a silence of its `f_Delay` when that isn't 0 (`0x5C9510`), or the blank of an empty slot), so each file ends in the next one's first sample. A run that never ends is two batches of at least twenty entries, the one played refilled by the update (`0x5E2A90`, `0x5E39B0`). The file's `f_Volume` isn't added (`0x5C6EB0` skips the chains). Mode 2 queues the intro and the region (files `0..loopEnd`), then the region `loopCount` more times, then the outro (for ever: the region again and again). Mode 3 draws: the first file from the intro (from the region when it starts at file 0), then `loopCount` files from the region, then one from the outro; with no loop count `fileCount` entries from every file. The stop (`0x5C85F0` → `0x5E2790` / `0x5E35B0`; `0x5E2530` / `0x5E3120` with `0x100`, no shipped chain has it) reads the file the playhead is in (`0x5C8950`: the played samples against the queue's nodes) for the state, then builds a tail: mode 2 with `0x10` the rest of the intro, `0x20` the region, `0x40` the outro (state 2: `0x10` or `0x20` the rest of the pass, `0x40` the outro; state 3: `0x10` or `0x40` the rest); mode 3 one drawn file for each. With flag 8 the voice is stopped and started again on the tail (a cut, nothing when the tail is empty), else the queue is flushed and the tail follows the file playing. The cages' (`GPE_Cage01_lp`: flags `0x48`) stopped mid-loop cuts to their stop file; the portcullis' loops 1 + 3 times.

**In the engine** (`snd/slib/play_modes.cpp`, `chain_source.*`): sequences start their files the update after the last one ends, as SLib does; a chain is one voice whose source, `snd::ChainSource`, reads its queued segments (waves from the streamer, silences) one after the other inside a single read: gapless (`zd_sound --selftest-chain`). The chain's queue is kept three segments ahead of the playhead where SLib queues the run at once, the plan generated from the same rules. Not mirrored [I]: the stop with `0x100` for chains (none shipped), the cross-fade of mode 9 (none shipped), and the instance's loop flag (`+0xC`, set for the modes 2, 3, 5, 6 with loop count −1; what it gates isn't traced). Checked by `sound_chain_source` and `sound_play_modes` (`tools/check_play_modes.py`).

**A sorted sequence's states and stop** (mode 5) [V]. Its start (`0x5E3C50`) gives it a state (`+0x29C`): 1 before the loop region, 2 in it (at once when the region starts at the first file), 0 without a loop count; the next file once one ends (`0x5E3E60`) moves it on (2 from the region's start, 3 past its end once the loops are spent). An empty slot plays a blank of its slot's length (`0x5CA2F0` with `DAT_00D9B79C`). **The stop** is the set instance's vt+8 (`0x5C85F0`, vtable `0xC8B2C8`), which a stop request (`0x5D5560(2)`) runs at SLib's next update (`0x5D5500`): the state 3, then by the play mode; mode 5 with mode flag `0x100` lets the file playing end (`0x5E3CB0`), without it stops it at once (`0x5E3E20`: the file instance's vt+8, a stop, then its release) before `0x5E3CB0` picks **the next file by the mode flags** once nothing plays: in state 1, `0x10` goes on to the next file before the region, else `0x20` jumps to the region's start (state 2), else `0x40` to the file after the region (state 3); in state 2, `0x10` / `0x20` go on to the region's end, else `0x40` past it; in state 3, `0x10` / `0x40` go on to the last file; nothing else: the set is over. So a start / hold / stop set plays its stop file when stopped: `HUD_DRC_Scanner_Lp_StartStop.set` (the Prepper pad's scanner, files start, an empty slot, stop; the region the empty slot, forever; flags `0x48`) plays `HUD_DRC_Scanner_Stop_01` when the scanner closes, `GPE_PHY_ShoppingCart_Friction_LP.set` its `…_Stop_01`, the zombies' body slides theirs. A set with a fade-out insert (type 4, its event mask `0x40001`: init and update only) fades what plays on (`0x5F4D00` in the set's state 3: it asks the file for state 3 instead of the stop and adds the fade, then ends the set at the fade's end, `0x5C7900`); a mode-5 set without `0x100` has had its file stopped by then, so `Mus_Credits.set` (flags 8, a 5 s fade-out) stops at once. The other modes' stops (`0x5C85F0`: 2 `0x5E2530` / `0x5E2790`, 3 `0x5E3120` / `0x5E35B0`, 6 `0x5E40D0` / `0x5E41B0`, 9 `0x5E48B0` / `0x5E4A20`) are mirrored for the modes the data uses (below).
| 7 | the slot of the audio language (`DAT_00DA7650`, 32 slots): voice | slot 0 (English assumed, UNVERIFIED) |

The instance volume is `mi_Volume + round((VolRandomMax + 1 − VolRandomMin) × rand + VolRandomMin)` (top of `0x5C7980`; rounding is half away from zero everywhere). SLib draws from a table of 2,048 random floats (`DAT_00DB9360`); the engine uses its own generator.

### Inserts

The factory is `0x5E1250`; each class's Load is at its vtable + 8. The engine applies types 1, 3, 4, 5, 6, 24 and the user inserts' volume and pitch targets; the others are parsed to stay in step.

An insert instance gets events through its vtable + 4 (`0x5CC0D0` for user inserts): 0 init, 1 update (each frame, from the set's update `0x5C8A20`), 2 stop (`0x5C85F0` → `0x5C81A0(2)`), 4 start (`0x5C7980`), 5 (treated like 2 by `0x5C81A0`; its sender isn't traced). Its flags byte (`+4`, from the constructor) says which events it takes, bit `1 << event`: user inserts `0x17` (0, 1, 2, 4), type 1 `3` (0, 1); type 29 `0x30` (4, 5).

| type | data | what |
|---|---|---|
| 1 | 3 × f32: base, maximum, minimum (defaults 1.0, 1.02, 0.98) | **Pitch** [V]: factory `0x5E1250` → `0x5F6AD0`, load `0x5FCB10`, instance events `0x5F6B90`. Init stores base × draw; update multiplies the set pitch and clamps to 0.001..20. The footstep MODEL sets carry (0.891, 1.07, 0.92). |
| 2 | 8, or 20 bytes from version 1 | UNVERIFIED |
| 3 / 4 | curve key, [f32 duration] | **fade in / out** (`In_FastExp.crv`, `Out_FastExp.crv`, 2 s) |
| 5 | version 0x1006: u32 flags, 2 × (8 + 4 floats), 2 × u32, 8 × u32 channel flags, 4 floats | **pan** (`0x5FB740`): per-channel positions, e.g. −1 / +1 for stereo beds |
| 6 | see below | **3D volume** (`0x5FBEE0`) |
| 7, 28 | u32 | UNVERIFIED |
| 8..23 | u32 flags, curve key, [v ≥ 0x1000: f32 rate, f32 goal; v ≥ 0x1001: 4 + 0x200 bytes; v ≥ 0x1003: `mu_InsertFlag`; v ≥ 0x1004: `mf_SmoothFactor`] | **user** ("RTPC", `0x5E6310`) |
| 24 | [u32 low cut] or {u32 0, 3 × u32}; curve; `mu_InsertFlag`, `m_occlusionFrequency`; [curve] | **filter** (`0x5FC690`, `0x5F52A0`): mode 0 low pass, 1 high pass, 2 both; the two curves provide the respective distance-driven cutoffs |
| 25 | u32, [2 × u32] | UNVERIFIED |
| 26 | 8 bytes, 2 × u32, 2 curve keys, `mt_Orientation`, mask | cone / orientation (`0x5FC770`) |
| 27 | none | UNVERIFIED |
| 29 | 2 × u32: track mask, signal id | **signal** (class `0xC8DA10`, `0x5F6D20`, load `0x5FCBC0`, events 4 and 5 `0x5F6DA0`): while its instance plays it raises the signal `id` on SLib's signal tracks of the mask (16 tracks of id → count, `DAT_00D9C8F0`; `0x5D3130` add, `0x5D32D0` remove, `0x5D35F0` test, `slib::ai` vt+`0x154`), which `Test_SoundSignal` reads ([../gameplay/ambient_animals.md](../gameplay/ambient_animals.md) 6; `snd/slib/signal_tracks.*`; the end event's sender [I], T294) |

**Pitch** [V]. `0x5F6C10` draws between minimum and maximum and retains the previous draw on the resource (`+0x18`, initially 1). If the draw is within `min((max-min)/2, 0.03)` of the previous value, it draws again; a second close value becomes previous + separation, or previous − separation if that exceeds the maximum. Instances hold their own result and apply it in insert order. [I] The shared random table is still represented by the sound system's generator (T66). The Prepper door's `C2D041F6` has base **3.174098**, min=max=1: its `DDD00111` card-refusal sample must play at that pitch. The previous type-1 description incorrectly cited type 29's registration handler `0x5F6DA0`.

**Fades.** The curves give dB: `In_FastExp.crv` goes from −100 dB to 0 over x = 0..1 (a Bezier segment), and the fade adds `round(curve(t / duration) × 100)` mB. Curves are `k3d::Curve` (`.crv`, loader `0xB61080`, evaluated by `0xB61450`); segment type 5 is a cubic Hermite with the sample's two tangents (`0xB618F0`).

**User inserts** (data `0x5E6310`, defaults `0x5CB5B0`: flags `0x800101`, smoothing 1; instance `0x5CB570`, events `0x5CC0D0`). The flags are:

- byte 0, the source: 1 time since the start (x += the frame time, SLib `+0x182C`, each update; `+0x1830` is its inverse, `0x5C1EC0`); 2 the instance's speed, `|+0x78|`: each update `0x5D5CE0` takes the position (`+0x3C`, from the followed object `+0x9C` or the set position `+0xA0`) and sets `+0x78 = (position − last position) × (1 / frame time)` (SLib `+0x1830`), 0 on the first update; so a sound following the player moves at the player's speed (37 user inserts: the run footsteps, the `PC_Fs_Male_Walk_MODEL` children such as the carpet walk, the walk / run foley, the crouch breath and `ISANXIOUS` voices); 0x33 the distance to the micros (`0x5CC3A0`, unsmoothed); 3..18 instance parameter 0..15 (instance `+0xDC`, `SND_InstanceParamSet`); 0x13..0x32 global parameter 0..31 (`0xD9C794 + source × 4`, i.e. from `0xD9C7E0`).
- byte 1, the target (`0x5CB710`): 1 volume (`+0x24 += round(y × 100)` mB), 2 pitch (`+0x28 ×= y`), 3 / 4 the child filters, 5..8 the four send levels (mB), 0x11 the low-pass frequency (`+0x30` = the lower of it and `round(y)`; the filter's mode `+0x2C` 0 when still −1), 9 the high-pass frequency (`+0x34` = the higher, `+0x30` at most 20 kHz; the mode 1 when still −1), 0x12 per voice; 0 nothing. `0x5D5390` resets `+0x2C..+0x34` to −1, 20 kHz and 50 Hz every update, and the set's filter insert (`0x5F52A0`) then takes the lowest low-pass and the highest high-pass with its own (and its mode when none is set yet). With a `mu_InsertFlag` channel mask on a multichannel instance, targets 1, 3, 4 and 0x12 go per channel.
- byte 2 and up: `0x10000` goes live on start, `0x1000000` on stop; on stop `0x20000` deactivates, `0x40000` then holds `curve(minX)`, `0x80000` parks it. Out of the curve's x range (`0x5CC650`): `0x800000` clamps, `0x100000` wraps, `0x200000` holds the end and freezes, `0x400000` moves y toward `goal` at `rate` per second (`0x5CBED0`), none deactivates. From version 0x1003 the loader adds `0x800000` when no range bit is set, and forces it for source 0x33.

The runtime: init computes x (clamped) and y = curve(x) but applies nothing; start makes it live with `0x10000` and runs an update at once. 409 of the 556 shipped user inserts (all version 0x1005) have `0x10000`; 143 (flags `0x80xxxx`: zombie attacks and voices, sonar bips) stay off until `SND_InstanceInsertActivate(instance, index, on)` (ABI 1515, `slib::ai` +0x84 → set instance +0x44 `0x5C6E50` → `0x5CB690`: the set's user insert of type 8 + index goes live, or off with the stop bits' handling), and 3 (`0x180xxxx`: alarms, an elevator radio) go live on stop. A live update reads x, smooths `s += (x − s) × mf_SmoothFactor` (per update, not per second: known-bugs.md #22; s starts at 0), evaluates `y = curve(s)` with the range rule, and applies y. The set's `+0x24` and `+0x28` are rebuilt every update (`0x5D5390` commits `volume = +0x1C + +0x24` and `frequency = round(sampleRate × clamp(+0x28 × +0x20, 0.001, 20))`, then resets them to 0 and 1; `+0x20`, the base pitch, stays 1). So the time source's first value is one frame time, not 0.

Examples: the Safe House hall bed's user8 is time → `Ambiances_Variables_VolTime.crv` (x 0..50 s, y −8..−0.5 dB, wrapping), a slow swell; the Safe House buzz's is global parameter 1 → `…_VolZmbDist.crv` with target 0, so it has no effect. The footstep MODEL sets have two on the player's speed, read as global 11 (`PC_Fs_Male_Walk_{L,R}_MODEL`, `8B0101DB` for L) or as the instance's own speed, source 2 (`PC_Fs_Male_Walk_MODEL`, `PC_Fs_Male_Run_*_MODEL`; [player.md](../player.md), Engine calls used): volume through `PC_Fs_Male_Walk_Vol.crv` (smoothing 1: −7.88 dB at 0 m/s, −3.98 at 3, 0 from 4.9), pitch through `PC_Fs_Male_Walk_Pitch.crv` (smoothing 0.75: ×1.0528 at 0, ×1.0845 at 3, ×1.1263 at 5, ×1.2 at 10). The engine applies both targets, and the low- and high-pass ones (the lowest low-pass and the highest high-pass of the user inserts and the filter insert; [I] the filter's mode a user insert would set isn't kept, both cutoffs run); the others aren't.

**A zombie's helmet** [V data, `zd_sound --scan-user 13`]: 174 user inserts read instance parameter 10 (source 13), every one a zombie voice's (the basic, armored and grab voices, the detections, moves and pushes) of type 8, target 0x11, live on start, through `C2D03CE6.crv`: a low-pass of 12,251 Hz at 0 down to 1,500 Hz at 1; 168 of them have a type 9 on the same parameter to volume (`C2D03D06.crv`, −2 dB at 0 to +3 dB at 1): 9 live on start, 159 not (flags `0x80010D`: waiting for `SND_InstanceInsertActivate`, which the DLL never calls through the table [V]; `slib::ai` +0x84's callers aren't traced [I]). The zombie puppet sets parameter 10 to 1 on its sounds while it wears a helmet (`0x100869C0`, [player.md](../player.md), Engine calls used), so **a helmeted armored zombie's voice is muffled to 1.5 kHz** and comes back clear (12.25 kHz) once the helmet flies off; every other zombie's voice is at 12.25 kHz. `ZOMBI --headless --sound-filters` prints each started sound's cutoffs (`zombie_type_armored_voice`).

**3D volume** (type 6, attenuation `0x5F3830`). After `u32 flags` (bit 0 spherical, bits 1..3 per-axis):

```
f32 range[3][3]   per axis i: near, mid, far         (+0x20)
f32 boxSize                                          (+0x10)
f32 rolloff[3]    log-region factor                  (+0x50)
f32 slope[3]      gainMid / (far - mid)              (+0x5C)
f32 gainMid[3]    linear gain at mid                 (+0x44)
u32 mask          version >= 2
u32 curve[3]      version >= 3: optional .crv per axis
```

Gain in mB for axis i at distance d, with `SND_Rolloff` = 1 (absent from default.cfg):
- d ≤ near: 0
- near < d ≤ mid: `round(1000 × rolloff[i] × log10(near / d))` (log10 from a 512-entry table, `0x5C4BB0`: 0 from 1 up, −1000 at or below 0.00763)
- d > mid: `linearToMb(gainMid[i] + (mid − d) × slope[i])`, or `linearToMb(gainMid[i])` when far ≤ 0 (−1 means "never fades out"). The line reaches 0 at far, so beyond far it's silence.

`linearToMb` (`0x5C2C30`) is `2000 × log10(gain)` from a table, −10000 when the gain rounds below 1e−5, +600 above 1.99217. Spherical mode uses the distance between listener and source; per-axis mode (`0x5F3C30`) sums, over each enabled axis, the gain at `|dot(axis_i, listener − source)|` with the emitter's rotation rows, which gives box-shaped falloff. Check with the Safe House buzz: near 4, mid 9, rolloff 7.40 gives −2607 mB at 9 m, and 10^(−2607/2000) = 0.0497 is the stored `gainMid`. With several micros the loudest wins per group (`0x5F3DC0`); a scene mix can override near/mid/far (not applied); the per-axis curves aren't applied (no emitter data found using them).

### Multi-players (`.smp`) and banks (`.snk`)

`.smp` (loader `0x5EB350`): `u32 version, u32 fileCount` (`+0x10`), [v ≥ 1] `u16 flags` (masked `0x3F9C`, like a set's), [v ≥ 2] `u32 mode` (`+0x1C`); mode 1 (random): `u16 chance[fileCount]`, [v ≥ 3] `u8 history`; mode 2 (switch): `u16 variable` (`+0x2C`), [v ≥ 6] `u32 follow` (`+0x34`), `u8 value[fileCount]` (`+0x30`). Children are the references with flags 1 (role = SLib type; `+0x14`, a key that doesn't resolve leaves an empty slot). The shipped files: 303 mode 0, 172 mode 2, 5 mode 1, all version 6.

The instance's start (`0x5DAED0`, multi-player instance vtable `0xC8C6E8` + 4) by mode:
- 0 (`0x5DAF90`) plays every child together: e.g. `Amb_Sfx_Neon_Buzz_Room_01.smp` (the buzz loop + its switch-on clicks), or a sound plus a scene-mix snapshot (189 multi-players have a `.smx` child: impacts, grabs, the heartbeat; see [Snapshots](#snapshots)).
- 1 (`0x5EB790`) picks one child by chance.
- 2 (`0x5DB050`) reads the switch variable for the instance's owner (`0x5CAEC0`, see [Switch variables](#switch-variables-sva)) and plays the first slot whose value matches (`0x5EB9F0`). **A value no slot lists plays nothing**: no child is created, so the instance has nothing to start (the engine's `play` returns 0). The walk and run switches (`PC_Fs_Male_{Walk,Run}_{L,R}_SWITCH`, 47 slots) have no slot for Material 50 NONE, so a NONE floor is silent; the land switch (52 slots) maps 50 to `HOLE_For_SmpSwitch.set`, a set whose one file is a missing key, so it's silent too. Material 0 Generique and 1 Dirt play the concrete sets.
- With `follow` non-zero, the start also registers the instance on the variable (`0x5CACA0`), and a later change stops its child and starts the new one (`0x5E5FE0`: child vt+8, vt+0x3C, then `0x5DB050` and `0x5DAD30`). No shipped multi-player sets it, so a switch is read once, when the sound starts. (The field was called "default" here before; the exe never uses it as one.)

Children are started by `0x5DAD30`, which copies the parent's position, velocity, owner and other state into each, adds the parent's `+0x24` volume, and copies its 16 instance parameters (`memcpy(child + 0xDC, parent + 0xDC, 0x40)`); setting a parameter on a multi-player (`0x5DB130`, its vt+0x48) passes it to its children.

`.snk` (loader `0xC31DE0`): 0x80-byte name slots (stripped in the shipped build); the items are the references in order (flags 1, role = SLib type, 0 for an empty item). Actors, the SNF ambience and scripts address sounds as (bank, index): `slib::ai` +0xEC (`0xC33180`) returns item `index` of a bank (`{count, items}`), or nothing past the end. `slib::ai` +0xF0 (`0xC33120` -> `0x5D4E80`) merges a source bank's items into a target bank (flags: bit 0 the source's non-empty items replace the target's, clear only where the target is empty; bit 1 is recorded): a spawner's own sound kit gives a zombie its voice ([../gameplay/zombies.md](../gameplay/zombies.md) 3.1; the engine's copy-and-replace stand-in, deviations.md T308).

### Switch variables (`.sva`)

`Variables_SWITCH.sva` (`87006F2A`, default.cfg `SND_SoundVariablesFile`; SLib type 8, resource `0x5D7010`, loader `0x5EBBF0`): `u32 version` (≤ 1), `u16 count`, then per variable (`0x5EBA20`): `u32 version` (< 4), `u16 id` (`+4`), `u32 flags` (`+0`), `u8 value count` (`+0xC`), `char[64] name`, `u32`, and per value `u8 value` (into `+8`) + `char[64] name`; version 2 adds a `u32`. 11 variables:

| id | name | flags | values |
|---|---|---|---|
| 0 | Impact Weapon Type | 0 | 0 Bullet … 4 Kick |
| 1 | Etat Hit Freak | 0 | 0, 1 |
| 2 | Mode de Jeu | 1 | 0..3 |
| 3 | Weapon_Reverb_Switch | 0 | 0..20 |
| 4 | Material | 0 | 0..53: 0 Generique, 1 Dirt, 2 Gravel, 3 Sand, 4 Concrete, 5 Metal_Hard, 6 Metal_Sheet, 7 Metal_Hollow, 10 Wood_Hard, 13 Wood_Creaky, 16 Porcelain, 27 Grass, 30 Carpet, 33 Plastic_Hard, 34 Plastic_Boomy, 36 Carton, 50 NONE … |
| 5 | Debug_Material | 1 | 0..2 |
| 6 | PC Grab Ammo | 0 | 0..2 |
| 7 | MC_State | 1 | 0 Normal, 1 Stress |
| 8 | Impact Push Type | 0 | 0..4 |
| 9 | Weapon_Level | 0 | 0..4 |
| 10 | Stamina | 1 | 0..3 |

**Values live per owner**, in the switch manager at SLib `+0x1814` (the definitions at its `+0`, then a list of {value object, owner}; `slib::ai` does nothing while there's none). The owner is whatever the setter and the instance agree on: `SND_Play` makes the playing **sound kit** the instance's owner (`+0x14C`), and the gamecode sets a kit's switch with `slib::ai` +0x4C(kit, variable, value) (`0xC32510`: variable < 0xFF → `0x5CAD00`).
- Set (`0x5CAD00`): the entry for (owner, variable) is found (`0x5CADB0`) or created (`0x5CAE10`); a variable whose flags word is non-zero is **global**: its one entry matches any owner and is stored with owner 0. The value (`0x5E5F10`) must be one the variable lists (`0x5E5DE0`), else it becomes the first listed value; a change notifies the following multi-players (`0x5E5FE0`).
- Get (`0x5CAEC0`): the owner's value (any owner's for a global variable), else the variable's first value; 0 for an unknown variable.

So Material is per kit (the player's footsteps set it on the puppet's `PC_Gen_Sfx` kit before each play) and MC_State is global (the enemy manager sets it with owner 0, `0x10292D70`, and every voice kit reads it).

### Scene mixes (`.smx`) and buses

Loader `0x5EA460` (resource `0x5D6640`, 0x74 bytes): `u16 group count, u16 version` (< 0x100C), then u32 tags until −1:

| tag | payload | field |
|---|---|---|
| 0 | u32 index, id, output, level, insert count (reset to 0) | an old group definition |
| 1 | u32 group, u32 slot; v < 0x1001: u32 flags, i32 level; else an aux send | a group's aux send |
| 2 | | refused (the load fails) |
| 3 | u32 slot, `i_AuxType`, the preset (factory `0x5EBE20`, class-sized) | aux effect preset (reverb) |
| 4 / 5 | curve key, [v > 0x1001] f32 `mf_InTime` / `mf_OutTime` | fade-in / fade-out curve (`+0x18` / `+0x1C`, times `+0x2C` / `+0x30`) |
| 6 | u32 | `mu_Priority` (`+0x24`, default 0x80) |
| 7 | curve key | `+0x20`: a weight curve for the fades (`0x5D6940`) |
| 8 | u32 index, then a group (`0x5F7000`) | group definition |
| 9 | f32 | `mf_Time` (`+0x28`) |
| 10 | u32 n, u32 size, n × size bytes | group names, by group id |
| 11 | u32 n, n × u32 | |
| 12 | u16 | flags (`& 0x3F9C` into `+0xA`) |
| 13 | f32, f32 | `mf_Near`, `mf_Far` (`+0x48`, `+0x4C`, defaults 5, 10; sets `+0x44`) |
| 14 | u32 n, n keys | `mu_ExcludedFileCount` |
| 15, 16 | u32 | `i32_Trash`, `b_Trash` |
| 17 | u32 n, n × (key, u32) | `mu_MixFileCount`: per-file levels |
| 18 | u32 | `mb_MixIsOverriding` |
| 19 | an object (`0x5F7250`) | |
| 20 | u32 | `m_autoExclusiveDucking.on` (`+0x6C`) |

A group (`0x5F7000`): `u32 version, u32 mu_GroupId, u32 mu_OutputId, i32 mi_GroupLevel, u32 mi_InsertCount`, per insert `u32 type` and its data (factory `0x5F24D0`, Load at vtable + 4: type 0 `u32 version` [≠ 0: 6 × f32], type 1 `u32 version, u32 value` (5000 when version 0; UNVERIFIED, perhaps a filter frequency), type 2 `u32 version` [≠ 0: 4 × u32], type 3 `u32 version` [0: a nested object]; an unknown type reads nothing), then 4 × {`u32 has`; an aux send (`0x5F6EA0`: `u32 version, u32 flags, i32 level`, [v < 2] u32, curve key, [v < 2] u32)}, and [version ≠ 0] `u32 flags` (`+0xC`; bit 0 makes the level override rather than add, `0x5DF0B0`).

`_Smx_Config.smx` (default.cfg `SND_SceneMix`) is the default mix and defines the bus tree. A voice's level includes the sum of the levels from its set's group up to MASTER (`snd::SceneMix::chainLevel`):

```
0 MASTER (-234 mB) -> device
├ 1 AMB ── 2 AMB_Sfx (-400), 3 AMB_Loop (-400), 30 AMB_Masking, 31 Amb_Interior (-400), 32 AMB_Chill (-400)
├ 4 DIALOGS ── 34 DIALOG_NO_DUCKING, 35 DIALOG_WITH_DUCKING ── 36 DIAL_DUCK_DRC (-1100), 37 DIAL_DUCK_TV
├ 5 DRC ── 8 DRC_Sfx, 9 DRC_Shoot (-362), 10 DRC_UI (-414)          (the Wii U gamepad)
├ 11 GPE
├ 12 MUSIC ── 13 MUSIC_Off (-600), 14 MUSIC_Radio (-600)
├ 15 ZOMBIE (-182) ── 16 ZOMBIE_Voice, 17 ZOMBIE_Sfx
├ 19 PC ── 20 PC_Foleys, 25 PC_Ono (-400)
├ 22 UI ── 23 UI_HUD, 24 UI_Menu
├ 26 CINE
├ 27 WEAPON (-600) ── 18 WEAPON_ZOMBIE_Impacts (-480), 21 WEAPON_PC_Shoot (-430), 28 WEAPON_Impacts (-208)
├ 29 ZOMBIE Close (-208)
└ 33 ZOMBIE_Special (-195)
```

#### Snapshots

Any other `.smx` is a **snapshot**: played as an instance (a multi-player's child, a sound field's mix bank item, a kit's sound), it changes bus levels while it lasts. The scene-mix instance is `0x5DB9C0` (vtable `0xC8C7D8`):
- init (`0x5DC280`): arms a timer with `mf_Time`;
- start (`0x5DBEA0`): state 1, fading in;
- update (`0x5DBF40`), per frame: the timer counts down and, when it runs out, requests a stop (`0x5D5560(2)`; 0 means never). State 1 adds `round(curve4(t / mf_InTime) × 100)` mB (`0x5E6650`) and becomes 2 at the curve's end, or at once without a tag-4 curve; state 2 adds nothing; state 3 adds `round(curve5(t / mf_OutTime) × 100)` and ends at the curve's end. Before the final **weight**, a mix with tag 13 calls `0x5DBB80`: 0 mB inside `mf_Near`, `linearToMb((far − distance) / (far − near))` between near and far, and −10000 mB at/beyond far. It adds the loudest active micro's result (including that micro's level) to the instance volume. The weight is then the linear gain of that volume plus the fade (`0x5C2B20`). Mirrored for the engine's one FPS micro; mixes without tag 13 keep their previous global behavior. Then, per group (`0x5DFB20`), `clamp(round(mi_GroupLevel × weight), −10000, 600)` is added to that bus (an overriding group, flags bit 0, goes through `0x5DF0B0` with the priority instead), and the group's inserts are registered by priority; auxiliary sends use the separate additive/override resolution below;
- stop (`0x5DBED0`): state 3 with t = 0 and the timer re-armed, or the end at once without a tag-5 curve.

**Tower prison audibility [V, 2026-11-05].** `SND_ZmbGeole_Breath.obj` (`91D02162`) plays `Amb_Sfx_Zmb_Geole_Rd.set` (`91D02160`, eight inhale/exhale waves, −300 mB, bus 2). Its kit starts when `LD_SPW_Prison_001` is alive and stops when dead (`Test_SpawnerTemplateStatusGet`, DLL `0x1023C540` → `0x1023D8F0`). Until this pass, tag 13 was parsed but not applied: the two distant chill emitters each applied `Focus_Chill.smx`'s −1208 mB to bus 2 globally. Applying `0x5DBB80` restores the breath's level at feet `(−217.031,−52.158,−26.233)` from −4676 to −2260 mB, without changing the set, emitter, trigger or volume setting. `tower_tomb` checks decoded inhale/exhale voices, bus level and the death stop. Existing room-reverb and Supermarket music/ambience cases remain identical.

An all-children multi-player's loader `0x5EB350` masks flags with `0x3F9C`. With bit `0x80` clear, `0x5DB380` stops every child when the first child ends (`0x5DB2F0` → `0x5D5560(2)`); with it set, the parent waits for all children. Flattened child ranges retain this rule for nested multi-players. `Amb_Sfx_Thunder.smp` has no `0x80` flag: its first distant set's ending releases the indefinite thunder snapshot's zombie-bus ducking. The heavy-rain check in `tools/check_scr.py` covers return to the bus baseline between strikes and admission of player footsteps. It does not settle the separate live report of missing player foley. [V EXE/data/host probe]

`Smx_NoMoreLife_HeartBeat.smx` (`91D005A0`, the heartbeat multi-player's second child, version 0x100B): PC_Foleys (20) −221 mB, AMB (1) −300, MUSIC (12) −300, ZOMBIE (15) −934 (all adding; 20, 1 and 15 also have a type-1 insert with value 1000), no fade-in, fade-out `Out_SlowExp.crv` over 4 s, priority 0x80, `mf_Time` 3 s. So when the heartbeat starts the other buses drop at once, stay down 3 s, and come back over 4 s (−9.3 dB of fade halfway, the curve reaching −100 dB at the end), while the heartbeat loop itself goes on.

The engine applies additive group levels with the fades and timer (`snd::System::updateSnapshot`), plus group aux slot 0, its reverb preset and the sound fields' layer-1 room mixes. It also applies group insert type 1: `0x5DBF40` writes the snapshot's linear weight to each group insert's `+8`, `0x5DFB20` registers the highest-priority one on the bus, `0x5DF210` resolves it through parent buses, and `0x5F52A0` interpolates the set's final low-pass cutoff toward the insert's `+0xC` frequency by that weight. The shipped `Screamer_Attack.smx` uses 300 Hz on MUSIC, ZOMBIE, WEAPON and GPE; with the screamer's cry at frame 768 in `zombie_type_screamer`, newly spawned zombie voices on bus 16 log a 300 Hz cutoff at frames 806–807. `PC_Sfx_Explo_Stun_Effect_SMX.smx` has additive bus ducking and aux sends. Overriding groups, the other group insert types, other aux slots, per-file levels and the remaining overrides above are not applied. Positioned `mf_Near` / `mf_Far` weighting is applied by `0x5DBB80` (see the Tower breath audit above).

### Project config (`default.cfg`)

Text, `key = value` (read by `0x5D0C70`). Used: `SND_SceneMix` (0x87006F28), `SND_EmulationThreshold` (−6500 mB: quieter voices are virtualised), `SND_MaxStream[PC]` (10), `SND_OcclusionInitFreq` (402 Hz) and `SND_FilterResonanceFactor` (100, or one over Q = 1). Others: `SND_MicroConfig` (`_Mic_Config.mic`), `SND_SoundVariablesFile`, `SND_Category` (`Categories.sca`, polyphony), `SND_PropagationConfigFile`, `SND_PolyphonyThreshold[PC]` 90, the pause fade curves, and `SND_XtraReroute[Out-6][PC]`, which reroutes the Wii U gamepad output to main channels 3 / 4.

### Environmental processing

**Room reverb.** The field update plays *both* SNF layers through `0x6DF3A0`; layer 1's bank items are room `.smx` snapshots (`0x6DE8F0`, `0x6DBDC0`). Their aux preset type 1 is loaded at `0x5F9490`/`0x5F8C30`: EA55 version 3 carries the wet level, reflection and late delays, room filter and gain, decay, density and room size. Group aux sends are loaded by `0x5F6EA0`; `0x5DFB20` registers them with the snapshot priority. The engine routes slot 0's bus sends to a stereo delay/comb reverb with those parameters. This is a functional approximation of XAPOFX's DSP, logged as a deliberate deviation in [deviations.md](../deviations.md). The Safe House Living preset (`SafeHouse_Room_Living.smx`) has −1200 mB wet level, 30 ms reflections, 50 ms late delay, a 5 kHz room filter, 2 s decay, density 100 and size 70; its bus 30 send is −2000 mB. The Corridors preset's bus 30 send is −600 mB. The room snapshots fade through the door binds as the beds do; slot-0 send and type-1 preset blending now follows the EXE, as detailed below.

#### Room send and preset audit (2026-11-05)

[V EXE] `0x5DFB20` does **not** sum linear gains for equal-priority sends. The first send is copied and its mB level multiplied by the snapshot weight and rounded away from zero. For subsequent sends, a non-relative send (flags bit 1 clear) first adds its group level, then weights and rounds. Two additive sends sum their mB levels and clear the flags. An override replaces an additive send; an override replaces another override only at strictly greater priority. `0x5DFEA0` resolves the group chain from leaf to root with the same additive/override rules; `0x5DF210` clamps the final mB result. `0x5CA040` first requires the **set itself** to have a send on that slot; a room mix cannot add a send to a set which has none. A group override replaces the set level, otherwise group and set mB levels add. Distance-curve sends use `0x5C9F10` / `0x5E10A0` for the one FPS micro. The previous implementation summed linear gains, ignored override flags and sent every sound on a room bus to reverb.

[V EXE] `0x5DE740` selects the highest-priority auxiliary preset. It copies a lone preset without scaling its parameters by its snapshot weight. Equal-priority presets accumulate weighted parameter blocks and `0x5DDF90` normalizes them by their total weight. Type 1's `0x5ECC90` rounds wet mB away from zero, truncates unsigned delay/byte parameters and blends its eight floating parameters. Equality (`0x5ED330`) uses exact integer/byte comparisons and a `1e-7` float tolerance. `EA57` explicitly replaces the wet-level word (`0x5F9490` → `0x5ED230`).

[V EXE] The auxiliary bus retains its current and next presets independently of snapshot fade timing (`0x5DDF90`). Same-type changes interpolate them (`0x5DE6B0`), folding an unfinished change into the current preset when another arrives. The first effect fades in (`0x5DE5A0`). Both use the mix's blend curve only when it also has an in curve (`0x5D6C30`), over `mf_InTime` or that in curve's duration (`0x5D69B0`); otherwise the project mix supplies the fallback. Without a curve, the original adds **0.1 per update**, not per second. No active preset request leaves the current effect in place. `snd/slib/aux_bus.*` mirrors these type-1/slot-0 controls; the DSP remains deliberate deviation 11. Other slots/effect types and their different-type transitions remain unimplemented, rather than being silently represented by type-1 reverb.

[V checks] `sound_room_mix` uses the shipped Living and Subway Corridors snapshots. A quarter-weight Living snapshot retains its −1200 mB preset and contributes −500 mB on bus 30. Their 25/75 blend produces a −975 mB preset and the original integer truncation of the delays (29/49 ms). The resulting send is −1400 mB in Living/Corridors order and −1466 in the reverse order: the EXE's first-copy/subsequent-group-level distinction is preserved. Against main `cc714f05`, `sound_room_reverb` keeps every voice and dry level, but its last audible block changes −52.4→−52.5 dB, and its exposed tail −84.8/−91.0→−106.4/−112.5 dB. This is the restored mB sum of the alarm's own send with the room send, not a changed source volume. WAVs stay outside the repository. The clear/wall bullet propagation probes each change only aggregate RMS −51.8→−51.9 dBFS, with identical peaks, voices and filter cutoffs; both opted-in zombie-door probes (84/169 lines) and `sound_propagation_flags` (4 lines) remain identical. No full suite was run.

**Distance filters.** The filter insert's load (`0x5FC690`, nested data `0x5FE8D0`) reads mode 0 low pass, mode 1 high pass or mode 2 both. At `0x5F52A0` each active band evaluates its own `.crv` against the source-to-micro distance, clamps the curve's x to its range, takes the weighted mean across micros (`0x5E0830`) and rounds the cutoff in hertz. With the engine's one micro the curve result is the cutoff. Across archive occurrences of shipped sets there are 3,513 low, 450 high and 113 both; 1,826 low and 72 high curves. The mixer uses XAudio2's state-variable filter coefficient `min(1, 2 sin(π·cutoff/sampleRate))` and its low/high recurrence, with the configured one-over-Q. The shipped set scan has 4,181 type-6 volume inserts (4,119 with spherical mode, 113 with per-axis mode; some flags overlap), a minimum near radius of 0.01 m and maximum far radius of 200 m. The type-6 near/mid/far and rolloff stay per set, as [above](#inserts); no extra distance filter was found outside type 24.

**Field cutoff and propagation.** A type-24 insert with flag `0x80000000` asks the callback `0x6DE130` for a sound-field cutoff; `0x5F52A0` clamps it to the insert's floor and 20 kHz and takes the lower of it and the ordinary low cutoff. Only `GPE_Alarm_Warning.set` requests this in the shipped data. The callback tests field flags 4/8, but every parsed shipped `.snf` has flags 3, so it has no effect in those fields. The engine keeps that callback path for other data; its bind progression is [I]. Separately, the type-24 event handler `0x5F5250` registers a set with the propagation object **only when its `mu_InsertFlag` has `0x40000000`** (`0x5CFBA0` sets runtime bit `0x80000`), whose per-instance cutoff at `+0x1D0` is read by the filter path (`0x5CF1F0`, `0x5F5612`). The config's `SND_PropagationConfigFile` loads `Default_Propagation.spo` (class 13, `0x5D0040`/`0x5C1DF0`); its sole shipped resource is key `8B00EC7D`, version 2. The config is copied into the propagation object at `0x5D0091`, with a 0.07 s probe interval at object `+0x10` (`0x5CE588`). The ten cutoff entries at `+0x44..+0x68` map hit codes 1, 2, 4, 8, 16, 32, 64, 128, 256 and 512 to 20000, 8000, 4000, 2000, 1500, 1200, 1000, 700, 500 and 300 Hz respectively (`0x5CF0D0`); any other code returns 20000 Hz. `0x5CE550` steps propagation probes, and `0x5CF860` issues their one physics query, a ray through `physics::Interface` (`DAT_00DA7798`; traced with MOTION package 7, which provides it: [motion.md](motion.md) 10, [motion_library.md](motion_library.md) 9):

- **The query** (`0x5CF860`, a probe's step 2): the previous result released (vt+`0xB8`); the ray reset (its vt+4, `0x6479A0`) and the params reset (vt+4, `0x647690`: flags 0, the mask `0x52801`, the all-mask 0, the materials' masks −1 / 0, no object ignored); the params' any-mask written to `0x10` (+0x10 = 0x10, +0x14 = 0, `0x5CF8A0`) and **flags 0x80** OR-ed in (+0x08, `0x5CF8B4`: the mesh triangles' back faces count too); the ray set (vt+8, `0x645E00`) from the probe's `+0x28` point along (`+0x34` − `+0x28`); world 0 (vt+`0x1C(0)`), both committed (ray vt+`0x10`, params vt+8); the cast **vt+`0x84`(context 2, world 0, the ray, maxHits 1, the params)**, its result kept at the probe's `+8`, the propagation object's pending count `+0x12C` incremented. So it meets every shape whose query flags have bit 0x10 (the level art's render meshes, group 7's 0x55, and the other groups with it; not the LD surfaces' 0xAA or the zombies' 0x10064), from either side.
- **When it runs**: the propagation update (`0x5CD310`) steps every probe, then, when `+0x12C` isn't 0, runs query context 2 at once (vt+`0xFC(2)`, `0x5CD421`) and clears the count.
- **What is read** (step 3, `0x5CE674`): only the result's hit count (vt+`0x14`): not 0 is "blocked" (`+0x1E4` = 1; the probe goes on to the path search, steps 4–5, `0x5CF760` on two lines offset either side, `0x5CD990`); 0 is "clear" (the cutoff 20000 Hz at `+0x1D4`, step 6). The first hit is fetched (`0x5CF230(0)` → vt+`0x18`) and dropped; nothing of it (its position, surface or object) is read.
- **The hit codes** 1 … 512 that index the cutoff table (`0x5CF0D0`) aren't the ray's: `0x5CD990` reads them from the navigation path's points (each point's two ids at +0x28 / +0x2C through `navigation::Interface`, `DAT_00DBC3C8` vt+`0x1C`, whose +0xC answer is the code), not from the surface material a footstep's ray returns.

In the engine the query is `physics::Interface`'s `zd_CastRayWorld` (vt+0x84) with a `zd_QueryParams` after `zd_Reset` (vt+4), `zd_QueryMaskSet(0x10, 0)` and `zd_QueryFlagsAdd(0x80)`, run by `zd_QueriesRun(2)`, read by `zd_Result::zd_CountGet` (`engine/src/abi/physics.h`; the library's ray honours flag 0x80, `mot/queries/ray_mesh.cpp`).

**Path and blend trace.** On a hit, `0x5CE7D0` offsets the listener-to-source line on both XY sides by the SPO's `+0x2C` (0.3 m, or zero when the source is nearer than 0.6 m). `0x5CF760` projects each endpoint onto the sound nav layer at config `+8` (7), with the same 0.3 m radius, then asks the path object for a complete path (`surface = −1`, `partial = 0`; the request defaults are `0x5CCB30`). The exe submits these at path vtable +`0xC` and waits for both statuses at +`0x10` to stop being 2; the local navigation interface computes synchronously (`zd_Compute`, +8) and reaches the same completed-path result on the following frame. `0x5CD990` takes at most 16 samples spaced by config `+0x1C` (0.7 m), blending close path points; at `0x5CE922` a source nearer than 0.7 m instead uses 10% of its distance (`DAT_00D25090`) as the spacing. A path point marked as a navlink obtains its cutoff through `0x5CF0D0` and `navigation::Interface` +`0x1C`. `0x5CDD10` sums XY turn angles above config `+0x34` (10°), returns the hard cutoff for a turn of at least +`0x38` (360°) or +`0x3C` (7) segments, and linearly interpolates 20 kHz → 4000 Hz at 25°, → 2500 Hz at 45°, → 700 Hz at 200°. The lower of the turn and link cutoffs wins. `0x5F1280`, the SPO loader, reads the file's three *cutoff, angle* pairs into the in-memory *angle, cutoff* order before `0x5D0040` copies them; raw file offsets alone give the wrong result.

At `0x5CE970..0x5CEB8D`, no valid path selects the SPO's `+0x84` (6000 Hz); one valid path selects its turn/link cutoff; two with a short/long length ratio below `+0x30` (0.7) select the shorter, while two close in length select the lower cutoff. The result is capped at 6000 Hz. Clear rays instead target 20 kHz. State 6 (`0x5CED8A..0x5CEE25`) first blends 20 kHz toward the target by `clamp((50 m − distance)/(50 m − 30 m), 0, 1)`, then blends that result toward the old `+0x1D0` cutoff by config `+0x40` (0.1), with `0x5CC7F0` rounding both steps. The positioned instance's filter insert takes the lower of this cutoff, its ordinary distance cutoff, the field cutoff, and any user low-pass (`0x5F52A0`), with the filter's `m_occlusionFrequency` as the propagation floor. The ray's hit material never enters that calculation.
`0x5F52A0` runs only for a set with a filter insert. A shipped zombie voice without that insert receives no propagation cutoff behind a wall in the exe either; the probe alone does not filter it.

**Propagation checks.** `sound_propagation_clear` / `_wall` place `Wea_Imp_Bullet_Dirt` at equal 4 m distances with clear space or `LT_PlywoodWallFront01.obj` between it and the listener. Its filter flags are 0, so both retain the authored 12064 Hz distance cutoff. `Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl.set` has `0x40000000`, so the zombie-door cases muffle it with the Safe House door closed and restore its distance cutoff when opened. `GPE_Alarm_Warning.set` has only `0x80000000`: it asks the field callback, without a wall probe. Propagation is owned per requesting set, including children flattened from an SMP.

**Nightmare.** The opening-horde `Zmb_Hord3_Vox_ChaseScream_Rd_M00_Part1_A.set` (`C2D0566F`) has filter flags 0. `sound_propagation_flags` checks identical cutoff series behind a wall and in clear space at matched distances. The second-horde set (`C2D05351`) has no filter insert. Neither should receive propagation merely because it is positioned.

**Owner reuse remains open.** The kit owner is a pointer; switch-table entries are keyed by that value (`0x5CADB0` / `0x5CAE10`). The kit destructor (`0x75EF30`) does not clear them, while world reset does (`0x5C0D60` → `0x5CACD0`). Allocator-dependent reuse changes some diagnostic `Material` fields in repeated unchanged builds. This is an investigation, not an established retail bug. Audible opening-horde balance, wall/door timing, XAPOFX-exact reverb, pooling and perceived-source geometry remain open below.

**Panning.** The executable's pan insert runs its own matrix path (`0x5F2950` dispatch, `0x5F2980` for a 2D source, `0x5F2BB0` for positioned sources). `0x5F2EA0` computes two pan coordinates for each source channel; `0x5E0830` weights them by active micro gain, and `0x5E1D30`/`0x5E1D90` store them. `0x5D39C0`, `0x5D3D90` and `0x5D4A70` turn the first coordinate into stereo speaker levels. This path does not call X3DAudio. `0x5F3310` projects the source direction onto the listener's right and forward axes and applies the inside/outside cosine thresholds from `_Mic_Config.mic` (`0x5EAC20`, `0x5E0D00`). `0x5F26E0` applies the pan insert's side bounds; `0x5F2EA0` selects dynamic position (channel flag `0x10000`), fixed per-channel position (`0x20000`), or a distance blend of the two (`0x30000`) using the insert's distance bounds and side blend. `0x5F40C0` adjusts the source position when a volume insert requests its box projection. The 2D route (`0x5F2980`) takes fixed per-channel positions or, for flag `0x100000`, two draws from the first and second axis's spread ranges. The engine now runs the positioned matrix for its one active FPS micro and the 2D pan insert per source channel. The 256-entry dB curve at `DAT_00C8BF20` matches `round(1000 log10((255 − index)/255))`, with a silent last entry. Sets without a pan insert retain direct channel routing.

The shipped pan scan (`zd_sound --scan-pan`) finds 8,765 sets with a pan insert; 1,402 have a stereo wave. The channel flag counts are 15,813 dynamic, 30,277 fixed, and 3,530 blended (archive occurrences). In a 4 m mono `Wea_Imp_Bullet_Dirt` sweep, left/right PCM RMS is 88.19/88.19 ahead, 124.76/0 left, 0/124.76 right, and 88.19/88.19 behind. At 1.5 m, stereo `ZMB_GRB_STD_FirstCrunch_A1` (blend 1–2 m) gives 3461/3435 RMS ahead, 4296/1967 left, and 2013/4274 right: its two source channels have separate matrix rows. With `--source-2d`, `GPE_Door_Metal_Fence_Handle_Shake`'s fixed pan gives 248.84/325.44 RMS and `Amb_Sfx_TrashesThrow`'s random spread gives 563.01/131.77 in the deterministic tool run. WAV checks are outside the repo at `/tmp/zdecomp-pan-*.wav`. This is a code and data check; a hardware comparison with retail remains open.

Pan verification checklist:
- **Faithful [V]:** `0x5F2BB0`/`0x5F2EA0` choose each channel's dynamic/fixed/blended coordinates; `0x5F3310` uses the shipped MIC cosine thresholds; `0x5F26E0` applies the pan side bounds; `0x5F2980` uses the 2D positions and spread; `0x5D3D90` converts a coordinate through the executable's 256-step stereo level table.
- **Fixed:** `snd::System` sends per-source-channel gains to `snd::Mixer` instead of equal-power gains shared by the whole wave. The set parser retains the blend distance bounds and the MIC parser reads the first FPS micro. WAVs above exercise mono direction, stereo channel matrices, fixed 2D pan and random spread.
- **Needs retail:** compare a mono emitter panned ahead, left, right and behind at equal distance, then a stereo `ZMB_GRB_STD_FirstCrunch_A1` emitter and a 2D random-spread sound with headphones. The source-channel position callback (`0x5E1A30`) and multiple micros are documented limits; wall/door propagation is a separate task. The random spread values stay with a set instance here [I]: `0x5F2980` proves the two draws when that virtual path runs, but its update call schedule has not been isolated.

## Components

Every component resource starts with the modifier header (`0x6ECC80`): `u32 0xC0DEC0DE, u16 mu16_MDF_Version, u32 mu32_Flags, u16 type, u16 mu16_ID, u32 prefab-original ref`; the resource version is the component version.

### Sound kits (`.skm`, class 22)

Loader `0x80B8B0` (component vtable `0xCA4B50`), version 17:

```
u32 m_useBank
  0: key (the sound), u32 m_soundFileType (SLib type: 3, 5, 6, 7)
  1: u32 m_bankCount, that many bank keys
u32 u_PlayMode        low byte the mode; byte 1 == 1 inverts (modes 1, 2, 7); byte 2 the limit kind
                      (1 / 3 a count, 2 custom); byte 3 == 1 re-triggers while the condition holds
  mode 0: nothing follows (1,251 bank-only kits: actors and effects; gamecode picks the item)
  mode 1: u32 mu_PlayActivationZde (an index among the object's zone components),
          activator (0x846F50): u8 1 + u32 mu_MicId (a micro), or u8 0 + an object key
  mode 2: a KUHC condition graph (0x7AC550) evaluated by gamecode
  mode 7: u32 (a scene-mix group index)
u8   has a play exec trigger (its return value is ignored)
f32  play delay (+0x10)
u16  mu_PlayLimit, u16 mu_StopLimit
u32  mu_StopMode      same encoding (mode 1: mu_StopActivationZde + activator)
u8   has a stop exec trigger (its return value is ignored)
f32  stop delay (+0x30)
u16  mu_LocalizerMode (0 static at the object, 1 follows it, 3-7 other), u16 mu_LocalizerFlag
u32, u32 (+0x3C, +0x40)
u32  mu_MaxInstance
u32  localizer count + per-mode tables
```

The player (the per-frame update `0x6E0240`, vtable + 0x38) is a small state machine:

| state | |
|---|---|
| 0 | → 4 if mode 0, else → 1 (→ 7 if a count limit is already reached) |
| 1 | while the play condition holds, add dt; once past the play delay, play (`0x6E0C20`, which respects `mu_MaxInstance`), count, → 2 (no stop mode) or 3 |
| 2 | playing; → 5 when nothing plays any more (with re-trigger: keeps playing while the condition holds) |
| 3 | playing, waiting for the stop condition and delay → stop (`0x6E15C0`), → 5 |
| 5 | modes 1, 2, 4, 5, 6, 7 → 6 (→ 7 at the limit); mode 3 → 4 |
| 6 | re-arm: mode 4 at once, the others when the condition falls |
| 4, 7 | stop and free everything |

Play conditions (`0x6E1770`; stop `0x6E19C0` mirrors them with the deactivation bits 2 and 8): 1 the activator is in the zone; 2 the condition graph; 3 the play count is 0; 4 always; 5 signal bit 1 and 6 signal bit 4 (set by object activation, `0x75EFC0`; 2 and 8 on deactivation); 7 a scene-mix group state (`SLib + 0x1808 → +0x2F14[index]`). The player's reset (`0x813BE0`) sets bits 1 | 4 and every update after the first clears them, so modes 3 to 6 start on the first frames.

**Active at load.** A component only updates on an applied object. An object is applied at load when its `mu32_ControlFlags` has bit 0x4 (`0x632287`: `if (flags & 4) flags |= 8`); `OBJ_ControlApplySet` (`0x6CD450`) switches bit 0x8 later from scripts. The Safe House generator, neon and computer kits (flags 0xC51) wait for scripts; the buzz and the advertising poster (0xC55) start at load.

### Event zones (`.zde`, class 19)

Loader `0x80B220`: modifier header, `u32` config bits, `u8` shape (0 sphere, 1..3 box), `u8`, [v ≥ 4] `u8`, `u32 m_designFlagsInit`, [v > 4] `u32 m_configIndex` (5 = "Sound"), then sphere: `f32 radius, vec3 t_Center`, or box: `vec3 t_Min, t_Max, t_Center`, in the object's local space. The inside test is the zone's virtual + 0x94 (not traced); the engine takes the point into the object's local space and tests the sphere or box.

### Sound fields (`.snf`, class 23)

Loaders `0x7A48D0` (the tail) and `0x835360` (the body):

```
modifier header
u32 version (3); v == 2: u32 m_shareAllBinds; v >= 3: u32 m_linkNewBinds
per layer (2):
  u32 u_BindCount, binds (0x84BAD0):
    u32 u_UID (0x8000xxxx), u32 u_Color, char[0x40] name, u32 (version << 16 | has data)
    version >= 4, has data: u32 u_sharedASlotTag, u8 has shape, shape data (0x859860)
  u32 u_AreaCount, areas: u32 u_UID, u32, char[0x40] name, u32 (version << 16), [older fields]
u32 area mesh key (.geo), 16 floats, 3 floats (the transform)
tail: activator (0x846F50), 2 bank keys (ambience, mix), f32 (+0xA3),
      per layer bind-count x u32 m_sortedBindIndex, u32 m_snfFlags, f32 ray depth (+0xA4)
```

A layer-0 bind usually carries no shape but the tag of a layer-1 bind that has one (`u_sharedASlotTag`). **Shape data** (`0x859860`): `u32 aslotVersion` (6..9), then u8-tagged fields until 0xFF: 2 `mu_VectCount` and twice that many points, 3 `m_loadedBindType`, 4 u8 n + n floats (the transition depth per quad corner, `+0x38`), 5 u8 n + n floats (angles, `+0x40`), 6 u8 n + n curve references (per-side volume curves), 7 the bounding box, 8 `mu_TransitionFlag`, 9 two floats. The factory by type is `0x835C40`; type 2's class (vtable `0xCB16D0`) is a door quad: points 0-1 are one face, 2-3 the other (type 7 adds the mid-line as points 4-5; types 5 and 6 are variants).

**Area UID = bank item index.** The Safe House layer 0 has areas 1..4 → `Amb_SafeHouse_Room_{Hall, Bathroom, Living, TravelAgency}.set` in `SafeHouse_Room_Amb.snk`; layer 1 has 40 Hall, 30 Toilets, 41 Living, 31 Car Agency, 32 Travel Agency → the `.smx` items of `SafeHouse_Room_SMX.snk`. **Per-triangle area IDs**: each triangle of the area mesh has an 18-byte record that the PC K3D loader skips (`vt + 0x1C(n × 0x12)`); its last 4 bytes are `u16 area layer 0, u16 area layer 1` (the Safe House hall's triangles carry (1, 0x28)). `k3d::Element::faceTags` keeps them. The runtime reads them from the geometric's `+0x8C` table (`0x511E00`); which loader fills that table isn't traced.

**Area changes without a bind.** `0x6DE8F0` keeps an old bed only when the next area names the same bank item. Otherwise it calls `0x6DF4A0` to stop the instance and starts the new item through `0x6DF3A0`. The shipped Safe House Hall and Living ambience sets have no fade-out insert. Thus a hard cut at a direct area switch is possible in retail; the door bind's two weighted slots provide the fade while the listener is inside its shape. The engine's bind progression and the selection at a boundary remain [I] below, so a cut at a particular doorway needs a retail check at that same crossing.

**Streaming lifetime** [V exe, data; host bridge I/T105]. At a loader commit (`0x60DE30`), `0x610FD0` calls `0x60EC90` with the new state's world set. It removes objects whose world is absent (`0x6311A0` → `0x632690` destroys the object and its modifiers); objects in retained worlds are kept, not reapplied. Thus their sound-kit players and sound fields keep their instances across `DynLoading`. A field slot stops through `0x6DF4A0` (SLib's set fade-out insert applies if present). The kit player's explicit stop is `0x6E15C0` → SLib vtable +`0xC`; the component's deactivation `0x75EFC0` drives the player to its stop state. The exact ordering of that deactivation relative to the object's deletion remains [I, T105]. `SynchroLoading` uses the same loader commit but normally drops the prior area's worlds. The host used to keep each prior `SoundWorld` alive after the scene swap: its looping field beds and object kits never received a stop, and a retained field was reconstructed and started again on a same-area stream. It now transfers a retained object's component player by its shipped object and component keys, stops the dropped world's players, and rebinds the new field's occlusion callback. The replacement object representation is [I, T105]; the retained/dropped decision follows the exe's world unload.

`tools/check_area_ambience.py` is a headless source-lifetime check. Both directions of the actual Safe House/Subway ↔ Supermarket `SynchroLoading` run end with only the destination field bed: `Amb_SafeHouse_Subway_Hall.set` → `Amb_Bricklane_Supermarket_Int_Subway_SmallRoom.set`, and `Amb_Bricklane_OpenStreet_Day_Lp.set` → `Amb_SafeHouse_Subway_Hall.set`; subsequent same-area `DynLoading` starts each retained field only once. A four-second listener walk in `M04M05_FrontGatestoFrontSwamp` moves from `Amb_Buckingam_Ext.set` to `Amb_Buckingham_Swamp.set`, with the `CryptToSwamp_Door` bind playing `Amb_Buckingham_Crypt.set` and `Amb_Buckingham_Swamp.set` together at its shipped progression before the swamp bed remains alone. Its WAV is written to `/tmp/zdecomp-regress-ambience-gates-swamp.wav`. Positional `SND_RainUnderContainer` and gutter kits remain active while their owning worlds remain loaded; their 3D distance and propagation decide what is heard. `ZOMBI --headless --sound-sources` and `zd_sound --probe-sources --path` list the active field and kit instances for these checks.

**Runtime** (`0x69DE00` each frame; the engine does all of it without gamecode):
1. `0x6DF5F0`: a ray from the listener, in the field object's local space, down by the ray depth (`+0xA4`, 500 m in the shipped data) against the area mesh (`0x6DD790`) gives the area per layer. Then the layer's binds are tested in `m_sortedBindIndex` order (`0x6DDF80`: z ≥ the box's min z, x and y within the box, inclusive, then the shape's own test, its vt+4); a bind whose shape holds the listener wins over the area when the ray's hit is below the bind's top or there's no hit.
2. `0x6DE8F0` / `0x6DBDC0` per layer: state 1 (one area) starts the area's bank item (`0x6DF3A0`: the SLib play with flags 0x20, 2D) and stops the previous one (`0x6DF4A0`); state 2 (in a bind) gets up to 4 areas from the shape's side points (virtual + 0xC, `0x853210`: beyond each face, at the end of its transition depth), each found with the same ray (`0x6DD9A0`), keeps their instances playing, and sets their volumes from the shape's progression through the door (virtual + 8, `0x84CBC0`) through `0x6DD4F0`: side 0 gets `linearToMb(1 − w)`, side 1 `linearToMb(w)` (or `round(curve(x) × 100)` with a side curve). State 0 (outside every area) stops everything when `m_snfFlags` bit 1 is set (it is in the data seen).
3. Layer 1 does the same with the mix bank: the room's scene mix (levels and reverb preset). `rabbids::SoundAreaForManager` (gamecode on the same object) only gives the field to the gamecode's sound manager ([../gpe/doors.md](../gpe/doors.md) 9.2).

**Bind shapes** (the classes `0x835C40` makes by `m_loadedBindType`; base `0x779210`, which sets the open level `+0x60` to 1 and keeps the box at `+0x70` / `+0x7C`). The box (tag 7) is absolute in the field's space, its third vector the middle, and flat (min z = max z, the floor). Per class, vt+4 (inside), vt+8 (progression), vt+`0xC` (the side points):

| Type | Count (layer 0 / 1) | Points, depths, angles | vt+4 | vt+8 |
|---|---|---|---|---|
| 0 (`0xCB16B8`) | 3 / 4 | pairs | `0x84CA00`: within the ends (inclusive) of the segment `0x84C170` picks: the nearest pair (by its middle), or with several, blended toward the next one facing the same way | `0x84C970` |
| 2 (`0xCB16D0`), the door quad | 11 / 62 | 4, 4, 4 | `0x84DD90`: the quad p0 p1 p3 p2 (`0xBBF7F0`, 1e-7 of slack); the transition zone beyond each face (p0p1 pushed out along z × (p1 − p0) by depths 0 and 1, p2p3 along z × (p2 − p3) by depths 2 and 3); the four corner sectors (`0xBBF910`: within the corner's depth, between its zone's side and that side turned by its angle, the angles of p1 and p2 negated). In the plane | `0x84CBC0` |
| 5 (`0xCB171C`) | 4 / 11 | 4, 2 | `0x852FB0`: within depth 0 of the line p0p1 (in 3D), strictly between its ends | `0x852B40` |
| 6 (`0xCB1734`) | 1 / 30 | 6, 4, 4 | as type 2 (`0x84DD90`) | `0x8546C0` |
| 7 (`0xCB174C`), with a mid-line | 6 / 167 | 6, 6 | `0x856910`: the quad p0 p1 p2 p3, or a half-ellipse on either face (`0x856EF0`: p0p1 with depths 0..2, p2p3 with 3..5; across up to the middle depth, along up to the others, the radius `0x856A20`) | `0x8562F0` |

(Counts over the shipped fields.) Tag 1 of `0x859860`'s shape stream is an optional bind-space tree: `0x835F40` reads a `0x548740` box, a u16 count and that many u16 vertex indices, then a u16 child count and the same structure recursively. The host reads this tree to keep the rest of the field aligned; its bind test already uses the explicit vectors and bounding box. Before this, `SND_BrickLane_SNF` (`8B00FD7B`) and `SND_SNF_MThaToBe` failed to load at tag 1. In the Gas Station state this omitted the entire `SND_BrickLane_SNF.obj` field, including its Square area 2 → `Amb_Bricklane_Park_Day_Lp.set` and `Ext_Street_Large_REV_ECH.smx`; only the sewer airlock field remained. The corrected reader loads the two fields in `M11_GasStationtoGasStationSAS1`. An offline listener at (−140.1, 91.6, −1.0), on the Square's shipped mesh triangle, starts both park ambience and outdoor mix (`tools/check_nursery_gas.py`, WAV outside the repo). The Nursery field already loaded; at (42.2, 224.3, −10.0) it selects Nursery / Int. Every progression ends with the open level (`0x84C080`): p' = clamp((1 / max(level, 1e-6)) · (p − 0.5) + 0.5, 0, 1). A layer-0 bind usually has no shape of its own and borrows the layer-1 bind's with the same slot tag, so their open level is one.

**`snf::Interface`** (exe vtable `0xC90010`, DLL global `0x1039A120`; the field is the object's class-23 modifier): vt+`0xC` the area of a layer in state 1 (`0x6DDBA0`), vt+`0x10` the bind's UID in states 2 and 3 (`0x6DDCB0`), vt+`0x18` the layer's progression (`+0x58`, `0x6DDD10`), vt+`0x1C` a bind's open level (`0x6E5B90` → `0x771DF0` the bind by UID, `0x779A90` clamped), vt+`0x24` the layer's area under a world point (`0x6E59C0` → `0x6DD800`: the ray down from the point onto the area mesh, the hit triangle's UID for the layer, `& 0xFFFF`; −1 for none), vt+`0x28` the bind search (`0x6E5A80` → `0x6DD8F0`: the point into the field's space, `0x6DF500`; the first bind in sorted order whose box holds it up to `height` above its top and whose shape holds it, `0x6DE010`; its UID or −1). The doors use vt+`0x28` and vt+`0x1C`, the sound manager vt+`0x10`, vt+`0x14`, vt+`0x18` and vt+`0x24` ([../gpe/doors.md](../gpe/doors.md) 9.2; the weapons' shots, [../gameplay/firearms.md](../gameplay/firearms.md) 8.3).

The ambience beds have no 3D insert: stereo loops on bus 3 (AMB_Loop) or 31, many with a slow volume swell (a time-driven user insert).

**Nursery rain inside the entry and lower rooms** [V EXE/data, I retail audibility]. The shipped `SND_BrickLane_Nursery_SNF.obj` (`8B010F1E`) stays in sector 0. Its `SND_BrickLnNur_SNF.PC.geo` has an `Outside` area triangle at world z `-14.759` spanning the SAS and Nursery rooms. At the user's entry position `(40.767, 198.213, -12.098)`, the camera's downward area ray intersects that triangle: layer 0 selects `Nursery_Rain` (layer 1 selects `Int`); at the deeper Nursery point `(-183.413, 239.349, -8.349)`, it selects `Outside` alongside the sewer field. `0x771630` selects the camera micro 100, `0x6DF5F0`/`0x6DD790` cast the downward ray independently for each field, and `0x6DE8F0`/`0x6DBDC0` start each field's bank item independently. The `Outside` entry is `Amb_Nursery_ExtRain_LP.set`, a 2D stereo loop with no volume user insert. The EXE path traced here does not suppress it because the listener is indoors or because another field overlaps; the host already plays the shipped selection. This strongly predicts full-volume rain in the PC game at those points, but a retail listen at the same position would settle the audible result. No rain attenuation or source change was made for this report.

The positioned sound-kit emitters retain both the owning object's apply flag and the kit modifier header's apply bit (`0x63EBC0`), rather than treating them as one flag. `MDF_ControlApplySet` (`0x752A30`) calls a changed kit's vt+`0x9C` (`0x75EFC0`), which signals and steps its `0x6E0240` player; this stops or restarts a live loop. The twelve `SND_RainUnderContainer*` kits in Front Gates have their modifier apply bit clear at load and are script-activated (weather.md 3). `snd::SoundWorld` now mirrors both initial bits and that callback; a retained world keeps its running player across a streaming commit.

## Volumes

SLib adds everything in integer millibels (mB = 100 × dB = 2000 × log10(gain)), clamped to [−10000, +600], and converts only at the voice. The engine does the same (`snd/slib/volume.h`). A voice's level is:

```
set volume + random (0x5C7980) + file volume (f_Volume x 100) + extra volume (door weights)
+ fade in / out + user-insert volume + 3D attenuation
+ bus chain (group -> ... -> MASTER, each group's level plus what snapshots add to it)
```

Voices below `SND_EmulationThreshold` (−6500 mB) are virtualised: they keep playing, silently. A voice's frequency is `round(sampleRate × clamp(pitch, 0.001, 20))` Hz, the pitch being the product of the set's pitch-target user inserts (`0x5D5390`).

## The gamecode's interface

The gamecode reaches SLib through the `slib::ai` interface (`DAT_00DF81FC`, vtable `0xD20FB0`) and the `SND_*` script functions (ABI numbers from `AIFunctionsMapping.txt`, `data/abi_map.csv`). Instance handles are SLib's (`0x5C4A50` makes one, `0x5C4C70` resolves it: index in the low 9 bits, a check in the rest).

| Call | Exe | What | Engine |
|---|---|---|---|
| `SND_Play(kit, item, owner, flags)` (1538) | `0x811E80` → `0x812720` | the kit's bank 0 (`snk::Interface` +0x10, `0x6E5C40`: kit `+0x3C[i]`), its item (`slib::ai` +0xEC), played by `slib::ai` +0x64 (`0xC33040` → SLib vt+4 with the kit as the instance's owner `+0x14C`), then `slib::ai` +0x90(instance, owner, 1, 1, 0xFF) so it follows the owner object. `flags & 2` clears SLib play flag 2 | `System::playKitItem` (+ `setPosition` each frame) |
| `SND_InstanceIsPlaying` (1517) | `0x810400` → +0x74 (`0xC32E40`) | a state code mapped to 0 (no instance / stopped), 1 (playing), 3, 5, 8; the gamecode tests non-zero | `System::playing` (alive) |
| `SND_InstanceStop` (1528) | `0x811360` → +0x68 (`0xC32D60`) | stop request `0x5D5560(2)` (fade-out inserts run) | `System::stop` |
| `SND_Stop(kit, item, owner, flags)` (1547) | `0x812470` → `0x812880` → +0x14 (`0xC32280`) | the kit's bank 0 item (`snk::Interface` +0x10, `slib::ai` +0xEC); every instance in SLib's four lists that plays it (`+8`'s id) and follows `owner` (its localizer an object's, `+0x8C` = 1: `+0x84`; else none) gets the stop request `0x5D5560(2)`; the flags unread. The menu music's off (`0x101AF840`, items 0 and 1) and the credits' (`0x101AB600`, item 2) | `System::instances`, the owners `SlibAi` made instances follow |
| `SND_InstanceParamSet` (1522) | +0x88 (`0xC32B90`) | ids `0x6E..0x7D`: instance parameter id − 0x6E (instance vt+0x48, `0x5DB130` for a multi-player, which passes it on); ids `0x96..0xB5`: global id − 0x96 (`0xD9C588 + id × 4`), the instance ignored | `System::setParam`, `setInstanceParam`, `setGameParam` |
| `SND_InstanceInsertActivate` (1515) | +0x84 (`0xC32680`) | a user insert on / off (above) | `System::activateInsert` |
| `SND_SwitchSetValue` (1896) | +0x4C (`0xC32510` → `0x5CAD00`) | (owner, variable, value); the player's helper calls +0x4C directly | `System::setSwitch` |
| `SND_SwitchGetValue` (1897) | +0x50 (`0xC32570` → `0x5CAEC0`) | | `System::switchValue` |
| `SND_i_SwitchVariableIsValid` (2425) | +0x48 (`0xC32540` → `0x5CAD80`) | the variable exists | `switchVariables().find` |
| (the dialogues' duration) | +0x34 (`0xC323A0`) | a sound's wave's frames over its rate (the sound's vt+0x14: a set's `0x5E4E80`, in play mode 7 its audio language's file, else its first file with a wave) | `System::duration` |
| (`SND_InstancePause` / `Resume`, the dialogues') | +0x6C / +0x70 (`0xC32950` / `0xC32A10`) | the instance's flag `0x800` set (`0x5D5470`) or cleared (`0x5D5930`) | `System::pause` / `resume`: the instance's voices paused in the mixer [I] |
| (`SND_InstancePosSet`, the dialogues') | +0x9C (`0xC32C10`) | the instance's position (its vt+0x1C) | `System::setPosition` |

[V EXE/data] Sound-kit SCR opcode `0x00020016` is registered by `0x80CDC0` to wrapper
`0x8121C0` and native `0x812470`. It consumes item, owner and flags, restores the selected
modifier to the frame's default, calls the same `SND_Stop` above and pushes zero. The Circus
cage cinematics use it to stop `GPE_Cage01_lp` after moving. `circus_cage_sound` checks the
real cinematic's loop lifetime: at 60 Hz it is playing at frame 720 and stopped by 780;
without this opcode it was still playing at 900, with an unsupported-opcode warning.

**The player's helper** (`HumanPuppetFPS` +0x148; its init `0x10039B30` takes the object's sound kits, type `0x16`, with the IDs 0 to count − 1 through `OBJ_MdfCountGetByType` and `OBJ_MDFGetByID`, in that order: a kit's rank is its place among them): `FUN_10039F00` / `FUN_1003A1C0` play a kit's item into an **instance list** (`{data, count, capacity, item}`):
- if the list holds that item and anything in it still plays (`FUN_10039C30`, `SND_InstanceIsPlaying`), nothing starts;
- otherwise the switch is set on the kit (`slib::ai` +0x4C, when the variable and the value are both ≥ 0);
- a list whose first slot is −1 with item −1 (untracked, `0x10039B10`) plays with `SND_Play(kit, item, owner, flags)` and keeps nothing;
- any other list is reset when the helper's flag (+8, set by its init and after every play) is set: what still plays in it is stopped (`FUN_1003A440`: `SND_InstanceStop`, only when it held an item), then it holds just the item; the play is `FUN_1003A4C0`: the kit's bank (`snk::Interface` +0x10, bank 0), its item (`slib::ai` +0xEC), `slib::ai` +0x64 with the kit as the switch owner and the flags `3 | (x & 0xFFFFFF82)`, x a stack slot never set (known-bugs.md #29), then `slib::ai` +0x90(instance, object, 1, 1, `0xFF`) so it follows the object; the list keeps the instance;
- `FUN_10039F00` plays once for the active viewports (`FUN_102DB580`, at most 4) whose listener is within the item's audible distance (`FUN_10246030`) of the object, or once without a viewport, which single player doesn't need.

A fresh list with one slot 0 and item 0 (`0x1000EEA0`; `SetOn`'s local list, the puppet's `+0x1B4`) is tracked: its slot 0 isn't a playing instance, so it plays through `FUN_1003A4C0`. After each play the puppet sets instance parameter 10 (id `0x78`) on the list from `puppet+0x270` (`FUN_10274DE0` → `0x10039E00`, `slib::ai` +0x88 per instance).

The engine: the helper is the gamecode's (`rabbids::zd_SoundKitPlayer`, `rabbids/sound/sound_kit_player.h`), on the table's functions (`OBJ_MdfCountGetByType` 2478, `OBJ_MDFGetByID` 1106, `MDF_OwnerGet` 665, `SND_Play` 1538, `SND_InstanceIsPlaying` 1517, `SND_InstanceStop` 1528, `SND_InstanceParamSet` 1522: the footsteps' global 11 and the landing's global 10) and the interfaces `slib::ai` (`abi/slib_ai.h`: +0x4C, +0x64, +0x88, +0x90, +0xEC) and `snk::Interface` (`abi/snk_interface.h`: +0x10). The engine implements those with `snd::SlibAi` and `snd::SnkInterface` over `snd::System`, whose banks and items are the handles (`zd_SNK_Bank`, `zd_SLIB_Sound`); the `SND_*` natives (`snd/natives.cpp`) go through the same two, like the exe's through `DAT_00DF81FC` and `DAT_00DAC938`. A run-time object's sound kits are `snd::KitModifier`s (class 22). An instance that follows an object is moved to it each frame (`SlibAi::update`, after the frame's passes), so its user-insert source 2, its own speed, is the object's (the footsteps' run and foley sets read it); the play flags aren't mirrored. The engine's own `snd::ItemPlayer` and `snd::InstanceList` do the helper's work for `zd_sound --kit`, without the viewport loop.

### The world's pause [V the steps]

`WOR_PauseApply` of level 0 (the pause menu, `0x101A0290`; the loading states) reaches SLib: the world's pause (`0x601720`) calls `DAT_00D9CCAC` vt+`0x2C` (`0xC31AA0`) with 0 (level 1: 2), which runs SLib's pause of its level 0 (`0x5C4070`; level 1 for 2); the unpause (`0x6021F0`) calls it with 1 (3), SLib's resume (`0x5C4230`). Per level `l` (0..2):

- **The curves**: default.cfg's `SND_FadeOutCurve[Pauselevel<l>]` (SLib `+0x50[l + 3]`) and `SND_FadeInCurve[Pauselevel<l>]` (`+0x50[l]`; read into the config's `+0x18 + 4l` and `+0xC + 4l` by `0x5D0C70`, [I] copied in that order): `0xB0D04267` (`Curve_WorldPauseFadeIn.crv`) and `0xB0D04268` (`Curve_WorldPauseFadeOut.crv`) for levels 0 and 1, none for 2. The current fade (`+0x7C[l]`, an **integer** in mB: `CVTTSS2SI` stores it; the decompiler shows a float) and its time (`+0x70[l]`, a float).
- **The pause** (`0x5C4070`): the time restarted at the point of the fade-out curve that reaches the current fade (the level and `round(curve(t) × 100)` compared as integers; known-bugs #131, which took them for a float's bits, was the decompiler's mistake), the state "fading out" (`+0x48` bit `0x10000000 << l` set, `0x1000000 << l` cleared), and every instance of the four lists that isn't exempt gets the level's bit (`+4 |= 4 << l`). Exempt: `+4 & 0x4000000`, or (`0x5D63E0`) for level 0 an instance whose resource's flags (`+0xA`: a set's tag 22 `us_Flags`, a scene mix's tag 12, both masked `0x3F9C`) have bit `0x8` (the instance's `+4 & 1`, `0x5D6050`), for level 1 bit `0x10` (`+4 & 0x100000`).
- **Each frame** (`0x5C4440`, from SLib's update `0x5C1EC0`): while fading out, the time advances by the frame's dt (SLib `+0x182C`, the engine's frame time, `DAT_00D93A64`) and the fade is `round(curve(t) × 100)` mB (−10000 without a fade-out curve: level 2 has none); at the curve's end (at once without one) the level is paused (`+0x68 |= 4 << l`) and every non-exempt instance of the four lists is paused (`0x5C3A00` / `0x5C3A80` / `0x5C3B80` / `0x5C3B00` → `0x5D5470(4 << l)`: its pause flags `+0x18`, its voices' vt+`0x58`). While fading in, the same over the fade-in curve (0 without one); at its end every instance's level bit is cleared.
- **Where the fade reaches the voices** [V `0x5D59A0`]: each instance's update (the set instance's `0x5C8A20` → `0x5E20C0`, the scene-mix instances' `0x5DBF40` / `0x5DC530`, the multi-player's own vt+`0x38`) adds the integer `+0x7C` / `+0x80` / `+0x84` of every level whose bit (`+4 & (4 << l)`) it carries to its `+0x24`, once, before `0x5D5390` commits `+0x24` into the volume (`+0x128 = +0x1C + +0x24`; a set instance's children get it through `0x5C6EB0`). So the fade is a volume in mB added to the instance, as the fade inserts' are ([I] a multi-player's children are instances of their own in SLib, `0x5DAD30`, and take it once each, as the flattened sets do here).
- **A new instance** started while a level is paused (SLib's play, `0x5C3860`, without play flag `0x40`) is paused at once with `+0x68` (`0x5D5470`), the same exemptions applying.
- **The resume** (`0x5C4230`): the time restarted on the fade-in curve, the state "fading in", the level's paused bit cleared, every non-exempt instance resumed (`0x5D5930`: its voices' vt+`0x5C` once no pause flag is left).
- **A paused instance isn't updated** (`0x5C24E0` takes only the instances without pause flags, `+0x18`): no age, no sequence, no fade, no scene-mix contribution.
- **The world's reinit** (`0x601880` with 0, `WOR_Reinit`'s, which clears the world's pause flags without the unpause) resets SLib (`0x5C0D60`, unless SLib runs without its engine: the command line's `soundnoengine`, flag 1 of `DAT_00D9B7C0`, `0x5FEA10`): `0x5C3E60` drops each level's fade (a fade-in's instances lose its bit; `+0x7C` 0) and, for the levels paused (`+0x68 & 0xE`), clears them and releases every instance (`0x5D5930`); then `0x5C32E0` destroys every instance of the four lists at once (`0x5C3160`, `0x5C31C0`, `0x5C3280`, `0x5C3220`: vt+`0x40`, `0x5D5380`'s vt+`0x64`, `0x5D5620(4)`), whoever started it; `0x5C73B0` empties the sequences' node pool, `0x5C6350` frees the streams, `0x5CB160` the lists of instances following a switch variable, **`0x5CACD0` the switch manager's values** (every owner's, and the global ones'; the variables stay: Material, MC_State… are back at their first value until something sets them again) and `0x5C5630` the categories' counters. The objects' reinit that follows (`0x601CF0` → `0x632250`: each modifier's vt+`0x1C`) starts the level's own sounds again: a sound kit's (`0x75F340`, vtable `0xCA4B50`) resets its player (`0x813BE0`: its instances destroyed, its signals `| 5`, its state 0 but a once-limited kit's finished 7, its timers 0, its counts 0 for the limit kinds that reset; then a once-at-start kit with a negative delay waits at state 1, or 7 at its limit), a sound field's (`0x738D50`, vtable `0xCA2BF0`) puts both layers back to no area and destroys their beds' instances, so the next frames play what plays by itself from its start.

The menu's cues carry the exemption (`Menu_Butt_PressPause`, `Menu_Butt_List_Move`, `_Select` and `_Back`: `us_Flags` `0x8`), the world's sets don't (`Wea_Mel_Bat_SwapIn`, `PC_Fol_Short`: 0 and 4). So in the original the pause fades the world's sounds out over the curve and holds them while the menu's go on, and the resume fades them back in. And a session's loading (the game flow's `0x1019E040` pauses the world; its loading state's request keeps the worlds, so the commit doesn't reinit) holds what the commit starts, the level's self-starting kits: M00's horde scream (`SND_Amb_Sfx_Horde_Spawn_Part1`, `Zmb_Hord3_Vox_ChaseScream_Rd_M00_Part1_A`), its map fade-in snapshot (`SND_StartMap_SMX_Special_M00`), the area beds; the end of loading's reinit (`0x1019DA00` → `WOR_Reinit`) releases them and destroys them, whether the loading video was skipped or ran out, and the level's kits and fields start theirs again as the player gets in. The return to the front end (`0x1E`: its request's commit is followed by `WOR_Reinit`, `0x101B2100` with `+0x29`) ends what the session left playing the same way: the dialogues' end (`0x10298CC0`) stops the voice alone, and the Prepper radio's static (`Sfx_Speaker_DRC_static_Lp`, [../gameplay/flow/dialogues.md](../gameplay/flow/dialogues.md) 3) plays on through the pause menu until that reinit.

**In the engine** (`snd::System::worldPause` / `worldReinit`, through `wor::Objects::setSoundPause`, which the world's pause, unpause and reinit call): the levels, their curves, the exemptions from the sets' and scene mixes' flags, the holds (an instance's sets' and snapshots' pause flags; `SND_InstancePause`'s `0x800` is one of them), the hold of what starts while a level is paused, the skipped updates of held sets and snapshots, the reinit's release and its destruction of every instance, then the scene's kits' and fields' reinit (`snd::SoundWorld::reinit`, after the objects' modifiers' vt+`0x1C`; the engine keeps the scene's kits and fields in its sound world). The fade is added to the instance's volume as `0x5D59A0` does (`System::pauseFade`, integer mB); the reinit's switch values are freed (`System::worldReinit`), the rest of `0x5C0D60` has nothing to see here (the node pool, the streams, the follow lists, the counters: the instances' voices and counts go with them). Checked by `sound_play_modes`, `sound_music_anxiety_pause`, `video_loading_sounds` and `wake_resume`; `zd_sound --kit … --pause-at S --resume-at S --reinit-at S` prints the fade. The shape (`Curve_WorldPauseFadeOut.crv`: 0.65 s: −1.2 dB after 0.1 s, −10 dB at 0.4 s, −17 dB at 0.5 s, −50 dB at 0.6 s, silent at 0.65 s) is slow to start and falls steeply at the end; whether that is the abrupt fade the user heard stays a retail check (below). Until 2026-10-16 the reinit didn't destroy anything: what the pause held played on from where it was held, and the radio's static left by a quit during the Prepper's line played on in the menu and the next session. Checked by `video_loading_sounds` (`tools/check_loading_sounds.py`) and `wake_resume` (`tools/check_wake_resume.py`: the menu after such a quit plays its music alone).

## Music

There's no music middleware either: the music is an engine component, **SNL** (component class `0x29`, the `.snl` resource), which plays the entries of a **music description** (`SNL_Link`, the `.sld` resource) as ordinary SLib instances and changes from one entry to the next through the description's **transitions**. The gamecode asks for music by id through `snl::Interface`: `rabbids::MusicManager` holds one music and its priority, the levels' `rabbids::MusicPlayer`s ask for theirs from their tests. The names are Just Dance 4's symbols (`SNL_script.cpp`, `SNL_load.cpp`, `SNL_link.cpp`, `SNL_apply.cpp`; `SNL::i_StartRq`, `SNL_Link::pt_GetTransition`…) and the loaders' serializer labels. Code: `engine/src/engine/sound/snd/snl/` (`link.*`, `modifier.*`, `snl_interface.*`), `engine/src/gamecode/rabbids/music/`.

```
rabbids::MusicPlayer (153, the levels' SND_Music_* objects) ─┐
the death's camera (0x10191E10), the death's recap (0x1019E870) ─┴► rabbids::MusicManager (Mng_Music.obj, AI manager +0x88)
   ─► snl::Interface (DAT_00DAC930 / DLL 0x1039A124) ─► SNL modifier (Mng_Music.snl) ─► ZombiU_Musics.sld
   ─► per entry: a set (+ a scene mix), per change: a transition (fades, a stinger) ─► SLib instances
```

### The description (`.sld`, `SNL_Link`) [V 0x81A1B0]

One file, `ZombiU_Musics.sld` (`C2D0197B`, version 6), which `Mng_Music.snl` names. Its load callback (`SNL_Link::p_Callback_Load`, `0x81A1B0`) reads, after `u32 u_Version` (< 7):

```
u32 mu_EntriesCount
per entry (mapt_Entries[i], +8):
  u32 u_Type, key            the sound (+0), loaded as that SLib type (0x5C4880); 3 (a set) in the data, 0 for none
  [v >= 5] key               a scene mix (+4), loaded as type 5
  [v != 0] u32 u_Name        the entry's name (+0xC): the music id the gamecode asks for (else its index)
  u32 au_TransitionIdx[mu_EntriesCount]   (+8, 0x4EA410) the transition to each entry
u32 mu_TransitionCount
per transition (mapt_Transitions[i], 0x44 bytes, +0x2C):
  [v >= 6] u16 u_UserCount, u16 u_TransitionMode (+2)    (else u16 u16_UserCount, mode 0)
  u16 u_ModeStop (+4), u16 u_TrigModulo (+6), u32 u_TrigMarkerName (+8)
  key fade-out curve (+0xC); [v >= 4] f32 f_FadeOutScale (+0x14); f32 f_FadeOutDelay (+0x10); f32 f_SyncPositionDelay (+0x20)
  [v >= 5] f32 f_BackInDelay (+0x18), f32 f_BackOutDelay (+0x1C)
  key fade-in curve (+0x24); [v >= 4] f32 f_FadeInScale (+0x2C); f32 f_FadeInDelay (+0x28)
  key aux punch curve (+0x30); [v >= 4] f32 f_AuxPunchScale (+0x38); f32 f_AuxPunchDelay (+0x34)
  u32 u_Type, key            the stinger ("Xtra" sound, +0x3C), loaded as that type
  f32 f_XtraSoundDelay (+0x40)
```

`AfterLoading`'s `BuildEntriesLookup` (`0x819E00`) maps the names to the indices (the registry at `+0xC`); `pu_GetEntryIdx` (`0x81AE90`) returns −1 for an unknown name. `pt_GetTransition(from, to)` (`0x81AE20`) gives none for the same entry or one out of range, else `transitions[entries[from].au_TransitionIdx[to]]` (none past the last). The shipped file: 103 entries (the names 0 to 108, all different), 42 transitions. Transition 0 is the default, used by 10,401 of the entry pairs: the current sound fades out over `Out_FastExp.crv` in 0.5 s, the next starts at once. Every shipped transition has `u_TransitionMode`, `u_ModeStop`, `u_TrigModulo` and `u_TrigMarkerName` 0, no aux punch curve and no back-in or back-out delay; 13 have a stinger (`zd_sound --music` lists them all, and which pairs use each).

Entry 0 (name 0) is `Mus_Silence.set` (a looping 0.21 s silence on bus 13), the "stop" music. Entries 1 and 2 (names 8 and 9) have no sound: they play SLib's hole (below). Of the 100 entries with a set, 95 play on bus 13 (`MUSIC_Off`, −600 mB) and 6 on bus 26 (`CINE`): the two death musics, `Mus_Endure_SafeHouse_Outro.set` (name 41) and `Mus_Escape_Nightmare_Part2_Outro.set` (name 65), are the only ones whose `us_Flags` exempt them from the world's pause (`0x8`, and `0x18`: levels 0 and 1); every other music is faded out and held by the pause menu and the loadings ([The world's pause](#the-worlds-pause-v-the-steps)). The loops are **stems**: 4- or 6-channel waves (three stereo layers, not surround) whose layers user inserts with channel masks turn up and down from the global parameters 1 (the nearest threat's distance) and 3 (the threats' count), which the enemy manager sets every frame (`Mus_Map_Fight_Lp_Vol_Ch0-1.crv`, `…Ch2-3.crv`, `…Ch4-5.crv`). Eight sets have a 3D volume insert and five read the distance to the listener (user source `0x33`): the music plays where its player's object is (below).

### The SNL modifier [V 0x762390, 0x7771C0, 0x778D20]

`Mng_Music.snl` (`0E00D1A6`): the modifier header (version 4, flags `0x25`, class `0x29`, ID 0), then (`0x819450`) `u32 u_Version` only when the header's version is 0, then the `.sld`'s key (`+0x2C`), which the resource manager loads into `+0x30`. The modifier (`0xD0` bytes, constructor `0x762390`, vtable `0xCA5070`) keeps three **instance slots** (`SNL::tt_Instance`: the sound, its scene mix, and the fade volume it gives the sound): the current (`+0x5C`), the next (`+0x68`), the stinger (`+0x74`), and, for a change made during a change, the old one (`+0x8C`) and its stinger (`+0x98`); its state (`+0x38`), its **clock** (`+0x3C`: the time since the transition's point), the current and next entries (`+0x4C`, `+0x50`), the play flags (`+0x34`, `0x22`) and the position its sounds play at (`+0xB8`).

**Playing a sound** (`0x779160`): SLib's play (vt+4) with the flags `0x22` (`0x20`: the start request waits for SLib's next update, `0x5C3860` → `0x5C24E0`; `2`: the instance isn't destroyed when it's over, the SNL destroys it), the modifier as the switch owner and the release callback `0x7628A0` (which clears the slot of a destroyed instance). An entry without a sound plays SLib's **hole** (`SLib_hole`, type 4, `DAT_00D9B79C` made by `0x5C0E40`: an instance, `0x5DB6E0`, that plays nothing for its `+0x10` seconds, set to 1, with the loop flag 1 it never ends, `0x5DB840`). A slot's sound is **destroyed** at once by SLib vt+8 (`0x5C1C20` → its vt+`0x64`); a mix is **stopped** to end by itself (`AutoDestroyInstance`, SLib vt+`0xC`: its fade-out curve runs). The fades are the instance's `+0x24` (added every frame: SLib's commit `0x5D5390` clears it); `+0x128` is the last committed volume (`+0x1C` + `+0x24`). A next sound and a stinger are delayed with `0x5D5820` (the instance's `+0xD0`, a start time on the wall clock, `0x462670`). Every apply, every slot is placed at `+0xB8` (`AllInstance_SetPosition` `0x777090` → `0x5D58A0`: a set position, `+0xA0`), so the music is positioned at its player's object.

**`i_StartRq(name)`** (`0x778D20`, `snl::Interface` vt+`0xC`), by state:
- **0, 4** (silent): the slots emptied, the entry's sound (or the hole) and its mix played into the current slot; clock 0, state 1. (`0x5D55A0(1, 1)` also turns on the sound's cue tracking, `+4 | 0x80`, which only the cue-synchronized transitions read.)
- **1, 5** (playing): the transition from the current entry; none (the same entry): nothing, except in state 5 with nothing left playing, a start from silence. Else the next slot emptied, the clock set by `f_InitTriggerClock` (`0x7786A0`: 0 for `u_ModeStop` 0; mode 1 waits for the current wave's next cue of `u_TrigMarkerName`, every `u_TrigModulo`-th, mode 2 for its end, the clock starting that far below 0), the next played (`NextInstance_Play` `0x777D70`: delayed to `f_FadeInDelay` − clock), the stinger (`XtraInstance_Play` `0x778610`, delayed to `f_XtraSoundDelay` − clock, written over any stinger still in its slot), both fades applied once (`0x7785D0`), state 3 (2 below 0). With `u_TransitionMode` 1 the old current sound is held (paused, `0x800`, `+0xAC`) for a change back (`NextInstance_Resume` `0x777E70`).
- **2, 3** (changing): the old slots emptied; `OldInstance_init` (`0x7781B0`): a start of the current entry turns the next into the old one (a change back), another turns the current into the old one and the next into the current; `CrossBack_VolumeInit` (`0x777870`): the old fades to −10000 mB over `f_BackOutDelay` (none: destroyed at the next apply), the current comes back from its fade over `f_BackInDelay`; state 5, then `i_StartRq` again from there.

**`Apply`** (`0x7771C0`, the modifier's vt+`0x38`, in the object pass): a stinger that's over destroyed; the old ones faded (`0x777FC0`: destroyed once their committed volume is below −9999 mB or without a rate); then by state:
- **1, 4, 5**: the current's and next's sounds and mixes that are over destroyed (`Instance_Clean` `0x777B60`); with neither left and a state other than 1, `Reinit`; in state 5 the current's fade back in until `f_BackInDelay`, then state 1.
- **2, 3**: the clock advances by SLib's frame time (`+0x1834`, wall clock) in state 3; past `f_FadeOutDelay` the current's mix is stopped; the current's fade-out is `i_GetVolume(clock − f_FadeOutDelay, f_FadeOutScale, curve)` (`0x778C20`: x = t / scale, clamped to the curve's range, `round(curve(x) × 100)` mB; 0 without a curve) and once it's over (the scale, or the curve's last x, reached; without a curve at `f_FadeOutDelay`) the current sound is silenced (`+0x1C` −10000) and destroyed; the next's fade-in likewise from `f_FadeInDelay`; once the current is gone and the fade-in is strictly over, the next is the current, state 1.

**`i_GetStatus`** (`0x6E58F0`, vt+`0x14`): 1 while the current or next slot holds a sound. **`i_StopRq`** (`0x779090`, vt+`0x10`): the current, next and held sounds stopped (their fade-out inserts), the stingers and old ones destroyed, state 4 (the DLL never calls it). **`Reinit`** (vt+`0x1C`, `0x7629D0`; the object's init `0x632250` runs it at every world reinit): every slot's sound destroyed, the mixes stopped, the entries −1, state 0: **the music ends at a world's reinit** (the end of a loading, a rebirth).

The SNL's natives (`SNL_Start`, `SNL_Stop`, `SNL_StatusGet`, `SNL_PosSet`: ABI 1574–1577, registered as `0x10000`+`0x29`… by `0x819630`) aren't used: no shipped SCR script has their words and the DLL calls none.

### The gamecode [V]

**`rabbids::MusicManager`** (hash `0x84447411`, `0x40` bytes; registration `0x102BBC10`, vtable `0x1034B9A8`; `_kit_interne`'s `Mng_Music.obj`): its attach (vt+`0xC`, `0x102BBBB0`) sets the AI manager's `+0x88`; its init (vt+`0x48`, `0x102BBA40`, from the AI manager's init) takes the object's SNL modifier of ID 0 (`OBJ_MDFGetByID(object, 0x29, 0)`, `+0x34`) and sets no music (`+0x38` −1) and no priority (`+0x3C` −1); its update (vt+`0x4C`, `0x102BBB50`, the AI manager's update after the weather's) sets both back to −1 once the music is silent (`i_GetStatus` 0).
- **Play** (`0x102BBA80`, music, priority, playing priority, position): only another music than the current one, with a priority above the current one's; the current priority becomes the playing priority, `i_StartRq(music)`, `SetSoundPosition(position)`.
- **Stop** (`0x102BBAD0`): plays the music 0 (the silence, through its transition) at priority 0 and the zero vector, when the current music isn't 0 and its id + 1 is above the current priority: the argument isn't read and the id stands where a priority would ([../known-bugs.md](../known-bugs.md) #159).

**`rabbids::MusicPlayer`** (hash `0xD437FA79`, `0x280` bytes, base `rabbids::AIBasic`; registration `0x10250790`, constructor `0x10250440`, vtable `0x10345460`): `m_Test1` (`+0x30`), `m_Operator` (`+0xB0`), `m_Test2` (`+0xB8`), `m_TestStop` (`+0x138`), `m_TestStop1` (`+0x140`), `m_OperatorStop` (`+0x1C0`), `m_TestStop2` (`+0x1C8`), `m_Persistant` (`+0x248`), `music_ID` (`+0x24C`, default −1), `music_Priority` (`+0x250`), `music_Priority_Playing` (`+0x254`, default −1: the priority's), `music_Delai` (`+0x258`), `m_ExecutionTriggers` (`+0x25C`), `AlreadyPlayed` (`+0x26C`, written, never read); run time: the state `+0x270` (0 waiting, 1 played, 2 stopped), the delay's time `+0x274`, the pending flag `+0x278`. Its reset (vt+`0x10`, `0x10250750`) clears the three. Its update (vt+`0x1C`, `0x10250520`), while its AI modifier applies:
1. Unless it has played (or with `m_Persistant`): the two start tests. A trigger without a method (`+0x28`) counts as passed for `m_Operator` 0 only; one with a method passes when its run (`0x102FE8D0`) isn't 0. Operator 0 needs both, 1 either, any other value never starts. Passing arms the delay.
2. After `music_Delai` (the updates' dt, counted from the next frame), when the AI manager has its music manager: state 1, the play with the object's position, `AlreadyPlayed`, then `m_ExecutionTriggers` (those with a method).
3. Once played, with `m_TestStop`: the stop tests, both needed (an empty one passing), and only with `m_OperatorStop` 0 (with 1 an empty second test returns at once and only operator 0 stops: [../known-bugs.md](../known-bugs.md) #158); then the manager's stop and state 2.

The 153 shipped players: 24 use the enemy manager's `EnemiesZombiSeePlayer`, `EnemiesZombiLastOneIsDead` and `EnemiesZombiGrabPlayer` (the **anxiety** music: a zombie aware or attacking within `ms_StressMusicZombieDistance`, 30 m, starts the area's anxiety loop, persistent, priority 31 then 10; once none has been for 0 s and the followed threat is dead, its outro at 32), the others zones (`Test_PivotInBV`), spawners, doors, missions, sequencers and timers. `_kit_interne`'s own `SND_Music_AllMap.obj` asks for the silence (0) at priority 1 after every world reinit. **The Nightmare** (M00, `MNightmare_N01_EscapePursuers_SND.wor`): `SND_Music_Silence` (8, the hole, persistent, priority 1), `SND_Music_Escape_Part1` (62, 2.5 s after the start, priority 100 then 90: the change from the silence plays `Music_Stinger_M00_Nightmare_Escape_Part1_Start.set` over it), `…Part1_Outro` (63 at `LD_sortie_teleport`), `…Part2` (64 at `LD_ZDE_spawn_sleepers`, its stinger `…Part2_StartB`) and `…Part2_Outro` (65 at priority 12000 when the player tries the exit's `GPE_DoorSAS_Loading`: `Test_PlayerTryToOpen`; transition 29, a 0.1 s fade-out of Part2 and `Mus_Escape_Nightmare_Part2_Xtra.set` over it), which plays on through the exit's loading (its flags exempt it from the pause) under the title event.

The players of the opening's other missions [V data] (music, priority / playing priority, delay; what starts it):
- **M01** (`MSafeHouseRo_M01a_ActivateLights_SND`): `SND_Mus_01_CCTV_BOB_Mood1` (68 `Mus_Mood1_SafeHouse`, 50/50; applied by the CCTV sequence), `SND_Mus_02_Anxiety_Silence_M01` (8, 51/51; objective 1.4 validated), `SND_Mus_03_ZmbBag_Kill_Fear_Outro` (105, 52/33; objective 1.6 validated), `SND_Mus_04_CCTV_Hack_Mood1_Iddle` (104, 53/2; applied), `SND_Mus_05_SubHall_Discover_Chill` (106, 54/3; the subway's far-corridor zone, then it switches itself off), `SND_Mus_06_SubHallDiscover_Silence` (9, 55/4; the badge zombie's zone without the badge, item 523). `SafeHouse_Common`'s `SND_Music_Safehouse_M01_Anxiety` (53 `Mus_Anxiety_Safehouse_Lp`, persistent, 31/10, either: a zombie sees the player; it applies the end) and `…_Anxiety_End` (54, persistent, 32, 1.5 s; none sees the player and the followed one is dead; it switches itself off).
- **M02** (`MBrkLnSM_M02_HackSMcams_SND`, `…_Int_SND`, `MBrkLnSMin_Topo_SND`, `BrickLane_CommonSupermarket_SND`): `SND_Music_Mood_DiscovExt` (36, 10/9; its zone), `SND_Music_Escape_Supermarkt` (57, 110/110; the player tries `GPE_Door_Wood02ns($150)`), `SND_Music_EscapeScreamer` (58, 110/110, 1 s; the super screamer has a target), `SND_Music_Escape1_Outro` (84, 111/40, either: the alarm zone or `Test_SNF_ActivatorInArea` in warehouse area 12), `SND_Music_EscapeScreamer_Outro` (83, 111/110, either: the screamer dead, status 1, or objective 2.12), `SND_Music_SilenceEscapeEnd` (0, 141/1, either: the same), `SND_Music_AnxietyBack` (8, 40/1) and `SND_Music_Silence` (0, 35) on their zones, the area's anxiety 45 / 46 (`Mus_Anxiety_BrickLane_A_Lp` / `_Outro`).
- **M03** (`MSafeHouseRo_M03_ResistHorde_SND`): `SND_Music_Horde_Endure_01` (40 `Mus_Endure_SafeHouse_lev1`, 50/50, 0.4 s; the M03 dialogue's sequence 2 over and no dialogue playing), `SND_Music_Horde_Endure_End_01` (41, 60/60; objective 3.2 validated).
- **M04** (`MBukPa_M04M05_SND`, `Buckingham_CommonFront_SND`): `SND_Music_Endure_Gatling` (38 with `Gatling_AmbMasking_Lower.smx`, 140/140) and its outro (82, 141/40), applied by the gatling sequence (their stop test isn't read: `m_TestStop` 0); `SND_Music_Fear_FirstArmored` (66, 140/139, 2 s; the armored zombie's zone while its spawner's status is 0, alive) and its outro (81, 141/140; status 1, dead); `SND_Music_Fear_Surprise2` (66, 140/140; the surprise pair has a target) and its outro (67, 141/140; dead); `SND_Music_Mood_FrontBuckGates` (55, 33/32; the M04 dialogue zone); the area's anxiety 42 / 43 (`Mus_Anxiety_Buckingham_Lp` / `_Outro`).

Not all the game's music goes through the SNL: sound kits play music sets as emitters or for the cinematics (the radios' `Music_Radio_*`, the music boxes, `SND_Music_Choir.skm`, `SND_StingerMusic.skm`; the menus' music is the front end's own kit). In the Nightmare, `SND_Music_Escape_Part1_Stinger.obj` and `SND_Music_Escape_Part1_SMX.obj` (`Music_Stinger_M00_Start.set` and its `.smx`, at the start) are kits started by `Test_AlwaysTrue` through their serialized triggers.

The other callers: **the death** (`CAM_PlayableActorCamera`'s death flag, `0x10191E10`): unless multiplayer, music `0x29` (41, `Mus_Endure_SafeHouse_Outro.set`) at priority 4000 with the loading kit's item 10, or in the Nightmare (the game flow's map `+0xA8` `0x68`) only music `0x41` (65); **the death's recap** (`0x1019E870`, three seconds in): music 2 (`Mus_Gen_Screen_Scores_Lp.set` with `GameOver.smx`) at 5000. Nothing of the music is saved; at a rebirth or a loading the world's reinit ends it and resets the players, which ask again.

**In the engine.** `snd::SnlLink`, `snd::SnlModifier` and `snd::SnlInterface` (registered as `"snl::Interface"`, the DLL's `g_snl_Interface`); `snd::System` gives them SLib's deferred start (`PlayParams::deferred`), the start delay (`startDelaySet`), the destroy (`destroy`), the per-update volume (`volumeAdd`, `committedVolume`), the hole (`playHole`) and the frame time (`frameTime`). The gamecode: `rabbids::MusicManager`, `rabbids::MusicPlayer`, the death's and the recap's requests, and the enemy manager's three tests. The tools load `Mng_Music.obj` and `SND_Music_AllMap.obj` with the kit's managers ([../deviations.md](../deviations.md) T10). Not mirrored ([../deviations.md](../deviations.md) T175–T177): the cue-synchronized transitions (`u_ModeStop` 1, 2: the cue tracking and `TriggerClockUpdate` `0x7782E0`), the held sound of `u_TransitionMode` 1, the aux punch's sends (`+0x150..+0x15C`), all unused by the shipped transitions; SLib's wall clock for the frame time and the delays (the update's dt here); the release callback (the slots test their instances instead); a test whose method the gamecode doesn't mirror counts as failing in a music player (in the original it's bound).

**Checks.** `zd_sound <Data> --music` lists entries, transitions, sounds, buses, waves and inserts. `ZOMBI --headless --music` (implies `--sound`) records requests, SNL states, instances and levels; `--sound-wav` writes audio outside the repository. `sound_music_nightmare_exit` covers both horde sections, their stingers and the loading-exempt outro; `sound_music_anxiety_pause` covers threat music and pause/resume fades; `sound_music_death_rebirth` covers death, recap and reinit. The Supermarket and trigger checks below cover world-driven starts and stops.

### The distance to the player (`rabbids::SND_DistancePlayer`) [V]

`rabbids::SND_DistancePlayer` (hash `0xE8648E1A`, `0x30` bytes, no fields beyond `rabbids::AIBasic`'s; registration `0x10250F70`, constructor `0x10250EC0`, vtable `0x103455A0`) feeds the sound system a distance: each frame its object applies (update `0x10250DC0`) it sets **global parameter 20** (`slib::ai` vt+`0x88`, id `0x96 + 20 = 0xAA`; `SND_InstanceParamSet`) to the distance between its object and the first active player's actor's object (the origin without one). Its one method, `Exec_ComputeStartStop` (`0x10250D10` → `0x10250D40`, {`m_Start`}), sets that parameter to 0 when `m_Start` is 0 and applies or removes its object as `m_Start` says. The data has one, M10's `SND_Global20_Chill_Labyrinth`: `SND_Chill_SewerBoo_Activation` sequence 0 applies it when the player enters the sewer fall's zone (`SND_Water_FallOnNPC`), sequence 1 switches it off once `SEQ_Spawn_Bouh` is over. (`rabbids/sound/snd_distance_player.cpp`; checked by `script_methods`.)

### Music and sound trigger verification (2026-11-04)

- **Faithful [V].** `MusicManager`'s priority comparison, playing priority and silence request follow `0x102BBA80`, `0x102BBB50` and `0x102BBAD0`. `MusicPlayer`'s pending delay, AND/OR tests, execution triggers and stop test follow `0x10250520`. The PC's stop rules (#158 and #159) remain in effect. No transition into entry 57 in the shipped SLD specifies a stinger. The alarm cue is a separate sound kit.
- **Fixed [V].** The kit loader `0x80B8B0` reads the four serialized triggers through `0x7AC550`. It runs play and stop predicates through `0x6E1770` / `0x6E19C0` and dispatches the extra triggers at play/stop in `0x6E0C20` / `0x6E15C0`. The trigger's decoded state persists between calls and resets with the player (`0x813BE0`, `0x7AC660`). The DLL evaluates its ordinary `ai::Trigger` through `0x700CD0`. T283 describes the host bridge and its limits.
- **Fixed [V].** `Test_SNF_ActivatorInArea` (`0x1002EA30 → 0x10033C10`) reads the current layer's area or selects the bind's side with the strict threshold `progression > 0.5`. The SNF slots are `0x6E5AB0 → 0x6DDBA0` for the area and `0x6E5AF0 → 0x6DDBE0` for the sides. The last four tests listed in T175 are now registered. All 29 method names referenced by the 153 shipped music players now resolve to registered implementations. `Test_IsNearEnough` (`0x10030E50`) uses the squared distance and defaults the second object to the first player's puppet. `Test_IsLooting` (`0x10030DB0`) matches the open inventory's loot object. `Test_BlueLight_MsgLD_IsAnalyzed` (`0x10030310`) checks the scanner pickable's analyzed state from `m_Object`.
- **Headless [V].** `sound_music_supermarket` presses E at `GPE_Door_Wood02ns($150)`. Entry 57, `Amb_Sfx_AlarmBell_Scream_Start` and `Zmb_Hord3_Vox_Scream_Rd` start at frame 76. The warehouse placement enters sound area 12 at frame 481, requests 84 at 482 and retires 57 by 512 through the default transition. `sound_music_nightmare_exit` picks up the separate opening stinger and the second horde's `Mus_Sfx_Stinger_Booh_M00` at frame 1381. `sound_trigger_nightmare_foley` enters the shipped vending-machine and metal-junk volumes and plays their authored sets at frames 181 and 301.
- **Needs retail.** Compare the cue mix and the timing during a continuous Supermarket approach and entry. The warehouse probe places the player in the shipped destination area. Check the Safe House's `SND_PC_Climb_Down_Metal_Shutter` on the actual slide path. Its serialized volume uses the same predicate as the two verified Nightmare foley volumes. T176, T177, T275 and T283 cover the remaining differences.

The three existing music probes retain the same sequence of current and pending entries. Their text now includes sound fields, updated instance IDs and the new kit cues. The separate `flow_nightmare_run` gameplay trace is identical. The new Supermarket and Nightmare foley probes repeat line for line.

## The engine's implementation

- **`snd::System`** (`snd/slib/system.*`): resource caches (sets resolved with their parents), instances (a set, multi-player, snapshot or wave; a multi-player's children are flattened into the one instance, sharing its owner and parameters), the play modes, fades, the user inserts' state machine (volume and pitch targets), switch variables, instance and global parameters, snapshots' bus levels and aux sends, type-24 distance filters, 3D and bus levels, all per frame on the game thread. `update` runs the snapshots first, so every voice that frame hears the buses and room reverb they set.
- **`snd::Mixer`** (`snd/slib/mixer.*`): voices resampled to 48 kHz (SLib's mastering rate) with a 16-tap Blackman-windowed sinc, 128 phases with linear interpolation between them (for a 32 kHz source: 83 dB SNR at 1 kHz, 71 dB at 10 kHz; −0.1 dB at 12 kHz, −0.4 dB at 13 kHz, −2.4 dB at 15 kHz); stereo out with a source-channel-to-speaker gain matrix, ramped per block; a 6 ms ramp when a voice is cut. A 2D source channel c goes to side c % 2. The per-voice low/high filters run after resampling and before the gains, and slot-0 sends feed `snd::Reverb`. A voice's pitch sets its rate like SLib's frequency (whole Hz); played faster than the output rate, the kernel's cutoff drops (in 1/64 steps) against aliasing.
- **Panning** reads the shipped pan insert's channel flags, fixed positions, distance bounds, side bounds and 2D spread, plus the first FPS micro's angular thresholds. The matrix is computed per source channel and sent to the stereo mixer. A sound without a pan insert keeps direct channel routing.
- **Streaming** (`snd/slib/stream.*`, the original's "SLib Streaming Thread" `0x5D3900`): waves in the `SndStream_` archives, and any over 4 MB, are read 32 KB at a time through `big::Archive`'s ranged read into a 2-second ring per voice, at most 10 at once (`SND_MaxStream[PC]`); a voice starts once its ring is half full. Other waves load whole on the same thread and stay cached.
- **Output**: `platform::AudioOutput` (`platform/macos/audio.cpp`), the default output unit (AUHAL) with a render callback, stereo float32 at 48 kHz; CoreAudio converts to the device's rate. The mixer's mutex is shared by the audio callback and the game thread's short updates.
- **`snd::SoundWorld`** (`snd/world.*`): the scene's kits, zones and both layers of fields (collected by `k3d::buildScene` into `Scene::soundObjects`), updated each frame with the camera as the listener. Kits run the player above on applied objects; the camera stands in for the zone activator (player or micro). A field keeps each bind shape's open level, which the gamecode's doors set through `snf::Interface` (`snd/snf/snf_interface.h`: a run-time object's class-23 modifier stands for the field of the scene's object with its key, deviations.md T28); the bind shapes' tests are `snd/snf/bind_shape.h`.

What plays in the viewer:
- **Safe House** (`--map "/SafeHouse_Room/MAP_Topo/"`): the four room beds with door cross-fades (12 layer-0 doors), the room buzz (`Amb_Sfx_SafeHouse_Room_Buzz.set`: box falloff 4/9/15, 7/10/12, 5/10/20 m on bus 31) and the advertising poster's loop (spherical 0.2/4.6/6 m, −16.6 dB).
- **Brick Lane supermarket** (`--wog M02_SupermarketEXTtoSupermarketSAS1`): three fields (street, supermarket interior, subway airlock; 14 areas), no emitter that starts on its own, and 6 zone-triggered emitters on applied objects (a distant scream, two far screamers, a whisper, sparrows, a far bell) that play when the camera enters their zones.

`zd_sound <Data> <world keys> | --wog <state>` checks all of this without a device: `--list` prints the bus tree, every emitter (whether it starts on its own) and every field with its areas, bank items and door sides; `--render out.wav --seconds N --camera x,y,z[,yaw] | --path x,y,z;...` renders what a listener hears. Write renders outside the repo: they're game audio.

For environmental checks, `--inspect-set <name|key>` prints a set's filter and sends, `--inspect-mix <name>` prints a room's reverb preset and bus sends, and `--source-set <name|key> --source x,y,z --source-only` plays only that positioned set while retaining the world's room mix. `--source-2d` instead sends that set through the unpositioned pan route, without `--source`. `--scan-pan` counts pan modes across the shipped sets. `--stop-source-at S` silences it at time S to expose a reverb tail. The audits of 2026-11-10: `--scan-modes` (the sets' play modes), `--scan-aux` (the aux sends by slot and effect class), `--kit <set>` (a set played on its own, with `--stop-at`, `--pause-at`, `--resume-at`, `--reinit-at`), `--selftest-chain`, and `ZOMBI --headless <Data> --kit-triggers` (every sound kit's trigger methods against the gamecode's registered ones). `--probe-fields --path x,y,z;...` prints the field area at each point. These diagnostic flags affect only `zd_sound`.

`zd_sound <Data> --kit <kit or bank> --item N [--switch Material=Carpet] [--global 11=5] [--iparam 5=0.5] [--every S] [--stop-at S] --render out.wav` plays a bank item the way the player's helper does (the kit's key stands for its component as the switch owner) and prints, whenever it changes and every quarter second, each voice's set, wave, bus, level (with the user inserts' part) and pitch, and each snapshot's weight and the bus offsets it sets; `--items` lists the bank, `--vars` the switch variables. The player's sounds, checked this way (`PC_Gen_Sfx.snk` `8B00FDA5`, `PC_Male_Gen_02.snk` `8B00F46D`):

| Item and settings | Plays | Level, pitch |
|---|---|---|
| 0 `Walk_L_SWITCH`, Material 4 Concrete, global 11 = 0 | `PC_Fs_Male_Walk_L_Concrete.set` (`8700747D`), its waves 01, 02, … in turn (mode 0) | −2321 mB = set −1300 (+ random 0..−100) + user −788 + bus 20 chain −234; ×1.0528 |
| the same, global 11 = 5 | the same | −1533 mB (user 0); ×1.099 at the start, ×1.119, ×1.125, then ×1.1263 (smoothing 0.75) |
| 0, Material 30 Carpet, global 11 = 0 | `PC_Fs_Male_Heavy_Walk_Carpet.set` (`8700747A`) | −2333 mB, ×1.0528 |
| 0, Material 50 NONE | nothing | |
| 0, no switch set | the concrete set (the first value, 0 Generique) | |
| 5 `Land_SWITCH`, Material 10 Wood_Hard, global 10 = 3 | `PC_Fs_Male_Land_Wood.set` | −597 mB (user −364: `VolFStrengh` at 3 m) |
| 5, Material 50 NONE | `HOLE_For_SmpSwitch.set`: no file, nothing | |
| 40 / 41 torch on / off | `Gpe_Flashlight_On.set` / `_Off.set` | −833 mB (−600 + bus 11 chain −234), ×1 |
| voice 0, MC_State 0 Normal, instance parameter 5 = 0.5 | `ONO_RUN_BREATH_NORM_M2.set` (`8B00F24F`) | −1290 mB (user −257: `Vol_Stamina` at 0.5; bus 25 chain −634) |
| voice 0, MC_State 1 Stress | `ONO_RUN_BREATH_PANIC_M2.set` (`4ED00900`) | −1090 mB |
| 34 heartbeat | `MC_Fol_HeartBeat_NoMoreLife.set` + the snapshot | −433 mB; buses 20 / 1 / 12 / 15 at −221 / −300 / −300 / −934 for 3 s, back by 7 s |

## Playing limits

Categories, priorities and `mu_PlayingMaxCount` are applied from `Categories.sca` (`snd/slib/category.*`, `System::admitSet`). Their traced rules [V]: a set instance's start (`0x5C7980`) asks `0x5C9030` first, before the random volume's draw; refused, the instance is dropped (`0x5D5910`). By `me_PlayingLimitation` (`+0xF0`): 0 no limit; 1–4 a limit on the set's own playing count (`+0xEE`, against `mu_PlayingMaxCount` `+0xEC`): 1 refuses the new one, 2 / 4 / 3 stop one of the set's playing instances (`0x5C6C40` the oldest start, `0x5C6AA0` / `0x5C6B70` other orders) or refuse when none qualifies; 5 the category (`mu_CategoryId` `+0xF4`): `0x5CB200` walks the category and its parents, each with a count per owner (the instance's `+0x14C`) when its flag bit 0 is set, else one shared, against its maximum; when one is full, `0x5C90D0` steals the playing instance of the same category (and owner) with the lowest priority (`+0xD4`), the oldest among equals, when its priority is below the new one's (or equal, with the category's `+0x14`), else refuses. **Only mode 5 enters the category count**: `0x5C7980` calls `0x5CB0E0(1, category, owner, instance)` only in that mode; `0x5C90D0` also searches only mode-5 victims. A mode-0 set may still carry the same category ID in its file but cannot occupy that slot. A stop (`0x5C8500`) fades the voice out by the system's `+0x3C` and gives back the counts (`0x5CB0E0(2, …)`). `Categories.sca` (`87006F2C`, 15 entries): after its header, per category a `u16` 1, the name (padded to 64 bytes with `0x7F`), a colour, the id, the maximum, then flags (per owner), and the count of the children that follow it: `Zmb_Bsc_Vox` (`C2D01DD7`) 15 at once over all zombies, its children `Zmb_Bsc_Vox_Solo` / `Zmb_Nrs_Vox_Solo` one per zombie; `Pc_Onos` one; `PC_Footsteps` 12 (`FS_Left`, `FS_Right` one each). Nearly every zombie voice (104 of `Zmb_Basic_Male_01.snk`'s sets) is limitation 5 on `Zmb_Bsc_Vox`; the attack's screams on `Zmb_Bsc_Vox_Solo`. `0x5C9260` fills `+0xD4` by clamping the set priority to 0..255 and starts `+0x128` at the first file's sample rate (48 kHz when none); `0x5D5390` rewrites it with pitch each update. `0x5C2940` admits a candidate that is playing, fading or still has active children. The engine matches the admit and steal order; it still uses the mixer's short stop ramp instead of `0x5C8500`'s urgent fade (deviations.md T40). An interrupted sound's fade length and aimed-walk double footsteps still need a retail listening check. The DLL has both speed-timed footsteps (`0x10075D60`) and animation signals (`0x10271420`); the `FS_Left` category's maximum of one prevents two same-frame starts without proving every audible overlap is gone.

## Not exact yet

- Door progression: the shapes' progressions (vt+8: `0x84CBC0` for the door quad, read whole; the others not) aren't mirrored. Read on 2026-11-10 and **not mirrored**: type 0 (`0x84C970`: the fraction along the nearest segment, `0x84C170`, clamped), type 5 (`0x852B40`: the fraction along p0p1 times a falloff by the distance from the line, `0x852D00`: 1 within depth 1 of it, 0 at depth 0, then an optional curve at `+0x34`), type 7 (`0x8562F0`: 0.5 inside the quad p0 p1 p2 p3, else the half-ellipses' values, `0x856EF0`, as 0.5 × it on the first face and 1 − 0.5 × it on the second; inside the quad a bilinear blend of the shape's four corner values `+0x50..+0x5C`, `0x853B50`) and types 2 and 6 (`0x84CBC0`, `0x8546C0`: the quad with its corner sectors); each writes its progression, an angle (`0x84E2C0`, for the shapes whose flag 1 is set) and two surround points into the layer state. The layer's update (`0x6DBDC0`, `0x6DDD50`, `0x6DD9A0`) also has what the engine hasn't: a state 3 (leaving a bind), a second bind (`+0x10`), up to four areas, and the surround speakers' volumes (`0x6DCB10` through slib::ai vt+`0x18`). The shipped binds: type 0 3 / 4 (layers 0 / 1), type 2 11 / 62, type 5 4 / 11, type 6 1 / 30, type 7 6 / 167, so type 7 and 2 are the ones that matter. The engine's version for every type: 0.5 inside the door quad, falling linearly to 0 / rising to 1 across the averaged transition depth on each side (the side branches match the exe's `(1 − s) · 0.5` and `s · 0.5 + 0.5`); the corner sectors and the depth's change along the face aren't modelled, and all bind types use the first four points. Its result then goes through the bind's open level (`0x84C080`), as the exe's; the inside tests (vt+4) are the exe's. Since the engine takes a bind only inside its shape, the jamb's side of a box no longer blends two rooms: on the Brick Lane market's street (`LargeStreetTOMedium` copies, type 6) a stretch of about 2 m by the doorway now plays `ExtStreetLarge` alone where it played half `Street`.
- The bind-versus-area rule compares the floor hit with the bind box's top; which heights the exe compares isn't confirmed.
- Chains and sequences: modes 2, 3, 5 and 6 are exact since 2026-11-10 (the play modes table above); mode 9 (cross-fade) and the chains' `0x100` stop are unmirrored and unused by the data.
- Pan: the shipped single-micro stereo path is mirrored. Multiple simultaneous micros and output layouts beyond stereo have not been implemented. The current engine supplies a source position per instance, not independently moving positions for each channel; `0x5E1A30` can read channel-local positions when its bit 0 is set. The 2D random spread uses the engine's sound RNG rather than the executable's shared `DAT_00DB9360` table and counter (`0x5F2980`), so its exact draw sequence is a deliberate deviation. A retail left/right/rear comparison remains useful.
- Reverb: the supplied room preset and send levels drive a stereo delay/comb model, not XAPOFX's exact DSP (deliberate deviation). Slot-0 sends and type-1 preset selection, weighting and same-type transitions are traced; aux slots other than 0, other effect types and different-type transitions are not routed.
- Obstruction: SLib's propagation cutoff (`0x5CF1F0`, set by `0x5CE550`) now uses MOTION rays and layer-7 paths. The local navigation implementation still omits the 18 shipped segment navlinks on that layer (T31); a path that needs one can fall back to the SPO's 6000 Hz no-path cutoff. The exe's async path submission is represented by a synchronous compute on the next state, so a busy path job can have a different update latency. The exe's 64-probe admission/pooling is not mirrored; each requesting set keeps its own probe. The probe also builds a perceived point at `+0x1C` (the path branches at `0x5CEB5B`/`0x5CECCA`) and adjusts `+0x10` through `0x5D0310`; `0x5CF960` reads those points for cross-probe routing. That geometry branch is not mirrored here. `0x5CF1F0` directly reads only the cutoff at `+0x1D0`; a check with several moving sources is still needed to establish whether the omitted branch changes later cutoff probes. The sound-field callback path remains dormant for shipped fields.
- Rounding: `linearToMb` and the log10 table are computed directly instead of from the exe's tables (differences of 1 mB).
- Zone inside test and activator: the camera stands in for the player; the zone test (virtual + 0x94) isn't traced.
- A multi-player's children are flattened into one instance (their first-child stop rule is now retained): a switch value without a child, or a set that can't play, gives no instance at all (`play` returns 0) where SLib makes an instance that ends on its next update; one instance's parameters are shared by all its sets (SLib copies them down, `0x5DAD30` / `0x5DB130`, which comes to the same).
- A snapshot's stop timer requests the stop at once rather than on SLib's next update.
- `PC_Fs_Male_Walk_Wood.set` (`8700702D`, the walk switches' Material 12 Wood_Fence) fails the resource header check (sections 0xEC / 0xEC / 0x54 for 0x208 bytes), so it doesn't play; how the exe reads it isn't checked.

## Not done

Engine-side, no gamecode needed:
- Aux slots 1–3 and echo (the Safe House loudspeaker's voices send to aux 1 at −588 mB, above). The census (`zd_sound --scan-aux`, 2026-11-10): of the 3,834 sets **3,140 send on slot 0 and 2,420 on slot 1**; of the 120 scene mixes 47 give slot 0 a type-1 preset (the reverb: routed) and **41 give slot 1 a preset of effect type 0** (`Ext_Street_Large_REV_ECH`, `Ext_Street_Small_REV_ECH`, `Ext_Wide_Parc_ECH`: the outdoor echoes; `PC_Sfx_Explo_Stun_Effect_SMX`), with 12 / 15 groups sending on slots 0 / 1; the project's `_Smx_Config.smx` has one type-3 preset on slot 0. Slots 2 and 3 and the effect types 2, 6, 7, 8 and 13 of the factory `0x5EBE20` are unused by the data. So the slot-1 effect (class `0x5EC5B0`, the preset loader `0x5F8500`: 39 words of fixed data in tag `0xEA56`) is the unrouted effect the data uses: the outdoor areas' echo and the stun's effect; its DSP isn't traced (the engine's mix plays them dry). Overriding snapshot groups, group inserts other than type 1, per-file mix levels. Positioned `mf_Near` / `mf_Far` is implemented above.
- Cone and user-insert targets other than volume and pitch.
- Localizer modes other than "at the object" (followers, per-channel positions); `SND_Play`'s owner following is the caller moving the instance.
- Random multi-players' no-repeat history (`0x5EB790`); switch multi-players following their variable (none shipped).

Needing gamecode or scripts:
- Kit trigger methods missing from the gamecode registry are listed in T283. Mode 2 now reads and runs its serialized `ai::Trigger`.
- Scene-mix group-state triggers (mode 7); object activation and deactivation modes 5 / 6 are mirrored through the kit modifier callback (`0x75EFC0`).
- Voice language-slot selection (English slot 0 is assumed). Scripted snapshots, pause/fade control and music already run through their respective callers ([Music](#music)).

## Open retail checks

- **The world's pause fade** (2026-11-10): the fade is applied as SLib applies it (the integer level of `Curve_WorldPauseFadeOut.crv` added to the instances' volume, `0x5D59A0`): −1.2 dB after 0.1 s, −10 dB at 0.4 s, −17 dB at 0.5 s, −50 dB at 0.6 s, silent at 0.65 s, held; the resume brings it back over `Curve_WorldPauseFadeIn.crv`. Pause in a loud place (a zombie growl, the Safe House's buzz, music) in the retail game and listen: if the retail fade is audibly longer or gentler the curve's time base would be wrong (SLib's `+0x182C` is the engine's frame time, `DAT_00D93A64`, here the update's dt); otherwise the fade is faithful and its shape is the data's.
- **The chains and sequences** (2026-11-10): (a) sprint until the stamina is gone and listen to the recovery breath: a loop take, then one stop take, then silence (2 files); (b) open and close a cage / a portcullis (the Circus cages): the loop ends with its stop sound; (c) the crows' wing flaps are eight files, none twice in a row; (d) the elevators' loops and the Safe House speaker's static start without a gap between their intro and loop files.
- **A shot in a door's bind** (2026-11-10): a gun fired in a doorway between two sound-field areas of classes with a pair (Gen, Street, Ext Wide, Indoor; WareHouse only with the Gen, Street or Ext Wide ones: `0x102A4A20`) plays the two `Wea_<gun>_Shoot_Bind_*` items cross-faded by the door's progression. The Safe House's doors (Indoor with WareHouse) have no pair: a shot there plays the ordinary item. Compare such a shot in a street door against the engine's (no door was found to test it live here).

- **Wall and door obstruction:** when the PC build is available, hold the listener and a repeatable positioned source at the same places in a room, compare an open doorway with a closed one and a solid wall at a matched distance, and record whether the change is level, high-frequency cutoff, or both. Keep the source and camera orientation fixed. The traced engine path now filters behind a wall and closed Safe House door; the retail recording remains useful to validate its timing and the path result, especially where a segment navlink is involved.
- **Pan matrix:** play a repeatable positioned mono sound at equal radius directly ahead, to each side and behind the listener. Compare both channel levels and any centre attenuation with the engine's output. This validates the mirrored single-micro stereo matrix from `0x5F2BB0` and `0x5F2EA0`; multiple-micro and independently moving channel positions remain separate gaps.


### M11 window scare: deactivation stop mode (2026-11-05)

`SEQ_Window($AFD)` starts the window zombie and disables
`CE9005C3 SND_Chill_ZmbFallWindow` on entering the courtyard volume.
This source plays `Amb_Sfx_FireChillFlat.set`, including the scream heard
before the scare. Its kit has play mode 2 and stop mode 6. EXE `0x75EFC0`
reads **player +0x20**, the stop mode, before stepping `0x6E0240` on a
deactivation signal. The host incorrectly inspected the play mode,
leaving this loop running after its owner stopped updating. The callback
now uses the stop mode, including its existing ten-step reset limit.

`spitalfields_window_audio` approaches from the reported coordinates.
The source is live through frame 140, the sequence disables it at 142,
and the next sample at 160 has no voice. The glass follows 0.5 seconds
later; the fear MusicPlayer requests music 66 after its authored one-second
delay. Existing `sound_trigger_nightmare_foley`, `ambience_area_boundaries`
and `weather_loading` outputs are identical to main `e12d954c`.

#### Nursery fan and thunder replay (2026-11-05)

[V data/runtime] `CINEGPE_Curtain.obj` (`BFD011AB`) starts `Amb_Sfx_FanOnBlinds_LP.set`
(`8B01135A`) on track 1 of `BFD0122B.tre`. The separate `SND_Fan` emitter has play mode 0;
starting it too would duplicate the cinematic sound. The existing EVE sound consumer
(`0x839CD0`) plays the fan loop. `BrkLnNur_A_Mission01.ins` (`0804A57C`) runs
`SCR_Thunder_Scripted.eru` / `Thunder_Aller`: the entry zone `0804A59E`, room zone
`AFD087AD` and vault zone `0804A599` dispatch `LD_Exec_PlaySnd` to `SND_Lightning`
(`8B0111C6`, bank `Sfx_Thunder_Inside.snk`). Its kit contains the interior distant and
crack sets. `nursery_environment` enters those zones and observes them at frames
0, 241 and 511 (the vault has the authored half-second delay), and checks the fan's
EVE start. These paths already play; no replacement fan or thunder trigger was added.
Retail listening remains the comparison for perceived volume and timing.
