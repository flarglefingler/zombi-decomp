# Sound

Status: the engine plays what ZOMBI plays on its own, without gamecode: each room's ambience bed from the sound fields (`.snf`), cross-faded through doors, and the emitters (`.skm`) that start by themselves on objects applied at load, with the original's 3D attenuation, bus levels and volume rules, heard from the camera. Every sound resource the levels use parses (sets, multi-players, banks, scene mixes, waves, kits, zones, fields). Not yet: reverb and the per-room mix snapshots, the pan insert's own tables, pitch and filter inserts, and everything gamecode starts (condition graphs, scripted activations, music, voice, actors). Code: `engine/src/snd` (after SLib), `obj/zone.*`, `platform/macos/audio.cpp`.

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
| 19, 21 | u32 | `u_Tag`, `u_TagSlotAndVersion` |
| 20 | slot, version, flags, i32 level, [u32], curve key, [u32] | aux send (reverb / echo) |
| 22 | u16 | `us_Flags` (masked 0x3F9C) |
| 24, 25, 26, 27 | u32 | `mu_CategoryId`, `m_xfadeDurationOverloading`, a curve (`+0x44`), `mu_MicroMask` |
| 28 | u32 id, i32 | `mai_MicroSend[id]` |

FileDesc (6 × 4 bytes): `f_BlankDuration, f_Chance, f_Delay, f_DeltaDelay, f_Volume, u_Flags`. `u_Flags` bit 1 is **loop** (every ambience bed and looping emitter has it; it gives the XAudio2 loop flag in `0x5CA2F0`); bits 0 and 2 put the key in two lists (`0x5D1F80`, `0x5EA430`), probably resident / streamed (UNVERIFIED). `f_Volume` is dB: `0x5C6EB0` adds `round(f_Volume × 100)` mB to the wave for every mode but the chains (2, 3). The start delay is `f_Delay ± f_DeltaDelay`, at least 0 (`0x5C9510`).

**The files aren't in the tag stream**: every reference the loader resolves whose role isn't 3 becomes the next file slot (`0x5E9560`), the role being its SLib type. 19,863 wave references point at keys that don't exist: cut content and 31 of the 32 language slots.

**Inheritance** (`0x5E9040`): a set naming a parent takes every field whose override bit isn't set from it (play mode, loop region, mode flags, volume and its random range, priority fields, bus, category, micro mask, cross-fade, curve, flags). Inserts: the parent's inserts of a type the child doesn't have are added. The file count and files are always the child's own.

**Play modes** (the file selection in the set-instance start, `0x5C7980`; the cursor `+0x34` and weights `+0x3C` live on the set, so they're shared by all its instances):

| mode | behaviour | engine |
|---|---|---|
| 0 | play slot `+0x34`, then advance with wrap-around | exact |
| 1 | play slot `+0x34`, then draw the next by `f_Chance` weights (`0x5CA5E0`); with mode flags 6 the current slot's weight is zeroed first (no repeat), weights refill from the chances when they run out, flag 2 restores the previous weight | exact (the first play is slot 0, as the cursor starts there) |
| 2, 3 | chains (`0x5E2250`, `0x5E2BC0`): gapless intro / loop region × count / outro, files preloaded | approximated as a sequence |
| 4 | every file plays at once if `rand × 100 <= f_Chance` | exact |
| 5, 6, 9 | sequences (`0x5E3C50`, `0x5E3FE0`, `0x5E47B0`) with delays and blanks; 9 cross-fades two children | approximated: files one after another, sorted (5) or random (6, 9), with the loop region, each file's delay, and the blank duration for empty slots |
| 7 | the slot of the audio language (`DAT_00DA7650`, 32 slots): voice | slot 0 (English assumed, UNVERIFIED) |

The instance volume is `mi_Volume + round((VolRandomMax + 1 − VolRandomMin) × rand + VolRandomMin)` (top of `0x5C7980`; rounding is half away from zero everywhere). SLib draws from a table of 2,048 random floats (`DAT_00DB9360`); the engine uses its own generator.

### Inserts

The factory is `0x5E1250`; each class's Load is at its vtable + 8. The engine applies types 3, 4, 6 and the user inserts' volume target; the others are parsed to stay in step.

| type | data | what |
|---|---|---|
| 1 | 3 × u32 | UNVERIFIED (values ≈ 2.0, 1.02, 0.97: pitch?) |
| 2 | 8, or 20 bytes from version 1 | UNVERIFIED |
| 3 / 4 | curve key, [f32 duration] | **fade in / out** (`In_FastExp.crv`, `Out_FastExp.crv`, 2 s) |
| 5 | version 0x1006: u32 flags, 2 × (8 + 4 floats), 2 × u32, 8 × u32 channel flags, 4 floats | **pan** (`0x5FB740`): per-channel positions, e.g. −1 / +1 for stereo beds |
| 6 | see below | **3D volume** (`0x5FBEE0`) |
| 7, 28 | u32 | UNVERIFIED |
| 8..23 | u32 flags, curve key, [2 × u32, 4 + 0x200 bytes, `mu_InsertFlag`, `mf_SmoothFactor`] | **user** ("RTPC", `0x5E6310`) |
| 24 | [u32 low cut] or {u32 0, 3 × u32}; curve; `mu_InsertFlag`, `m_occlusionFrequency`; [curve] | **filter** (`0x5FC690`) |
| 25 | u32, [2 × u32] | UNVERIFIED |
| 26 | 8 bytes, 2 × u32, 2 curve keys, `mt_Orientation`, mask | cone / orientation (`0x5FC770`) |
| 27, 29 | none, 2 × u32 | UNVERIFIED |

**Fades.** The curves give dB: `In_FastExp.crv` goes from −100 dB to 0 over x = 0..1 (a Bezier segment), and the fade adds `round(curve(t / duration) × 100)` mB. Curves are `k3d::Curve` (`.crv`, loader `0xB61080`, evaluated by `0xB61450`); segment type 5 is a cubic Hermite with the sample's two tangents (`0xB618F0`).

**User inserts** (`0x5CC160`, applied by `0x5CB710`). Flags byte 0 is the source: 1 time since the instance started (accumulated per update), 2 the length of the instance's vector at `+0x78` (probably its velocity: the position is at `+0x3C`; the player's crouch breath maps it through `Ono_CrouchBreath_VolSpeed.crv`), 0x33 the distance to the listener, 3..18 instance parameter 0..15 (`SND_InstanceParamSet`), 0x13..0x32 global game parameter 0..31 (the table at `0xD9C794`, set by gamecode through `slib::ai` + 0x88). The value is clamped to the curve's x range, or wrapped with byte 2 bit 0x10. Byte 1 is the target: 1 volume (`+= round(y × 100)` mB), 2 pitch factor, 3 / 4 child filters, 5 / 6 sends, 9.. filter frequencies; 0 does nothing. Examples: the Safe House hall bed's user8 is time → `Ambiances_Variables_VolTime.crv` (x 0..50 s, y −8..−0.5 dB, wrapping), a slow swell; the Safe House buzz's is global parameter 1 → `…_VolZmbDist.crv` with target 0, so it has no effect. The engine applies the volume target; nothing sets game parameters, so they stay 0 like the exe's table without gamecode.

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

`.smp` (loader `0x5EB350`): `u32 version, u32 fileCount`, [v ≥ 1] `u16 flags`, [v ≥ 2] `u32 mode`; mode 1 (random): `u16 chance[fileCount]`, [v ≥ 3] `u8 history`; mode 2 (switch): `u16 variable`, [v ≥ 6] `u32 default`, `u8 value[fileCount]`. Children are the references with flags 1 (role = SLib type). Mode 0 plays every child together (e.g. `Amb_Sfx_Neon_Buzz_Room_01.smp` = the buzz loop + its switch-on clicks; JD4's `PlayMultiMode`, UNVERIFIED); mode 2 switches on a sound variable named in `Variables_SWITCH.sva` ("Material", "Weapon_Reverb_Switch"...). Nothing sets variables yet, so the engine plays the child of the default value. Scene-mix and micro children are states, not sounds, and don't play.

`.snk` (loader `0xC31DE0`): 0x80-byte name slots (stripped in the shipped build); the items are the references in order (flags 1, role = SLib type, 0 for an empty item). Actors, the SNF ambience and scripts address sounds as (bank, index).

### Scene mixes (`.smx`) and buses

Loader `0x5EA460`: `u16 group count, u16 version`, then u32 tags until −1. Tag 8 (0 in older files) defines a group: `u32 index`, then (`0x5F7000`) `u32 version, u32 mu_GroupId, u32 mu_OutputId, i32 mi_GroupLevel, u32 mi_InsertCount`, the inserts, 4 × {u32 has; aux send}, [version ≠ 0] u32. Tag 10 is the name table (`u_GroupNb`, `u_Size`, names indexed by group id). Tags 3 (aux effect presets by type, factory `0x5EBE20`), 4/5/7 (fade curves with `mf_InTime` / `mf_OutTime`), 13 (`mf_Near`, `mf_Far`), 17 (`mu_MixFileCount`) and others carry the per-room snapshots' contents.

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

### Project config (`default.cfg`)

Text, `key = value` (read by `0x5D0C70`). Used: `SND_SceneMix` (0x87006F28), `SND_EmulationThreshold` (−6500 mB: quieter voices are virtualised), `SND_MaxStream[PC]` (10). Others: `SND_MicroConfig` (`_Mic_Config.mic`), `SND_SoundVariablesFile`, `SND_Category` (`Categories.sca`, polyphony), `SND_PropagationConfigFile`, `SND_PolyphonyThreshold[PC]` 90, `SND_OcclusionInitFreq` 402, `SND_FilterResonanceFactor` 100, the pause fade curves, and `SND_XtraReroute[Out-6][PC]`, which reroutes the Wii U gamepad output to main channels 3 / 4.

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
u8   has a play condition graph
f32  play delay (+0x10)
u16  mu_PlayLimit, u16 mu_StopLimit
u32  mu_StopMode      same encoding (mode 1: mu_StopActivationZde + activator)
u8   has a stop condition graph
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

**Runtime** (`0x69DE00` each frame; the engine does all of it without gamecode):
1. `0x6DF5F0`: a ray from the listener, in the field object's local space, down by the ray depth (`+0xA4`, 500 m in the shipped data) against the area mesh (`0x6DD790`) gives the area per layer. Then the layer's binds are tested in `m_sortedBindIndex` order (`0x6DDF80`: z ≥ the box's min z and x, y strictly inside the box, then the shape's own test); a bind in whose box the listener stands wins over the area when the ray's hit is below the bind's top or there's no hit.
2. `0x6DE8F0` / `0x6DBDC0` per layer: state 1 (one area) starts the area's bank item (`0x6DF3A0`: the SLib play with flags 0x20, 2D) and stops the previous one (`0x6DF4A0`); state 2 (in a bind) gets up to 4 areas from the shape's side points (virtual + 0xC, `0x853210`: beyond each face, at the end of its transition depth), each found with the same ray (`0x6DD9A0`), keeps their instances playing, and sets their volumes from the shape's progression through the door (virtual + 8, `0x84CBC0`) through `0x6DD4F0`: side 0 gets `linearToMb(1 − w)`, side 1 `linearToMb(w)` (or `round(curve(x) × 100)` with a side curve). State 0 (outside every area) stops everything when `m_snfFlags` bit 1 is set (it is in the data seen).
3. Layer 1 does the same with the mix bank: the room's scene mix (levels and reverb preset). `rabbids::SoundAreaForManager` (gamecode on the same object) only queries the field through `snf::Interface`.

The ambience beds have no 3D insert: stereo loops on bus 3 (AMB_Loop) or 31, many with a slow volume swell (a time-driven user insert).

## Volumes

SLib adds everything in integer millibels (mB = 100 × dB = 2000 × log10(gain)), clamped to [−10000, +600], and converts only at the voice. The engine does the same (`snd/volume.h`). A voice's level is:

```
set volume + random (0x5C7980) + file volume (f_Volume x 100) + extra volume (door weights)
+ fade in / out + user-insert volume + 3D attenuation + bus chain (group -> ... -> MASTER)
```

Voices below `SND_EmulationThreshold` (−6500 mB) are virtualised: they keep playing, silently.

## The engine's implementation

- **`snd::System`** (`snd/system.*`): resource caches (sets resolved with their parents), instances (a set, multi-player or wave), the play modes, fades, user inserts, 3D and bus levels, all per frame on the game thread.
- **`snd::Mixer`** (`snd/mixer.*`): voices resampled to 48 kHz (SLib's mastering rate) with a 16-tap Blackman-windowed sinc, 128 phases with linear interpolation between them (for a 32 kHz source: 83 dB SNR at 1 kHz, 71 dB at 10 kHz; −0.1 dB at 12 kHz, −0.4 dB at 13 kHz, −2.4 dB at 15 kHz); stereo out with a gain per side, ramped per block; a 6 ms ramp when a voice is cut. Source channel c goes to side c % 2.
- **Panning** is a stand-in for the pan insert: from the source's direction in the listener's frame, `p = dot(dir, right)`, equal power with the centre at (1, 1) for mono sources; a stereo emitter keeps its image and only its far side is attenuated. 2D sounds (the beds) play as they are.
- **Streaming** (`snd/stream.*`, the original's "SLib Streaming Thread" `0x5D3900`): waves in the `SndStream_` archives, and any over 4 MB, are read 32 KB at a time through `big::Archive`'s ranged read into a 2-second ring per voice, at most 10 at once (`SND_MaxStream[PC]`); a voice starts once its ring is half full. Other waves load whole on the same thread and stay cached.
- **Output**: `platform::AudioOutput` (`platform/macos/audio.cpp`), the default output unit (AUHAL) with a render callback, stereo float32 at 48 kHz; CoreAudio converts to the device's rate. The mixer's mutex is shared by the audio callback and the game thread's short updates.
- **`snd::SoundWorld`** (`snd/world.*`): the scene's kits, zones and fields (collected by `k3d::buildScene` into `Scene::soundObjects`), updated each frame with the camera as the listener. Kits run the player above on applied objects; the camera stands in for the zone activator (player or micro).

What plays in the viewer:
- **Safe House** (`--map "/SafeHouse_Room/MAP_Topo/"`): the four room beds with door cross-fades (12 layer-0 doors), the room buzz (`Amb_Sfx_SafeHouse_Room_Buzz.set`: box falloff 4/9/15, 7/10/12, 5/10/20 m on bus 31) and the advertising poster's loop (spherical 0.2/4.6/6 m, −16.6 dB).
- **Brick Lane supermarket** (`--wog M02_SupermarketEXTtoSupermarketSAS1`): three fields (street, supermarket interior, subway airlock; 14 areas), no emitter that starts on its own, and 6 zone-triggered emitters on applied objects (a distant scream, two far screamers, a whisper, sparrows, a far bell) that play when the camera enters their zones.

`zd_sound <Data> <world keys> | --wog <state>` checks all of this without a device: `--list` prints the bus tree, every emitter (whether it starts on its own) and every field with its areas, bank items and door sides; `--render out.wav --seconds N --camera x,y,z[,yaw] | --path x,y,z;...` renders what a listener hears. Write renders outside the repo: they're game audio.

## Not exact yet

- Door progression: the type-2 shape's function (`0x84CBC0`) is only partly read. The engine's version: 0.5 inside the door quad, falling linearly to 0 / rising to 1 across the transition depth on each side (the side branches match the exe's `d / depth × 0.5 + 0.5`); the corner cones (tag 5 angles) aren't modelled, and all bind types use the first four points.
- The bind-versus-area rule compares the floor hit with the bind box's top; which heights the exe compares isn't confirmed.
- Chains and sequences (modes 2, 3, 5, 6, 9) are approximated (a voice starts on the frame after the previous ends).
- Pan: equal-power stand-in (above); the pan insert's per-channel tables and spread aren't decoded.
- Rounding: `linearToMb` and the log10 table are computed directly instead of from the exe's tables (differences of 1 mB).
- Zone inside test and activator: the camera stands in for the player; the zone test (virtual + 0x94) isn't traced.

## Not done

Engine-side, no gamecode needed:
- Reverb and echo: the per-room scene mixes (layer 1) with their aux presets (XAPOFX reverb; JD4's `SLib_aux_reverb_xaudio2`) and the sets' aux sends (tag 20); scene-mix level overrides, snapshots' fade times.
- Pitch, filter (low / high pass with occlusion), cone and the remaining user-insert targets; propagation / occlusion through the fields' binds (`Default_Propagation.spo`).
- Categories (`Categories.sca`, polyphony limits), priorities, `mu_PlayingMaxCount`; several micros.
- Localizer modes other than "at the object" (followers, per-channel positions).

Needing gamecode or scripts:
- Kit condition graphs (mode 2, `KUHC` reflection classes in the gamecode DLL; hashes unresolved): most exterior animals, wind, pipes, climbing foley. 495 of the game's 1,985 kits use one (1,259 are mode 0, the rest start by zone or by themselves), including every pipe, steam, drip and stream emitter in the Buckingham sewers (`zd_sound --list` shows them as `condition ... (graph)`). The graphs share one serialized layout (`KUHC`, then the same run of class hashes: `0x334E832A`, `0xB0A2E30B`, `0xA409848E`, `0xA58D5A70`, `0x7C81BA8B`, …), so many may be one template with different parameters.
- Object activations (`OBJ_ControlApplySet`, modes 5 / 6 on objects applied later: generators, neons), scene-mix group states (mode 7).
- Bank-driven sounds: actors, weapons, impacts, footsteps (`SND_Play(bank, index)`, switch variables such as "Material").
- Music (`rabbids::MusicPlayer`, multichannel stems with per-layer volume parameters), voice (language slots), global game parameters (zombie distance...), scripted snapshots (pause, fades, dialog ducking).
