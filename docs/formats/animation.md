# Animation: action kits, actions, track lists and Edge animations

How ZOMBI plays skeletal animation, from the files to the bone matrices the gamecode reads, and what the first-person puppet asks for. The engine plays the first-person and third-person puppets, zombies and their action trees; remaining gaps are [deviations.md](../deviations.md) T15 and section 8. This is the spec for the decoder and the player. The reader is [tools/zombi/animation.py](../../tools/zombi/animation.py), with [action.py](../../tools/zombi/action.py) (kits, actions, trees) and [skeleton.py](../../tools/zombi/skeleton.py) (`.skn`).

**Conventions.** [V] = read in code or data (address or sample given), [I] = inferred. Addresses `0x10xxxxxx` are in the gamecode (`Rabbids.win32.f.dll`), the others in `ZOMBI.exe`. "rel" offsets are self-relative (value + the field's own offset; 0 = none). Names in parentheses marked JD4 come from the Just Dance 4 ELF and are for structure only; `ACT_*`, `SKL_*` names are the game's own (the AI function table), and so are "edgeAnim" (the exe's `"edgeAnim: unexpected animation tag"`) and `anim::Player` (its `"[anim::Player]ERR000x"` strings).

## 0. The chain, and what parses

```
object ─► .aci (component 15) ─► .ack (kit: action number → .act) ─► .act (items: a .trl, or a blend tree of .trl)
                                                                          └─► .trl (track list: signals + an Edge animation 'EA05')
object ─► .skl (component 6) ─► .skn (bones + an Edge skeleton 'ES03')
```

- The first-person puppet ([player.md](../player.md), Objects): its action kit component is `Puppet_HM_First($38D)_1.aci` (`38D02004`, copied in from `Player_Fixed_Part_First.obj`) → `HumanFPSActionKit.ack` (`A8D000D5`, 228 actions) → e.g. `Weapon_Move.act` (`A8D001F7`) → `FPS_MOV_W00_N_vr01.PC.trl` (`AE013F98`) and friends. Its skeleton is `Puppet_HM_First_0.skl` → `H_M_reg_Skelet.skn` (`05D190B2`, 101 bones). All in `_kit_PC_character` (`Wor_F6000AA9`) [V].
- The readers consume every file of these types to its last byte: 1,695 `.act` (all version 60), 1,542 of 1,543 `.trl` (all version 34; the one left, `DRAG_BrKLnNur_A_M01_Dragon_RTC_CINE.PC.trl`, is version 32 and has tracks, which aren't read), 361 `.aci`, 93 `.ack`, 54 `.skn` [V].
- Keys inside the data are also in the reference table as `{key, 0x10000001, role = byte offset}` (world.md, Reference table), except the `.ack`, whose roles are action numbers (1.2).

## 1. Formats

### 1.1 `.aci`: the action kit component (tag `ACI`, version 1) [V]

Loader `0x806590` (registered by `0x806540`); the component object is `0x1170` bytes, constructor `0x75B270`, vtable `0xCA4758`, class 15 (`+0x10`); its apply (vt+`0x38`) is `0x805DE0`.

| Field | Where it goes |
|---|---|
| 18-byte modifier header (world.md; `0x6ECBB0`) | flags `0x25` in the player's (the loader ORs `0xA`) |
| u32 kit key (the `.ack`) | `+0x2C`, loaded by `0x806BA0` |
| u32 a second key (version ≥ 1), loaded by `0x8080F0` | `+0x30`; 0 in the player's |
| u32 `po_New->mu32_DefaultSkl` | `+0x34` |

The component's tree is at `+0xFF0` (an `ACT_Tree`, constructor `0x6E6E80`), its "current action" node pointer at `+0x10B4` (`ACT_CurSet` acts on it), the skeleton instance it drives at `+0xFEC`.

### 1.2 `.ack`: the kit (tag `ACK`, version 5) [V]

Loader `0x806BA0`: `u32 numActions` (version ≥ 4), a 4-byte reference (version ≥ 2, 0 in every kit read), `u32 numSeps` and that many `0x104`-byte editor separators (version ≥ 3). The kit holds 0x200 action pointers; the reference table fills them: entry `{key, 0x10000001, role}` loads the `.act` `key` (`0x807460`) into slot `role`. The role is the **action number** the natives take (`ACT_CurSet`, `ACT_NodeActionSet`, `ACT_ActionExists`). `python -m tools.zombi.animation <Data> A8D000D5` lists them.

Kits are merged at run time (`ACT_KitMerge`, 5.1): a weapon's kit (`HumanFPSActionKit_Melee.ack` `5AD048E5`, `..._WP01_Pistol.ack`, …; all in `Wor_F6000AAC`) takes the place of actions 20–100 ("Weapon_*"), **empty slots included** ([../gameplay/melee.md](../gameplay/melee.md) 2.3: `ACT_KitMerge`, ABI 95, exe `0x7FBC10` → `0x8062D0`) [V]. In the engine: `act::Modifier::merge` (the source kits kept alive by the destination), and `ACT_ActionDurationGet` (ABI 1956: an item's repeats × its track list's span / its speed, every item's sum for −1).

### 1.3 `.act`: actions (tag `ACT`, version 60) [V]

Loader `0x807260` (the file opened by `0x807460`, object `0x98` bytes). In memory `ACT_tt_Action` (JD4) is `+2` loop item, `+3` a byte, `+4` item count, `+8` the items (`0x18` bytes each).

| Field | Notes |
|---|---|
| u8 loop item (`+2`) | the item played again after the last one ends; `0xFF`: the action ends (`0x77AC20`) |
| u8 item count (`+4`) | 1 in 1,584 actions, up to 6 |
| u8 (`+3`) | |
| u32 `m_editorFlags` | |
| items | below |

Item (`0x836A80`):

| Field | In memory | Notes |
|---|---|---|
| u32 `m_ref.m_key` | `+0` | a `.trl`, or 0 when the item has a tree |
| u16 `u16_NumTransitions` + transitions | `+8`, count `+0xC` | 6 bytes each (`0x857BC0`): u16 `u16_DestAction` (`0xFFFF` any, `0xFFFE` fallback), u16 `u16_TransAction` (`0xFFFF` none), u8 blend frames, u8 flags |
| u16 `u16_CustomFlags` | `+0xE` | `ACT_ActionCustomBitGet` [I: of item 0]; bit `0x80` marks a random variation (5.2) |
| u8 | `+0x10` | 0 (937), `0xFF` (864), 1 (6) [meaning I: unknown] |
| u8 repeats | `+0x11` | how many times the item plays before it ends (`0x77CE10`); 1 almost everywhere |
| u8 item blend frames | `+0x12` | crossfade into the next item (`0x77AC20`) |
| u8 | `+0x13` | |
| f32 `f32_FreqMul` | `+0x14` | play-speed factor (`0x77CE10`) |
| u8 has tree, then the tree | `+4` | `0x6E8490`, below |

**Tree** (`0x6E8490`): `u32 numNodes2go` (1), then while nodes remain, depth first: `u32 nodeType` (2..10), `u32 nodeHandle`, `u32 parentHandle` (−1 for the root), the node's own data (its vt+`0x44`), `u32 numChilds` (added to the count). Then `u32 numIds` + `numIds × {u32 nodeId, u32 nodeHandle}` (`ACT_NodeByIdGet`), and `u32 num_vars` + per variable `u32 key`, `u32 type` (0 i32, 1 f32, 2 vec3), the value (`0x77A010`).

Node types (factory `0x6E8C10`; vtables in brackets):

| Type | Node (name) | Size | File data (vt+`0x44`) |
|---|---|---|---|
| 2 | action (`ACT_NodeAction*`) [`0xCA6F78`] | `0xC0` | none |
| 3 | action item (`ACT_ItemCur*`) [`0xCA7150`] | `0x160` | none |
| 4 | anim (`ACT_NodeAnimSet`) [`0xCA7348`] | `0x130` | u32 `.trl` key (`0x782400`, into `+0xA0`) |
| 5 | mix (`ACT_NodeMix*`) [`0xCA71A8`] | `0xF0` | `0x77FAC0`: u32 `num_weights` + f32 each (`+0xA4`), u32 `m_leadHandle` (`+0xB8`), u32 `m_MixFlags` (`+0xC4`), i8 mode (`+0xB0`), u32 `num_vars` + `{u32 slot, u32 key_id}` each: weight `slot` follows tree variable `key_id` |
| 6 | blend (a transition; JD4 `ACT_Node_Blend`) [`0xCA72A0`] | `0xB0` | none; made at run time (3.4) |
| 7 | [`0xCA73F8`] | `0xA0` | none |
| 8 | speed mix (`ACT_NodeSpeedMixSpeedSet`) [`0xCA7450`] | `0xC0` | `0x784160`: f32 `m_mixSpeed`, u32 `has_ctrl_var`, [u32 var key] |
| 9 | [`0xCA7520`] | `0xB0` | none |
| 10 | [`0xCA7578`] | `0xE0` | none |

(Versions `0x3A`–`0x3B` add a byte to every node, `0x77A5B0`.) **The shipped trees use only anim and mix nodes** — 320 anims, 212 mixes, every mix in mode 0 with flags 0 and no lead [V: all 1,695 actions]. The other types are built by gamecode at run time (`ACT_NodeAdd`): the only builder of the layer and speed-mix nodes, `0x102F5540`, belongs to `test::HerrBean` (registration `0x102F5BC0`), a test class no shipped `.ai` uses; the zombies have one action node and no trees, like the player ([../gameplay/zombies.md](../gameplay/zombies.md) 7) [V]. Types 7, 9 and 10 are the layer / add / linear-mix family (`ACT_NodeLayer*`; JD4's `Add`, `Matrix`, `LinearMix`) [I: which is which isn't traced].

Examples (the player's kit):

| # | Action | Item |
|---|---|---|
| 38 | `Weapon_Move.act` | loop item 0; transition (any, none, 12 frames, 0); tree: mix [var 2, var 3] of (mix [var 0, var 1] of (`FPS_MOV_W00_N_vr01` 1.600 s, `FPS_MOV_W00_N_vr02` 1.067 s), `FPS_MOV_W00_N_Breathless` 1.067 s) |
| 39 | `Weapon_Wait_WithBreathless.act` | loop item 0; (any, none, 12, 0); mix [var 0, var 1] of (`FPS_WAIT_W00`, `FPS_WAIT_W00`) — the same 4 s animation twice |
| 44 / 53 | `Weapon_Rush_Begin` / `_Cycle` | loop item 0; mix [0, 1] of `FPS_MOV_W00_Rush` twice |
| 210 / 211 | `Crouch_Wait` / `Crouch_Move` | `FPS_WAIT_W00` / mix [0, 1] of (`FPS_WAIT_W00`, `FPS_MOV_CRH_W00_N` 2 s) |
| 30 | `Weapon_TakeOut` | `FPS_MOV_W00_N_vr01` directly; (any, none, 5, 0) |

The melee kit's 38 is `Weapon_Baseball_Move.act` (`AE00D80A`): the same tree over `FPS_MOV_M01_N_vr01/vr02/Breathless`; its 39 mixes `FPS_WAIT_M01_Breathless` and `FPS_WAIT_M01`; its 44 and 53 are both `Weapon_Pickaxe_Rush_Cycle` (mix of `FPS_MOV_M01_Rush_Breathless`, `FPS_MOV_M01_Rush`).

### 1.4 `.trl`: the track list (tag `TRL_`, version 34) [V]

Loader `0x837100`. Versions below `0x21` start with `u32 numTracks` and carry event tracks (world.md, Event tracks); none of the animations does.

| Field | In memory | Notes |
|---|---|---|
| u32 `m_Flags` | `trl+4` | bit `0x2`: a signal block follows. Seen: `0x8`, `0xA` |
| f32 `m_FrameDelay` | `trl+8` | 1/30 |
| [signals] | `trl+0x1C` | `0x797730`, below |
| u32 `edgeAnimSize` + the Edge animation | `trl+0x14` (16-aligned copy), size `trl+0x18` | 1.5 |
| u32 `isEdgeAnimOrig` | | 0 |
| f32 `m_speed` (version ≥ `0x20`) | `trl+0x10` | the root's average speed: `FPS_CLMB_W00_Over` 1.2827 = 1.71 m / 1.333 s. Older files computed it from the first track's ends |

`trl+0xC` is the duration, read from the animation's `+4`.

Signals (`0x797730`): `u16 dummy_default` (`0xC0DE` → then `u32 version`), `u32 size`, then per list (`0x7977E0`) `u32 m_id` (the list id the natives take: 2000 sounds, 4001, 6000, 6002, …), `u32 len`, and `len` signals (`0x835A80`): `f32 m_time`, `f32 m_length`, `u32 m_flags`, `u32 type`, then type 0 `u32 m_id` (`0x84BD70`) or type 1, a sound, `u32 m_mdfRank`, `u32 m_soundBank` (resource version > `0x21`), `u32 m_soundId`, `u32 m_channel` (`0x84BDE0`). `FPS_MOV_W00_N_vr01` has two in list 2000: `PC_Gen_Sfx` items 70 and 71 (`PC_Fol_Walk_L` / `_R`) at 0.733 and 1.467 s; vr02 has them at 0.467 and 0.933 s.

### 1.5 The Edge animation (`'EA05'`) [V unless marked]

The exe carries Sony's Edge Animation runtime (the PC build of its SPU job), and every animation is an Edge animation. The format below is read from the exe's code (evaluate `0xAA3E90` and what it calls, the command processor `0xC34750`) and checked on the data; field meanings not read by the code are marked.

| Offset | Field |
|---|---|
| `+0x00` | u32 tag `0x45413035` ("50AE" in the file); checked at `0xC348CA` |
| `+0x04` | f32 duration (s) |
| `+0x08` | f32 sample frequency: 29.999994 in every file |
| `+0x0C` | u16 header size = frame set 0's offset (the leaf copies it, `0x781D20`) |
| `+0x0E` | u16 joint count of the hash table (+`0x60`) [I: the count; the code indexes the table by channel] |
| `+0x10` | u16 frame count (duration × 30 + 1) [I: not read] |
| `+0x12` | u16 frame set entries, including the last, which only ends the one before |
| `+0x14` | u16 (8192) [I: evaluation buffer size] |
| `+0x16`…`+0x24` | u16 channel counts: constant rotation, translation, scale, user; animated rotation, translation, scale, user |
| `+0x26` | u8 flags: bit 0/1/2/3 = rotation/translation/scale/user channels are bit-packed (`0xAB07F0`, `0xAABC80`…); **0 in every file** |
| `+0x28` | u32 size of per-joint weight bytes, copied from `+0x2C` (a pointer) or the base + `+0x34` into the pose (`0xC34750`); 2 files |
| `+0x38` | rel → frame set offsets: 8 bytes each, `+4` = the set's offset from the animation's start |
| `+0x3C` | rel → frame set table: `{u16 first frame, u16 n}`, n = the set's intermediate frames |
| `+0x40` | rel → constant rotations (6 bytes each) |
| `+0x44`, `+0x48` | rel → constant translations, scales (3 × f32 each, little-endian) |
| `+0x4C` | rel → constant user values |
| `+0x50` | rel → packing specs (for the packed variants) |
| `+0x60` | rel → the animation's joint name hashes (u32 each) |
| `+0x70` | the channel lists: u16 indices into the hash table, one list per count above in that order; the constant-rotation list padded to a multiple of 8 entries, the others to 4 |

**A frame set** (`0xAA3E90`; `n` from the table): eight u16 block sizes `s0…s7`, then
1. the set's first frame: `s0` bytes of rotations (6 per animated rotation channel), `s1` of translations (12 per channel), `s2` scales, `s3` user;
2. the key bits: (animated R + T + S + user channels) × n bits, rounded up to bytes; channel c's n bits start at bit c·n (rotation channels first, then translation…), read big-endian, most significant bit first; bit p set = the set's frame p + 1 has a key;
3. the keys: `s4` bytes of rotations, `s5` translations, `s6` scales, then (4-aligned) `s7` user — each channel's keys in frame order, the channels one after another;
4. 16-aligned, the next entry's eight sizes and first frame, which is this set's last frame (n + 1). The frame set offsets point at it.

So a set covers frames first … first + n + 1; the first and last are always stored, intermediate frames only where a key bit is set. The player's walk and wait have one set (`FPS_WAIT_W00`: 121 frames, sets (0, 119), (120, 0)).

**Rotations** are 48-bit "smallest three" quaternions (`0xAAB620`; the key decoder in `0xAA9B70` is the same): three big-endian u16 words w0 w1 w2,

```
a = w0                          · 4.315969e-05 − 0.70710677      (√2/32767, 1/√2)
b = (w1 >> 1)                   · 4.315969e-05 − 0.70710677
c = ((w1 & 1) << 16 | w2) >> 2  · 4.315969e-05 − 0.70710677
largest = sqrt(1 − a² − b² − c²)   (sqrtps)
quaternion (x, y, z, w) = (a, b, c) with `largest` inserted at index w2 & 3
```

w0's top bit is always 0. The header and the float blocks are little-endian; only these words are big-endian (the PS3 layout), byte-swapped as they're read. Check: the face bones the animators left alone decode within 1° of the skeleton's bind pose, and every decoded quaternion has length 1 [V].

### 1.6 The Edge skeleton (`'ES03'`, in the `.skn`) [V]

The `.skn` (tag `SKN_` version 21, loader `0x635D20`) is: `u32 numBones`; per bone `bonePose` (16 f32, rows X, Y, Z, T: the bind transform relative to the father), `u32 father` (−1 root), `u16 bone.m_flags`, `u32 bone.m_symmetric`, `u32 bone.m_channel` (the name hash), `u16 bone.m_oldChannel`, `u32 nameLen` + the name (u32 size + bytes); `u32 b_HasMorph` (`0x636950`); `u32 numBps` + body parts; `u32 skeletonLenPC` + the Edge skeleton (kept at `skn+0x74`); `u32 skeletonLenPS3` + the PS3 one. [skeleton.py](../../tools/zombi/skeleton.py) reads it.

The Edge skeleton: `+0x00` tag `0x45533033`, `+0x04` size, `+0x10` u16 joint count, `+0x12` u16 user channel count, `+0x18` rel → the bind pose (per joint 48 bytes: quaternion x y z w, translation x y z 1, scale x y z 1), `+0x20` rel → the joint name hashes (= `m_channel`, in bone order), `+0x40` `(u16 joint, u16 parent)` pairs in an order of the runtime's own, with repeats — not a table indexed by joint. The bind pose equals the bones' `bonePose` (for example Spine: quaternion (0, 0, −0.0669, 0.9978) = its matrix's first row (0.991, −0.134, 0)). The player's skeleton: 101 joints; `CamProp1` (26) is a child of Head, bind (object space) (0.002, 0.054, 1.660).

## 2. Evaluation (the Edge job)

### 2.1 Sampling one animation at a time t [V]

The command processor `0xC34750` runs each leaf in three stages (the PC keeps the SPU job's DMA pipeline shape):

1. `frame = max(0, t × frequency)` (f32), `whole = (u16) truncate(frame)`; the frame set is found by binary search over the table's first frames (`lo = 0, hi = entries − 1; while lo + 1 < hi: mid = (lo + hi) >> 1; if whole < first[mid]: hi = mid else lo = mid`), so the last entry is never chosen.
2. The leaf's channel lists are mapped to the skeleton by hash (`0xC376C0` → `0xC37620`): for each channel, the skeleton joint whose hash equals the animation's hash for that channel's index; not found → the index `numJoints` (a spare slot past the last joint). The search resumes from the last match and restarts at 0 after a miss.
3. The pose buffer is filled with the skeleton's bind pose (`0xC34460`, 3 quadwords per joint) and the user channels with 0; then `0xAA3E90` writes the channels:
   - constant rotations, translations (w = 1) and scales (w = 1) straight in (`0xAAB620`, `0xAA9A80`);
   - animated channels at `f = frame − first` (x87, truncating control word): `idx = trunc(f)`, `frac = f − idx`; if `idx > n` then `idx = n`, `frac = 1`. For each channel, with its n key bits K:
     ```
     before = popcount(K[0 .. idx−1]),  total = popcount(K)
     f0 = 1 + the last set bit below idx, or 0 when there's none      (the key frame at or before idx)
     f1 = 1 + the first set bit at or above idx, or n + 1 when none   (the next key frame)
     k0 = before == 0     ? the first-frame block[channel] : keys[run + before − 1]
     k1 = before == total ? the last-frame block[channel]  : keys[run + before]
     u  = (idx − f0 + frac) / (f1 − f0)
     rotation = slerp(k0, k1, u); translation / scale = k0 + (k1 − k0)·u
     ```
     `run` is the number of keys of the channels before this one (`0xAA9B70` rotations, `0xAA8700` translations and scales: the same routine; `0xAA50A0` user). The bit search pads K past n with ones, which is what makes "none" land on n + 1.

So the animations are key-reduced samples at 30 Hz, interpolated linearly between the kept keys (slerp for rotations), not splines.

**Edge's slerp** (`0xAA9B70` for keys; the pose blend `0xC35410` uses the same), in f32:

```
d = q0·q1;  s = 1;  if d < 0: s = −1, d = −d
if d > 0.999:  w0 = 1 − u,  w1 = u
else:
    θ = (1.5707963 − (0.2145988 − (0.08897899 − 0.050174303·d²)·d)·d) · (r − r·d),   r = rsqrtps(1 − d)
    sin(x) ≈ ((((x²·2.7526e-06 − 0.000198409)·x² + 0.008333332)·x² − 0.16666667)·x² + 1)·x
    k = rcpps(sin θ) refined once (k = (1 − k·sin θ)·k + k)
    w0 = sin((1 − u)·θ)·k,   w1 = sin(u·θ)·k
q = q1·w1 + q0·(w0·s)          (not normalised here)
```

The acos polynomial is the first four terms of Abramowitz–Stegun 4.4.46 with the last term in d⁴ instead of d³ [V `0xAAB303`–`0xAAB343`; I whether intended]; reproduce it as is. `rsqrtps` and `rcpps` are approximations whose last bits differ between CPUs, so the exe's results can't be matched bit for bit anywhere (deviation to log when implemented: use `1/sqrt` and `1/x`).

### 2.2 Blending [V]

A tree's blend is given to the job as two lists (the tree's `+0x6C` branches and `+0x78` leaves, 16 bytes each):

- leaf (`0x781D20`): `+0` the Edge animation, `+4` u16 its header size, `+6` u16 flags (0 from the ACT; `0x6`: a stored pose is copied instead of an animation evaluated; `0x1`: a command 4 follows), `+8` f32 the time in seconds;
- branch: `+0` u16 operation, `+2` / `+4` u16 children (`0x8000 | leaf` or `0x4000 | branch`), `+6` flags, `+8` f32 α.

`0xC34E40` turns the tree into a post-order command list (2 evaluate a leaf, 5 copy a pose, 3 blend the two poses on the stack, 4 run `0xC373C0` on the top pose [I: purpose]) and `0xC34750` runs it on a pose stack. Operation 0 (the only one the ACT builds) is `0xC35410`: per joint, `rotation = slerp(left, right, α)` (2.1's slerp, left taking the sign), `translation` and `scale` lerped. When either pose carries per-joint weight bytes (0–255), α is rescaled per joint and a joint with weight 0 on one side takes the other's value (the exact rules, the weight a blend leaves and the final step towards the bind pose are in [census.md](census.md) 3; mirrored 2026-11-11). Operations 1–6 go to `0xC364E0` / `0xC360A0` in three modes (1–2, 3–4, 5–6) [I: the relative (additive) blends, JD4's `edgeAnimBlendJointsRelative`]; the ACT only builds operation 0.

### 2.3 Joint matrices [V]

After the command list, the job (`0xC2E3A0`) turns the top pose into matrices, joint by joint in bone order:

```
q = rotation · rsqrt(|rotation|²)   (rsqrtps + one Newton step)
rows:  X = sx·(1 − 2(y² + z²),  2(xy + zw),  2(xz − yw), 0)
       Y = sy·(2(xy − zw),  1 − 2(x² + z²),  2(yz + xw), 0)
       Z = sz·(2(xz + yw),  2(yz − xw),  1 − 2(x² + y²), 0)
       T = (tx, ty, tz, 1)
owner[j] = parent[j] < 0 ? M : M × owner[parent[j]]      (row vectors)
```

When the pose has per-joint weights, a joint's final value is first slerped/lerped towards the skeleton's bind pose by its weight (0xFF: the animation's, 0: the bind pose's). The matrices go into the skeleton instance's matrix buffer (`skl+0x4C + skl[0x48]·0xC`, 64 bytes per bone): these are the **owner-space** bone matrices `SKL_OwnerGet` returns. The job is queued (`0x629EB0`) and its handle kept at `skl+0x6C`; the first access to a bone (`0x637F50`) waits for it (`0x638D90`), so the gamecode always reads this frame's pose.

## 3. The action tree (ACT)

**The component's own action node** [V] (its init, `0x75B7C0`): with the header's flag `0x20000` the tree gets an action node at its root (`0x6E8C10(2, 0)`), the component's current one (`+0x10B4`), which `ACT_CurSet` (53, `0x7F8080` → `0x77BE50`) gives its action; when the component's runtime applied bit (`+0xC & 2`, which `0x63EBC0` sets from the header's bit 0, not a header flag of its own) is set too, with a skeleton and a kit, it plays action 0 at once (`0x77BE50(0, 0)`: every kit with `0x20000` and bit 0, the ravens', the rats' and the pickups' among them, starts in its first action; mirrored 2026-11-10, [../gameplay/ambient_animals.md](../gameplay/ambient_animals.md)). With header `0x10000` every crossed signal goes to its data after the pose (`0x805DE0` → `0x835A10`; a type-1 sound plays on the owner's sound kit, `Actions/ActionSignals.cpp`, T295), and with `0x40000` / `0x100000` the root's magic box moves and turns the owner (`0x805FD3` → `0x7F56F0`). The kits with `0x20000` are the pickups', the rats', the ravens' and the doctor's cinematics, the mounted gun, the syringe, the player camera (`CineCAM_mesh.aci`) and its custom camera (`GPE_Camera.aci`, [../player.md](../player.md) Camera); the survivors' and the zombies' have none.

### 3.1 Per frame [V]

The component's apply (`0x805DE0`) runs in the object pass, in the owner's component order, with **TIME's dt** (`DAT_00D93A64`, the value `TIME_GetDT` returns):

1. `0x638C30` on the skeleton instance: drop any pending job.
2. If the tree has a root: `0x6E9080` runs the root's vt+`0x0C` with tree flag 1 (a mix: its children first, then each variable binding copies the variable into its weight slot, marking the totals dirty when it changes, `0x77FCE0`); `0x6E9290` sets the root's weight to 1 and visits the tree (visitor `0xC9DC70`); `0x6E8430` stores dt at `tree+0x9C` and calls the root's goForward (vt+`0x28`, dt, flags 1), then `0x6E8130`; `0x6E8230` clears the branch and leaf lists and calls the root's generateEdgeTree (vt+`0x30`); `0x6E8F70` hands the lists to the job when there's a leaf and the skeleton has an Edge skeleton (`skl+0x40`).
3. With component flag `0x10000` the component runs `0x835A10` over its crossed signals (3.6) [I: their callbacks]; with `0x80000` or `0x200000` the root's magic-box motion moves the owner (`0x6E8300` → `0x7F56F0`). The player's ACI has neither (flags `0x25 | 0xA`).

Without a leaf no job runs and the skeleton keeps what it had (`0x638420` recomputes the owners from the locals when `skl+0x64` is 0: `Skeleton/SkeletonModifier.cpp`).

### 3.2 Nodes [V]

Common layout: `+0x14` the tree, `+0x18` ratio (0..1, or −1), `+0x1C` flags (bit 0 frozen: skipped when goForward's flags have bit 0), `+0x24` father, `+0x2C` children (count `+0x30`), `+0x90` weight. vt+`0x08` reset, vt+`0x18` speed, vt+`0x1C` time, vt+`0x20` total play time (−1: none), vt+`0x24` setRatio, vt+`0x28` goForward(dt, flags) → the time left over, vt+`0x2C` goForwardRatio(dRatio, flags) → the ratio left over, vt+`0x30` generateEdgeTree → a leaf or branch index (0x8000 / 0x4000 set) or 0.

- **Anim** (type 4). An `anim::Player` at `+0x50` (its state at `+0xA4`, the time at `+0xB8`), the `.trl` at `+0xA0`, the range `+0x110`..`+0x114` (set by `0x782640` from (−1, −1) [I: the whole animation]), a speed at `+0x118`.
  - goForward (`0x781FE0`): the advance is cut at the end, `leftover = time + dt − end`; the node hands its player what the signals it crosses carry (`0x7829B0`: its share of the pose `+0x90`, its action `+0x120`, its handle `+0x20`); the player (`0x6E3940`) adds dt to the time, clamps it to the duration (`trl+0xC`) and gathers the signals it crossed (`0x6E3840`, 3.6; the anim node always asks for them); ratio = time / length.
  - goForwardRatio (`0x7821E0`): the same with `dRatio` cut at 1 − ratio; the time advances by `length × dRatio`.
  - setRatio (`0x7828D0`) clamps to 0..1 and sets time = start + ratio × length; reset (`0x782500`) returns to the start.
  - generateEdgeTree (`0x781D20`) appends the leaf {animation, header size, 0, time}.
  **An anim never loops by itself.**
- **Mix** (type 5). Weights `+0xA4` (count `+0xA8`), mode `+0xB0`, total weight `+0xBC` (all weights), timed weight `+0xC0` (weights of children with a play time ≥ 0; both `0x7801F0`).
  - Total play time (`0x77EF80`), mode 0: `Σ (wᵢ / timed weight) · Tᵢ` over children with Tᵢ ≥ 0; mode 1 the lead's; mode 2 −1.
  - goForward (`0x77F220`): in modes 0 and 1, with timed weight 0 nothing moves; mode 0 → `0x77F850`: `dRatio = dt / T`; every child with weight > 0.0001 is first put back on the mix's ratio when they differ by more than 0.0001 (setRatio), then advanced by goForwardRatio(dRatio); the mix's ratio becomes `frac(ratio + dRatio)`; it returns `T × the largest child leftover`. Mode 1 is `0x77F600` (by the lead); other modes advance every weighted child by dt.
  - goForwardRatio (`0x77F430`): the weighted children by dRatio, its own ratio wrapped the same way.
  - generateEdgeTree (`0x77E810` → `0x77E9D0`): the children with weight > 0, in order, split in halves recursively. With w_R = (sum of the right half's weights) / total weight and W the subtree's share (1 at the top): w_R ≤ 0.0001 → the left half only (with W − w_R); w_R ≥ 0.9999 → the right half only; otherwise a branch {op 0, α = w_R / W} over the two halves. (The 0.9999 test is on w_R, not w_R / W.)

  So a mode-0 mix plays its children in step, at a ratio that goes round once per weight-averaged duration, and each child shows the same phase of itself.
- **Action** (type 2) and **action item** (type 3): 3.3. **Blend** (type 6): 3.4.

### 3.3 Actions, items and looping [V]

An action node holds the kit's action (`+0xA0`, its number `+0xA6`), the current item index (`+0xA4`, `0xFF` none), a pending next action (`+0xA8`), "is a transition" (`+0xAA`), "finished" (`+0xAB`) and a speed (`+0xAC`, `ACT_NodeActionSpeedSet` → `0x77BFD0`; below 0.0001 becomes 0, 0.0001 itself stays). Setting an action directly (`0x77BB10`) deletes its children, adds one item node per item (`0x77D330`: a copy of the item's tree, with its own variables, or an anim node for a plain `.trl`), selects item 0, ratio 0.

- goForward (`0x77B310`): `d = dt × speed`; the current item goes forward; any leftover means the item ended (`0x77AC20`): the next item (crossfaded over its `+0x12` frames when set), or after the last one, the pending next action, else the loop item — **when the loop item is the current one the item is reset** (vt+8: ratio 0, repeat count 0) — else finished. The leftover then goes on into whatever plays now, in the same frame.
- The item's goForward (`0x77CE10`): `d = dt × f32_FreqMul × item speed (+0x15C)`; its child goes forward; a leftover counts a repeat (`+0xA4`), restarting the child (`0x77D2E0`) until `repeats` is reached, then the leftover returns (/ the factor, dropped below 0.0001).

For a looping mix item such as `Weapon_Move`: at the cycle's end the anims stop at their ends, the leftover comes back as `T × (ratio + dRatio − 1)`, the action resets the item to ratio 0 and plays the leftover — a seamless loop. (A mix's own wrap alone would leave its anims parked at their ends: a nested mix never puts them back.)

### 3.4 Changing action: transitions [V]

`SetAction(action, flags)` (`0x77BE50`, from `ACT_CurSet` and `ACT_NodeActionSet`) does nothing for an empty kit slot. Otherwise, unless flags bit 2 (4), it looks for a transition (`0x77B000`): in the **current** action's current item, one whose destination is the new action (`0x836750`), else `0xFFFE`; else in the **new** action's item 0, one from any action (`0xFFFF`: `Weapon_Move`'s 12 frames are what any action crossfades into it with); else the component's default transition (`component+0xFE0`, `ACT_DefaultTransitionSet`; by default 0 blend frames, none). It also sets the node's speed back to 1 and its pending action to none. No transition: `0x77BB10` switches at once. With one (`0x77C0D0`):

- a transition action (`u16_TransAction` ≠ `0xFFFF`) plays first, with the requested action pending (`+0xA8`, "is a transition" set);
- blend frames 0: switch at once (flag `0x20`: the new action starts at ratio 1 − the old one's);
- otherwise the old action's state moves to a new action node (type 2), the node itself switches to the new action, and a **blend node** (type 6) takes their place in the tree: child 0 the new action, child 1 the old one; duration `frames × 0.016666668 s` (60 Hz units: the usual 12 frames = 0.2 s); flags from the transition's bits 0, 1, 2.

The blend (`0x780D70`): `r += tree dt / duration`; at 1 it's queued for removal (`0x6E7690`), leaving the new action; then it runs the weight visitor (`0xC9DC70`, its vt+4) on itself, so its sides carry the moved shares into this frame's goForward: a new action's anims weigh dt / duration on its first frame, not 0 (the signals they cross take that weight, 3.6). Its children go forward independently by dt (`0x781040`; flag `0x4` freezes the new one, `0x2` the old one), or in step by ratio (`0x781180`) when flag `0x1` is set without `0x6`. generateEdgeTree (`0x780920`): r ≤ 0.0001 → the old action alone; r ≥ 0.9999 → the new alone; else a branch {op 0, α = 1 − r} with the new action left and the old right: **a linear crossfade in time**.

### 3.5 Variables [V]

A tree's variables are a hash map by key (`0x6E83B0`). `ACT_TreeGet(kit, action node, item)` returns the item's tree (`item + 0xA8`, `0x832050`); `ACT_TreeVarExists` / `ACT_TreeVarFloatSet(kit, tree, key, value)` (`0x801750`, `0x801B30`) read and write by key. Their starting values are the file's (1.0 for every variable of the shipped trees, so until the gamecode writes them every child weighs the same). The mixes read them in the next apply's first pass (3.1). In the shipped trees the keys are 0, 1, 2…

### 3.6 Signals [V]

A track list's signals (1.4) are moments of the animation in lists by id: 2000 sounds, 1002 footsteps, 1001, 1003, 6000… The anims gather the ones they cross into their component's lists, which the gamecode reads that frame with `ACT_CurNumSignalsGet(kit, list id)` and the `ACT_CurSignal*Get(kit, list id, index)` natives.

**Gathering** (the anim player, `0x6E3940` → `0x6E3840`): after each advance of d ≠ 0, when the track list's `m_Flags` has `0x2`, every list whose id isn't in 60000..0xFFFF goes through `0x776E50`: a signal is crossed when `time ≤ new time` and `old time < time + length` (float sums). Each player keeps a map of the signals it's inside of, by (list id, signal index) (player state `+0x10`, made by `0x796F90` on its tree's lists, the tree's `+0x84` = the component's `+0x10A4`, set by the component's (re)init `0x75B7C0`; an item's tree takes its tree's in the item node's constructor `0x77C590`):
- one it doesn't hold is added to the component's list of that id (`0x786D30`: the list made at the end when missing; the signal copied, `+0x14` the object) with flags 1 (it began), | 2 when it also ends in this step (`time + length ≤ new time`); one that goes on is put in the map, one that ended gets no anim (handle −1) (`0x776B00`);
- one it holds is updated (`0x776F90`): flags 0, or 2 when it ends (`time + length ≤ new time + 1e-7`: then handle −1 and out of the map, `0x776C20`).

Either way the record (`0x2C` bytes) takes the anim's current time (`+0x1C`) and what the node handed its player: the weight `+0x20`, the invoking action `+0x24` (u16), the anim's handle `+0x28`. **The weight** is the node's share of the pose, handed down each frame by the weight visitor (`0x6E9290`, visitor `0xC9DC70`: the root 1; an action's current item its share (`0x77C550`; the other items keep theirs); an item's tree's root its share (`0x77D530`); a mix's children share × wᵢ / the total weight (`0x7800F0`; 0 when the total isn't positive); a blend's new side share × r, its old side share × (1 − r) (`0x781520`)), and again by each blend at the start of its goForward with its moved r (3.4), before its sides gather their signals: a signal that begins on a crossfade's first frame weighs dt / duration there. **The invoking action** is the number of the action node that made the anim: setting an action directly (`0x77BB10`) visits its nodes with the visitor `0xCA7124`, which writes it into every anim node (`0x836720`; `0xFFFF` from the constructor).

**Cuts.** A player that lets go of its signals marks every one its map holds 6 (2 | 4, "cut"), with no anim, and empties the map (`0x776D00`): on its node's reset (`0x782500` → `0x797160`, also making the map anew), a setRatio (`0x7828D0` → `0x7971F0`: or makes the map when there's none), a new track list (`0x782640` → `0x796FC0`: the map deleted) and the node's destruction (`0x781740`).

**Lifetime.** The records stay in the component's lists until the render pass over the visible objects' modifiers (`0x63B910` → `0x63B9C0` → `0x63D8B0`, the modifiers whose flags have `0x2002`: the action kit's vt+`0x3C`, `0x806040` → `0x7878D0`), after the object pass and the world's callbacks: every record's weight becomes 0 and the ones with flag 2 are deleted (`0x8385F0`: the last record takes a deleted one's place), empty lists dropped the same way. So the gamecode sees a signal with flags 1 (or 3) on the frame it begins, 0 while it goes on (a signal is one or a few frames long), 2 on the frame it ends and 6 when its anim let go of it early; a record whose anim stops advancing keeps its last flags.

**The natives** (`0x7F7BB0`…, the list found by `0x787100`, the index not checked): count (2328), type (2330, `+0xC`), weight (2331), flags (2334), invoking action (2336), time and length (2332, 2333), the sound's `m_soundId` (38), `m_mdfRank` (2702; the same native, `0x7F9880`, is ACT_CurSignalIdIdGet 2329, a type-0 signal's id), `m_soundBank` (2718), `m_channel` (2705), and whether it stops on out (2701: `m_flags & 2`).

**The first-person puppet** reads its crossed signals in `0x10271420`, which runs from the actor's `AfterPhysics_CB` (the world's event 1, after the object pass; [player.md](../player.md), Objects and frame order) through the puppet's vt+`0x80` → vt+`0x54` (`0x10074860` → `0x10071D10`). List 2000's sounds (type 1) play through its sound helper (`0x10039F00`, [player.md](../player.md) Sounds):
- a sound that doesn't stop on out plays whenever the signal's flags have 1 or 4 — **whatever its weight or action** — each into a list of its own (one slot 0, item 0) that is dropped after;
- a stop-on-out sound (`m_flags & 2`, 100 of the first-person animations' 431) starts when the signal begins (flag 1, not 2 or 4) on an anim that weighs more than 0 and plays the puppet's action (its invoking action is the puppet's `+0xEC`, or that action isn't playing, `0x10273350`), into a list kept at `+0x1D4` unless one plays that item already, and is stopped (and its list dropped) when the signal ends, is cut or its anim isn't so any more; `0x10275000` drops the lists whose sound ended.

List 1002 (footsteps, e.g. in the vault `FPS_CLMB_W00_Over`) plays when the signal begins on an anim that weighs more than 0.5: type 0 is a footstep type (`0x102745D0`), type 1 a surface sound at the object (`0x10274760`). The other lists (1001 and 1008 flags, 1007 the stance, 3000 the ragdoll's commands with the signal's length (`ACT_CurSignalLengthGet`, 2333: the record's signal's `m_length`, `0x7F8D30`), 1003, 4000, 5000, 7000; `0x10071D10`'s and `0x10074860`'s) set gameplay state ([../gameplay/zombies.md](../gameplay/zombies.md) 7.5). What `0x10271420` does with each of the signals the shipped animations carry [V DLL, 2026-11-10]:
- **1003** (the action's random stop timer): a signal of the puppet's kit action beginning (flag 1) sets the stop timer (`+0xF8`) to its `m_length` × the shared random table's next entry (`0x10271A31`: `DAT_10397CA0[DAT_10399CA0++ & 0x7FF]`); the request (`0x10273880`) counts it down and stops the action at 0.
- **4000** (`vt+0x58`, the effect to spawn): each signal beginning hands its id to the puppet's own virtual: the zombie's (`0x10086280`: `0x6A`, `0x6B`, `0x6C`, `0x70`), the third person's (`0x1007DA00`: 100, `0x6D`) and the first person's (`0x100746F0`: `0x69` only, the SFX manager's template 105 at Neck).
- **5000** (`vt+0x5C`, the effect signal): the zombie's only (`0x100861D0`); the survivors' puppets' is the Puppet's nothing (`0x1019F8A0`).
- **7000** (`vt+0x60`, the pad rumble): the first-person puppet's `0x100747E0` (the actor's `vt+0x14C` gives `m_Rumble_Default` for id 0 and nothing for another, then `0x102BE6B0`); the others' nothing.
- From the survivors' `0x10071D10`: **6002** `PA+0xE4F` (the actor can't be grabbed or punched while it's live, `0x100DCF70`), **1013** `PA+0xE58` (the weapon in hand's object not rendered while it's live, `0x100DB340`), **1012** lowers the weapon, **6013** the re-fire, **4001** the camera's death flag, **6011** / **6004** the syringe.

**The shipped census** (all 1,542 `.trl`, 826 of them with a signal block; a census of the lists by file over the archives' version ≥ `0x21` track lists): 1001: 33 files (the zombies' `ZMB_ATK_*`); 1002: 246; **1003: 5, all zombies' (`ZMB_HIT_STD_Ft_Body_Med_var2` / `_var3`, `ZMB_CLMB_STD_Window_Recept_Lgt`, `ZMB_CLMB_STD_Recept_Lgt`, `ZMB_BRCD_Break_ShdR_Ed`), one signal of id 0 each, 0.77–1.3 s long**; **4000: 8** (ids 106, 107, 108 and 112 the zombies' specials, 100 and 109 the third person's `MC1_GRBD_STD_Death` / `_Death_FPS`, **105 the first person's `FPS_GRBD_STD_Crunch` and `_FirstCrunch`**); 5000: 4 (zombies'); **7000: 17, all the first-person ladder animations (`FPS_CLMB_W00_Ladder_*`), 1 to 4 signals of id 0 each, 0.033 s long**; 6002: 22 (the push, the weapon select-outs, the strike's loose parts, the throw and the mine); 1013: 3 (`FPS_Aim_FGH_T01_Grenade_Shoot`, `_T01_Shoot`, `FPS_Aim_FGH_C01_Mine_Put`).

So while walking **both** walk animations' `PC_Fol_Walk_L` / `_R` signals play (all three animations of `Weapon_Move` go forward in step and weigh at least 0.01 / total, 5.3; vr02's are at ratios 0.4375 / 0.875 of the cycle, vr01's at 0.4583 / 0.9167, about 20 ms apart at 3 m/s), on top of the speed-timed foley (0x10075D60): [player.md](../player.md), Footsteps.

### 3.7 Root motion: the magic box [V]

The "magic box" is the skeleton's root bone `MagicBox` (joint 0, hash `0x9D9EEAFF`), a root of its own (the hips are another): locomotion animations have no channel for it (its bind pose, the identity), the vaults, ladders, slides, pulls and deaths move it (52 `FPS_*` animations). Every one of the 1,542 animations has it at entry 0 of its hash table.

**Sampling** (`0x6E3AA0` → `0x6E2C40` → `0xAA45B0`): the joint alone, from the anim's own Edge animation at the player's time: its bind pose, then the channels whose list entry **equals the joint index** (the entries are indices into the animation's hash table; not a search by hash), each kind's constant list first, else its animated list with the whole pose's frame set and key bracketing (2.1). The matrix: the quaternion normalised by rsqrt and a Newton step (`u = r·c; c' = u + (0.5 − r²·(0.5·len))·u`, len = (x² + z²) + (y² + w²)), rows scaled, T the translation. (Each sample is also written into the skeleton's local 0, which this frame's job overwrites.)

**Every node keeps its move over its last goForward at `+0x50`**, a row-vector matrix (identity from the base constructor `0x77A0D0`, and again at the start of every goForward and goForwardRatio, before the frozen test):
- **anim** (`0x781FE0`, `0x7821E0`): before advancing, when `+0xC4` is set (a reset, a setRatio or a new track list set it), the previous sample (`+0xD0`) is taken at the current time; after the advance (even of 0) `0x7818B0`: the new sample times the previous one's rigid inverse (its 3×3 transposed, T' = −T through it; the product `0xB6AD40`), and the new sample becomes the previous one. So a move **from the previous sample to the new one, in the previous sample's frame** — the object's axes while the magic box doesn't turn. Its weight visit (`0x782820`) marks it visited the first time (or with a share of 0) and afterwards takes the previous sample again at the current time (redundant on every traced path).
- **item** (`0x77CE10`, `0x77D0B0`) and **action** (`0x77B310`, `0x77B760`): after each advance of the child (repeats, the next item, the loop's reset), `acc.R = acc.R × child.R` (`0x4B0D20`) and `acc.T = acc.T + child.T` (not rotated). A finished action leaves the identity.
- **mix** (`0x77DE00`, after every path that moves the children): the weighted children (> 0.0001) in turn, each with t = (w / total) / (the weights so far / total), the rotation by quaternion slerp (`0xBB8290`: `0xBB8780` matrix to quaternion, `0xBB8FF0` slerp, back without normalising) and the translation lerped **twice** (known-bugs.md #31).
- **blend** (`0x780570`): the new side's move toward the old side's by 1 − r, the translation once; a frozen side gives its last one.
- The tree's move is its root's (`0x6E8300`); only components with flags `0x80000` / `0x200000` move their object by it (`0x7F56F0`: the translation rotated by the object's axes, the rotation premultiplied), which the player's hasn't.

So the move is computed in the action kit's apply, with TIME's dt, after the AI's request and before `Callback_Action_AfterApply`, which reads it. The first frame of a new action covers [0, dt]; the last is cut at the animation's end, and after it the move is the identity.

**The natives**: `ACT_CurMBMoveGet` (48, `0x7F7730`): the component's current action node's (`+0x10B4`) `+0x80..+0x88`, its move's translation; during a transition that's the new action's own, unblended. `ACT_CurMBRotGet` (49, `0x7F7880`): its Y row. `ACT_MBFinalPosGet` (96, `0x7FBFA0`): for an item that plays a track list, the bone `0x9D9EEAFF`'s T at the **track list's duration** (not the item's range), absolute; nothing for an item with a tree. `ACT_MBSpeedGet` (101): the track list's `m_speed`, the end's straight-line distance over the duration. Node-level getters: `ACT_NodeMBMoveGet` (2386, `0x830570`), `ACT_NodeMBRotGet` (2387), `ACT_NodeActionMBMoveGet` (124). `ACT_ActionItemBonePosGet` (2698) samples a bone's local matrix at item start + time.

**The vaults** (at 60 Hz, dt = f32(1/60); the magic box has no rotation, so every move is a pure translation):

| | 232 `Interaction_JumpOver` (`FPS_CLMB_W00_Over`, 1.333 s) | 233 `Interaction_ClimbOver` (`FPS_CLMB_W01_1m`, 1.0 s) |
|---|---|---|
| Frames | 81 (the last a 5e-7 s tail of the f32 clock) | 61 |
| First moves | (0, 0.0140103, 0) twice (30 Hz keys sampled at 60 Hz), then 0.0143742 twice | (−0.0000186, 0.0757532, 0) twice |
| At the middle | (0, 0.836065, 1.300000); highest z 1.307969 | (0.061455, 1.219770, 1.310754); highest z 1.465434 |
| Sum = `ACT_MBFinalPosGet` | **(0, 1.710296, 0)** | **(0.124205, 1.619595, 1.033873)** |

The gamecode reads the move in the puppet's after-apply (`0x10271FE0`: `ACT_CurMBMoveGet` while the node's action isn't finished, `OBJ_VecLocalToGlobal`, then over dt: a velocity for the DYN; [player.md](../player.md), Vault and ladders). Walking doesn't use it.

**In the engine** (`act/magic_box`, the nodes' `mb`, `mth/matrix_interp`): all of the above (the component-driven move `0x7F56F0` is `ownerMagicBoxMove`, `Actions/ActionModifier.cpp`) but the sample's copy into the skeleton's local 0, the weight visitor at the end of an action's goForward (after its anims have advanced and sampled: it hands the shares the next frame's pass hands again), and the speed-mix and types 7–10 (not implemented); `ACT_CurMBMoveGet`, `ACT_CurMBRotGet`, `ACT_MBFinalPosGet` and `ACT_NodeRatioGet` are in the table, and the puppet's steering applies the move ([player.md](../player.md), Vault and ladders, Root motion).

### 3.8 Without a tree: the animation component (`.ani`, class 14) [V]

An object can play track lists on its skeleton with no action kit: component class 14, `ViD_ENGTYPE_ANImation` (registered at `0x6CA69A`, resource type 5 `ANI`, version 4; object `0x1D0` bytes, constructor `0x75A6C0`, vtable `0xCA4680`).

**The file** (loader `0x7F5350`): the 18-byte modifier header (`0x6ECC80`: `mu32_Flags` at `+0xC`, to which the loader adds 2 and 8), three track list references (`+0x2C + 0x20 i`), from the file's version 3 three event track lists (`+0xA0 + 0x3C i`, played by `0x75ADE0` → `0x7706F0`), `u32 mu32_DefaultSkl` (`+0x144`). 18 files ship, each with one track list and no event list: the teleporting nurse's ghost `CINENurse_Z_F_Third.ani` (`ZMB_MOV_STD_Jammer_Rush`, flags `0x10025`), the doctor's ten cinematic figures (`CinePNJ_Doctor_*`) and the Nursery's wardrobe (`0x4`), `Generator_01` (`Generator_LowLoop`), a chav's idle behind a grid, two dead zombies and the menu camera's mesh (`0x5`; the chav's other copy `0x25`).

**Init** (vt+`0x1C`, `0x75AEE0`): the base's (`0x63EBC0`: applied with the flags' bit 0, rendered with bit 2, so the `0x4` ones wait for a script), the skeleton (`0x75AFC0`: the object's class-6 modifier of ID `mu32_DefaultSkl`, `0x6339A0`, when it has an Edge skeleton), each track list's player from its start (`0x7970C0`), the current one (`+0x188`) the first, the last magic box sample (`+0x190`) and the move (`+0x148`) the identity.

**Each frame** (vt+`0x38`, `0x75A900` → `0x75AA20`, with TIME's dt), with a skeleton and a current track list:

```
move (+0x148) = identity; left = dt
loop:
    the player (DAT_00DAC90C) on the current one: time += left, clamped to its duration; left = what's past the end
        (0x6E92F0 -> 0x6E3940 with flags 1: no signals gathered)
    left > 0: the magic box alone at the time (0x6E3AA0 with 1: 0x6E2C40, into the skeleton's joint 0)
    else: the whole pose at the time (0x6E3AA0 with 0: 0x6E2B90, a job of one leaf, run by 0x638D90)
    delta = joint 0 (the new sample, +0x190) × the last sample's inverse (0x4B0A90, 0x4B0EE0)
    move: 3×3 × delta's (0x4B0D20), translations summed
    left <= 1e-7: done; else the last sample = identity, the next track list (wrapping, the empty skipped) from 0
the flags 0x30000 and dt != 0: 0x7F56F0(object, move, 0x10000, 0x20000)
```

`0x7F56F0` moves the object: with `0x10000` the move's translation through the object's axes added to its position (`0x479230`, `0x498AD0`), the matrix set (`0x62F880`); with `0x20000` the rotation too (no shipped file has it). So the component loops its track list for good and, with `0x10000`, carries its object along the magic box: the ghost runs 30.85 m along its own Y (its sight) over the rush's 9.7 s, 3.18 m/s, with nothing to stop it but its destruction ([../gameplay/zombie_types.md](../gameplay/zombie_types.md) 8.2).

**In the engine** (`Animation/AnimationModifier.cpp`): all of the above but the event track lists (none in the data), the rotation (`0x20000`) and the magic box's copy into the skeleton's joint 0 when the track list has just ended (the next one's whole pose, the same frame, overwrites it).

## 4. Frame timing [V]

In the puppet's components (skeleton, table, DYN, AI, ZDEs, MTNs, **action kit**, `Shape_Manager`, sound kits; [player.md](../player.md), Objects and frame order):

1. the DYN applies;
2. the AI update (`0x10271390`): the ground timer (vt+`0x160`), the sight steering (vt+`0x6C` = `0x1007AEC0`), then the animation (vt+`0x78` = `0x1007A8A0`): the variation timer (`0x100765B0`), the per-frame action request (`0x102751A0` → vt+`0x134` = `0x10273880`: `ACT_NodeActionSet` when the wanted action changed, `ACT_NodeActionSpeedSet`, `ACT_NodeRatioSet`), then the tree variables (5.3), for **this** frame's apply;
3. the action kit applies (3.1) with TIME's dt, and the job computes the bones;
4. `Callback_Action_AfterApply` (`0x10074AE0`): the steering, footsteps and the IK read and change the fresh pose (`SKL_OwnerGet` waits for the job); the IK's writes (`SKL_OwnerSet` on Spine2, `CamProp1`, the hips) go on top of the animated pose;
5. the camera (rank 50) reads `CamProp1` through `SKL_GlobalGet`.

The speed the variables use (`puppet+0x264`) is written in step 4 from the steering's speed (`+0x500`, at `0x10074BF2`): the frame's animation weights use the speed the DYN applied this frame.

## 5. The first-person puppet's actions

### 5.1 The tree and the kit [V]

The puppet (`rabbids::Puppet`, base of `HumanPuppetFPS`) keeps the kit component at `+0xE4`. `0x10271DE0` clears the tree and adds one action node at the root (`ACT_NodeAdd(kit, 0, type 2, root)`), its handle at `+0x110`/`+0x114`. When `+0x2A8` is set the AI update merges a kit (vt+`0x190` = `0x10074960`): with a weapon in hand (`+0x27C`) its object's action kit (`OBJ_MDFGetByID(weapon object, 15, id 5)`, and id 7 as rank 2 when the setting bit `0x1000` of 5.3 is set), else the first action kit (`OBJ_MDFGet(object, 15, 0)`) of the object the playable actor gives (`actor vt+0xAC → vt+0x12C → vt+0x208(1)`, `0x100DF670`: the characters manager's first-person fixed part, `Player_Fixed_Part_First.obj`, the AI manager's `+0x8C` `+0x90`; kind 2 gives the third person's, `+0x88`), which is the kit the puppet's own was copied from, so **putting the weapon away puts the unarmed `W00` actions back**; the puppet's own kit only without an actor or a fixed part; `ACT_KitMerge(kit, weapon kit, flags 0, 20, 100)` puts the weapon kit's actions 20–100 in place of the base kit's, **including the slots the weapon kit leaves empty** (with flags 0 the native, exe `0x7FBC10` → `0x8062D0`, copies every slot; flag 1 only fills empty destinations, flag 2 only copies non-empty sources), so with the bat actions 21–29, 34–36, 61–64, 67–69, 72–79 and 81–100 are empty [V; [../gameplay/melee.md](../gameplay/melee.md) 2.3]. Without a merge the base kit's `W00` ("no weapon") actions play; the melee kit gives the `M01` ones. For the eye the two are the same to 0.1 mm (5.5). In the engine the first-person puppet merges at the start of its update (`HumanPuppetFPS::kitMerge`) after the take-out asks for it ([../gameplay/melee.md](../gameplay/melee.md) 12), from the weapon's kit or, with nothing in hand, the fixed part's (`PlayableActor::puppetFixedPart`, a kept copy of it: the engine's models have an empty table, deviations.md T292; until 2026-11-09 its own kit, so the arms kept the last weapon's actions when M14 confiscated it: `circus_arms`). The third-person puppet's merge (`0x1007DBD0`) has no such branch: with nothing held it merges its own kit, which changes nothing [V].

### 5.2 Requests [V]

- `Puppet::PlayAction(action, b1, b2, flags)` (`0x10273710`, reached through vt+`0x128` = `0x100762D0`, which also arms the action's idle variations): `+0xE8` = the action, `+0xEC` = vt+`0x148`(action) (`0x10272CB0`: when enabled (`+0x108`), a random pick among the action and the following ones whose custom bit `0x80` is set, with the gamecode's LCG `DAT_1035C010`), a timer `+0xF8` = −1, speed `+0xFC` = 1, the set flags `+0x104`. The actor's wrapper is `rabbids::Entity` `0x1025BF60`.
- Generic actions (`0x10273790`, vt+`0x140`; the actor's wrapper `0x1025BF90`) go through a map from generic ids to kit actions (`0x100D14C0`), which the FPS puppet fills in `0x10074D10` (vt+`0x144`): `0x20001`, `0x20002`, `0x20003`, `0x20031` → 38 `Weapon_Move`; `0x2002D`, `0x2002E` → 44 `Weapon_Rush_Begin`; `0x2002F` → 53 `Weapon_Rush_Cycle`; `0x80000` → 80 `Weapon_Hit`; interactions, grabs, ladders and cinematics in the `0x1000000` and `0x200000` ranges.
- Per frame (`0x10273880`): when the node's action isn't `+0xEC` (and isn't already transitioning to it), `ACT_NodeActionSet(kit, node, +0xEC, flags +0x104)`; then `ACT_NodeActionSpeedSet(node, +0xFC)` (1e-4 when `+0xEC` doesn't exist in the kit: the node then freezes); a pending ratio goes to `ACT_NodeRatioSet`. `Puppet::StopAction` (`0x10273800`) clears `+0xE8`/`+0xEC`.
- **Idle variations** [V, mirrored 2026-11-10: `Rabbids/Player/HumanPuppetFPS/HumanPuppetFPSMotion.cpp`, `tools/check_idle_variation.py`]. `m_GenericActionVariations` (`puppet+0x694`, count `+0x698`, `rabbids::GenericActionVariation`, 0x24 bytes: `AnimToReplace` `+0`, `AnimVariation` `+8` (0x10 bytes each: `animVariation`, `appearanceProbability` = how many times it goes into the draw, `DelayToReplace_Min` / `_Max`), `ForcedLaunchAnims` `+0x18` (`anim`, `delay`)). The player's data: 39 → 65 (`Weapon_Variation_Wait_VR01`, weight 4, 10 to 20 s, forced after 48 in 0.5 s) and 42 → 66 (weight 4, 10 to 20 s). The first-person puppet's vt+`0x128` (`0x100762D0`), after the base PlayAction, clears the timer `+0x828`, the armed variation `+0x82C` and the base `+0x830` (−1), then for each entry of the action and each variation the kit has (`0x10272F90`) puts it in the draw `appearanceProbability` times with the delay of the first forced launch whose `anim` is the action played before (at least 0.001 s), −1 without; one is drawn with the gamecode's generator, becomes `+0x82C`, and its delay (or, when none, `Min + (Max − Min)` × the random table's next) the timer. `0x100765B0`, first in the animation update (`0x1007A8A0`): with one armed, the timer counts down and, at 0, `+0x830` = the current action and it is played again; the first-person vt+`0x148` (`0x10076290`: while the global setting bit `0x1000` is clear, [I] taken as off, T15 (4)) turns the action equal to `+0x830` into `+0x82C` before the pick of 5.2, so the node plays 65 while the request stays 39; the play re-arms. With the timer at 0 or less the base played again once it isn't playing (`0x10273350`; never reached with the shipped delays). The weights of 5.3 aren't set while `+0x82C` is the kit action. Checked: standing with a pistol, A65 plays after 16.0 s and 14.1 s for 2.6 s each, then A39 again.

### 5.3 The variables the puppet sets (`0x1007A8A0`) [V]

Every frame, unless `+0xEC` is < 0, missing from the kit, or the node is playing a transition action (`ACT_NodeActionIsTransition`), or `+0x82C` equals `+0xEC` ([I] a variation playing), the puppet builds a list of values for the **current** action `+0xE8` and writes them as variables 0, 1, 2… of item 0's tree, each clamped to **at least 0.01** (so no mix weight is ever 0). With v = `+0x264` (speed), V = the steering's maximum for the gait (vt+`0xA4` → `0x1027E370`: 3.0 walking, 4.9 running), s = the actor's stamina (`PA+0xC34`), `ratio(x, a, b) = clamp((x − a) / (b − a), 0, 1)` (`0x10011440`), Rest = `m_Animation_StaminaBlendFilter_Resting` (`Anim_StaminaBlendFilter_Rest.crv`, `0B020E49`), Run = `…_Running` (`Anim_StaminaBlendFilter_Run.crv`, `0B020E2A`):

| Action | Variables |
|---|---|
| 38 Weapon_Move | p = ratio(v, 0.5, V); c = clamp(Rest(s), 0.5, 1): [1 − p, p, c, 1 − c] |
| 39 Weapon_Wait_WithBreathless | c = clamp(Rest(s), 0, 1): [1 − c, c] |
| 43 IronSight_Move | p = ratio(v, 0.2, V): [1 − p, p], then as 40–42 |
| 40, 41, 42 (iron sight) | when bit `0x1000` of a global setting (`[DAT_10379E8C+0x10CC]+0x84`, which `0x1019CDE0` clears for single player, the only mode shipped) is set: [actor `+0x1020`, 1 − `+0x1020`, 1 − `+0x101C`, `+0x101C`] |
| 44, 53 (rush) | c = clamp(Run(s), 0, 1): [1 − c, c] |
| 71 Water_Move, 122 Backpack_Lift_Move | p = ratio(v, 0.5, V): [1 − p, p] |
| 211 Crouch_Move | p = ratio(v, 0.2, V × actor `+0x8E4`): [1 − p, p] |

With the trees of 1.3: variables 0/1 weight the slow `vr01` and fast `vr02` walks, 2/3 the normal walk against the breathless one. Rest is 0 below stamina 0.5, 0.115 at 0.7, 0.702 at 0.9 and 1 at full; Run is 0.375 at 0 and 1 at full. At full stamina the breathless walk still weighs 0.01 / 1.01 ≈ 1 %.

The run behaviour's start (`0x100F7FD0`) sets the running gait and asks for generic `0x2002E` (44, Rush_Begin), with an end callback (`0x1025BC10`) that asks for `0x2002F` (53, Rush_Cycle, `0x100FA880`); its stop (`0x100F9F30`) goes back to the walking gait and stops `0x2002E` if it's still the puppet's generic action.

### 5.4 Who asks for 38 and 39: the arms' behaviour `0x12` [V]

The actor's behaviour `0x12` (vtable `0x1031A424`, `0x1C` bytes, made by `0x100D8510`; priority 1, channels `0x11`, blocked `0x10`; [player.md](../player.md), The actor's behaviours). The actor's vt+`0x48` (`0x100DB340`) starts it every frame `CanDo(0x12)` allows (`0x13` instead with channel `0x40`, `0x58` in deep water). Its update (`0x1000E8A0`):

```
a = 39 Weapon_Wait_WithBreathless
if actor speed (vt+0x6C) > 0.05 and on the ground (vt+0xCC): a = 38 Weapon_Move
if in a crouch area (vt+0x134) and Crouched (0x46) runs:      a = a == 38 ? 211 Crouch_Move : 210 Crouch_Wait
if the puppet's action is 48 and it plays or is pending:      nothing
if the puppet's action is a and plays:                        nothing
else 0x1000EBC0: PlayAction(a, b1 = 1, b2 = 0) through the Entity's wrapper 0x1025BF60
```

Its exit (`0x1000E720`) stops its action unless it was asked with b2. Anything holding channel `0x10` with a higher priority displaces it: the run (whose start asks for the rush), the interactions (whose starts ask for theirs: 38 or 211 in a crouch area, `0x100F7460` / `0x100F8520`; their updates 39 or 210, `0x100FE650` / `0x101049C0`), `0x48` (after the weapon's raising). So 38 starts a frame or two after the body starts moving (the speed is the one the steering measured), 39 while the body is blocked against a wall, and a stop of a frame restarts 38 from its beginning. The generic walk ids `0x20001–3` / `0x20031` appear nowhere but in the map. (An earlier search looked only for direct calls of the puppet's vt+`0x128`; `PA` vt+`0x1D4`, once the lead, is only the weapon-in-hand getter, `0x100E5A00`.)

### 5.5 What the eye does: `CamProp1` in the animations [V: tools/zombi/animation.py]

Object space (X right, Y forward, Z up, from the feet), the player's skeleton:

| Animation | Duration | `CamProp1` |
|---|---|---|
| bind pose (the engine before stage 1) | | (0.002, 0.054, 1.660) |
| `FPS_WAIT_W00` / `_M01` (idle) | 4 s | (−0.0001, −0.2001, 1.6000), still (only the arms move) |
| `FPS_MOV_W00_N_vr01` (slow walk) | 1.600 s | x ±0.0075, z 1.6000–1.6180 (1.8 cm), two bobs per cycle |
| `FPS_MOV_W00_N_vr02` (fast walk) | 1.067 s | x ±0.015, z 1.5931–1.6403 (4.7 cm) |
| `FPS_MOV_W00_N_Breathless` | 1.067 s | x ±0.066, z 1.600–1.641, and the view sways (pitch up to ~8°) |
| `FPS_MOV_M01_Rush` (sprint, melee) | 0.800 s | x ±0.053, z 1.600–1.629 |
| `FPS_MOV_CRH_W00_N` (crouched walk) | 2.000 s | x ±0.037, z 1.573–1.630; `CamProp1` itself animated |

**The idle eye is 1.600 m up and 0.200 m behind the object's origin**, not the bind pose's 1.660 m and 0.054 m in front: the first-person rig bends the body so the camera prop sits on `CamBox`, which 307 of the 436 first-person animations (`FPS_*`) put at (0, −0.2, 1.6) at their start (the others are deaths, grabs, ladders, falls). The normal walks don't rotate the view (within 0.07°).

`Weapon_Move` played as the game does (5.3's variables, full stamina, 60 Hz; `python -m tools.zombi.animation <Data> A8D001F7 --var 0=… --var 1=… --var 2=1 --var 3=0.01`):

| Speed | p | Cycle (2 steps) | Lateral | Height |
|---|---|---|---|---|
| 0.75 m/s | 0.10 | 1.542 s | ±0.009 m | 1.6000–1.6201 (2.0 cm) |
| 1.00 m/s | 0.20 | 1.489 s | ±0.0095 | 1.5998–1.6221 (2.2 cm) |
| 1.75 m/s | 0.50 | 1.331 s | ±0.012 | 1.5980–1.6288 (3.1 cm) |
| 2.50 m/s | 0.80 | 1.172 s | ±0.014 | 1.5952–1.6357 (4.1 cm) |
| 3.00 m/s (walk) | 1.00 | 1.072 s | ±0.015 | 1.5933–1.6400 (4.7 cm) |

The lateral sway has the cycle's period, the bob half of it. Strafing plays the same walk (there are no strafe animations; the tree only knows the speed), so strafing sways the view exactly as walking does. The step foley in the animation (list 2000) is at 0.733/1.467 s of vr01 and 0.467/0.933 s of vr02.

## 6. Engine implementation

The engine mirrors the `act`, `skl`, Edge runtime and `anim::Player` chain below. Weapon kit merges, generic actions, crouch, signals, root motion, camera shake and skinned arms are implemented; the remaining gaps are in section 8.

## 7. Runtime modules

The chain as the exe has it, one file per concept (docs/engine.md, Layout):

| Part | Files | The exe / DLL |
|---|---|---|
| Edge runtime | `edge/animation` (EA05: header, channel lists, frame sets, the evaluate command), `edge/skeleton` (ES03), `EdgeAnimation/EdgeAnimation.h` (the 48-bit decode, Edge's slerp, the SSE estimates), `edge/blend` (command list, operation 0, joint matrices) | `0xC34750`, `0xC34E40`, `0xC376C0` / `0xC37620`, `0xC34460`, `0xAA3E90`, `0xAAB620`, `0xAA9B70`, `0xAA8700`, `0xC35410`, `0xC2E3A0` |
| Track lists | `anim/track_list` | `0x837100` |
| Kit, actions | `act/kit` (`.ack`, the component's action table and default transition), `act/action` (`.act`, items, transitions, tree data) | `0x806BA0`, `0x807260`, `0x836A80`, `0x857BC0`, `0x6E8490`, `0x75B9C0`, `0x75B270` |
| Tree, nodes | `act/tree/tree` (factory, delete, clear, copy, the per-frame passes, the removal of finished blends), `act/tree/node` (base: flags and their propagation, fathers, setRatio, reset), `act/tree/node_action`, `act/tree/node_item`, `act/tree/node_anim`, `act/tree/node_mix`, `act/tree/node_blend` | 3.1–3.5 |
| Component | `act/modifier`: the `.aci`, the (re)init, the apply | `0x806590`, `0x75B7C0`, `0x805DE0` |
| Natives | `act/natives`: `ACT_MBFinalPosGet` 96, `NodeActionGet` 123, `NodeActionSet` 126, `NodeActionSpeedSet` 127, `NodeAdd` 128, `NodeRatioSet` 153, `TreeClear` 157, `TreeGet` 158, `ActionCustomBitGet` 1954, `ActionExists` 1957, `CurActionNodeSet` 1965, `TreeVarFloatSet` 2272, `NodeActionIsFinished` 2476, `NodeActionIsTransition` 2695, `NodeActionNextGet` 2696, `ActionItemBonePosGet` 2698 (a bone's own channels at an item's span start + a time, as the magic box's: the finishing blow's `SnapBox1`), `TreeVarExists` 2711 | `0x7FBFA0`, `0x7FD6B0`, `0x7FDF60`, `0x82F290`, `0x7FE380`, `0x831420`, `0x8011F0`, `0x832050`, `0x7F5AB0`, `0x7F60D0`, `0x7F6D70`, `0x801B30`, `0x7FD8E0`, `0x7FDAE0`, `0x7FDD20`, `0x7F67A0` (span `0x8368F0`), `0x801750` |
| Skeleton | `skl/skeleton` (the ES03 block, the fathers), `skl/modifier` (the instance's locals `+0x3C`, owners `+0x4C` and their up-to-date flag `+0x64`), `mth/matrix` | `0x635D20`, `0x637F50`, `0x638420`, `SKL_OwnerSet` `0x71A050` (`0x4B0A90`, `0x4B0EE0`) |
| Signals | `EdgeAnimation/AnimationTrackList.h` (the track list's lists), `act/cur_signals` (the component's crossed signals, their drop at the render pass), `act/tree/node_anim` (the gathering, the map, the cuts), the weight and action visitors (`LyN/Actions/Tree/`: `weightsVisit`, `actionVisit`), `act/natives` (`ACT_CurSignalSoundIdGet` 38, `ItemCurGet` 72, `ActionItemsNbGet` 1960, `CurNumSignalsGet` 2328, `CurSignalIdIdGet` 2329, `CurSignalTypeGet` 2330, `CurSignalWeightGet` 2331, `CurSignalFlagsGet` 2334, `CurSignalInvokingActionGet` 2336, `CurSignalSoundIsStopOnOut` 2701, `CurSignalSoundModifierRankGet` 2702, `CurSignalSoundBankGet` 2718); the gamecode's `Rabbids/Puppet/PuppetRagdoll.cpp` | `0x797730`, `0x6E3840`, `0x776E50`, `0x776B00`, `0x776F90`, `0x776D00`, `0x797160`, `0x7971F0`, `0x786D30`, `0x7878D0`, `0x8385F0`, `0x806040`, `0xC9DC70`, `0xCA7124`, `0x7F93F0`, `0x7FAF90`, `0x7F6A30`, `0x7F7BB0`, `0x7F9880`, `0x7F9CD0`, `0x7F9ED0`, `0x7F88F0`, `0x7F8B20`, `0x7F9630`, `0x7F8F70`, `0x10271420`, `0x10275000` |
| Gamecode | `Rabbids/Puppet/PuppetActions.cpp` (the tree, `PlayAction`, `StopAction`, the variation pick, the end callback, the per-frame request, the weights), `Rabbids/Library/MsvcRuntime.h` (the DLL's generator), `HumanPuppetFPS::animationUpdate` / `playAction`, the actor's requests | `0x10275DC0`, `0x10271DE0`, `0x10273710`, `0x10273800`, `0x10272CB0`, `0x10272DA0`, `0x10273880`, `0x1007A8A0`, `0x100F7FD0`, `0x100FA880` |

What the implementation adds to sections 1–5 [V unless marked]:

- **Handles.** The natives take the tree as 0 (the component's, `0x75BAB0`) or an item's tree's address (`ACT_TreeGet`: the action node's item node `+0x3C[item]`, `+0xA8`), and nodes as their addresses (`ACT_NodeAdd` returns the node; a parent is found again by its handle, `0x6E8330`). `ACT_NodeActionNextGet` returns the word unsigned (0xFFFF for none, not −1); `ACT_NodeActionGet` −1 for none; `ACT_ActionExists` checks a slot below 1000 of the component's table. The puppet's node handle starts as `0x00000000FFFFFFFF` (`+0x110` −1, `+0x114` 0).
- **The component.** Its table (`+0x38`, 1000 slots) is its kit's, copied at its (re)init (`0x75B7C0` → `0x75B9C0`), which also takes the object's skeleton modifier of index `mu32_DefaultSkl` (0) when it has an Edge skeleton (`0x75BC00`) and clears the tree. The puppet's init (`0x1007B560` → `0x10072C50` → `0x10263C20` → `0x10275DC0`) then takes the kit (`OBJ_MDFGet` class 15), clears the tree, adds the root action node and makes it the component's current node (`ACT_CurActionNodeSet`). [I] Which of the two inits runs first isn't traced; the engine runs the component's when it enters the world.
- **Caching.** The action's, item's, mix's and blend's total play times are kept while node flag 4 is clear (`DAT_00D33C20` is 1), the mix's weight totals while `0x10000` is; a weight change sets `0x10006`, which goes up the fathers (not out of an item's tree); the factory, a new father and every blend goForward set `0x7FFFFFFE`.
- **The request** (`0x10273880`): `PlayAction` sets a new-request byte (`+0xF4`), so a `PlayAction` of the action already playing sets it on the node again (through its transition: a crossfade with itself); callers must ask only when it changes. Every `PlayAction` steps the DLL's generator (`DAT_1035C010`, 0x2A at start, the base code's 17-bit LCG) in the variation pick (`+0x108` is set by the constructor and by each `PlayAction`), even when there's no variation to pick among. The end callback (`+0x208` / `+0x210`, set by `0x1025BC10`) is called once, with the action and a reason: 0 the action finished or isn't in the kit, 1 `StopAction`, 2 another `PlayAction`. 44 `Weapon_Rush_Begin` loops (loop item 0), so the run behaviour's callback that asks for 53 never runs in the base kit.
- **The speed** the weights use (`+0x264`) is the steering's measured speed (`+0x1FC` of the steering at `+0x304`, the DYN's velocity's length, z included), copied in the after-apply before the footsteps and the IK (`0x10074BF2`): the next frame's weights use it.
- **Edge's arithmetic.** The frame in its set is exact before its rounding (x87): idx = trunc(frame − first), frac = (frame − first) − idx. Between keys, u = (A + frac) / (B + A) with A = idx − f0 and B = f1 − idx as integers; translations and scales k1·u + k0·(1 − u). The slerp's dot is ((y0y1 + x0x1) + z0z1) + w0w1 and its result q1·w1 + q0·(w0·s), the same in the key interpolation and the pose blend; the blend's α is first rescaled by the poses' per-joint weights (both 255 × 1/255 = 1 without weights: α unchanged with an exact reciprocal), and its translations and scales are left·(1 − α) + right·α. The joint matrices normalise the quaternion with rsqrt and a Newton step, (0.5 − r²·len·0.5)·r·c + r·c, len = (w² + y²) + (z² + x²), and compose each row as (y·P.Y + x·P.X) + z·P.Z (+ P.T), which is also the order of the skeleton's own recompute (`0x638420`). The channel lists are mapped to joints by a search that resumes where the last channel of the list was found and restarts at 0 after a miss (`0xC37620`); a list's padding entries index one past the hash table and read the word after it (0 in the shipped files): they go to the spare slot. The SSE estimates are exact in the engine (deviations.md #8).
- **The skeleton.** The job writes each bone's local and owner matrix ([I] the locals: `SKL_OwnerSet` then recomputes the owners from them, which only works if they're the animated ones). `SKL_OwnerSet` stores the bone's local as the matrix times its parent's owner inverted (`0x4B0A90`, an affine inverse by cofactors; `0x4B0EE0`) and marks the owners out of date; the next access recomputes them down the parents (`0x638420`). Without a leaf no job runs and the bones keep what they had, the IK's last set included.

`ZOMBI --headless --anim` exposes the job, leaves, branches and `CamProp1` for comparison with `tools/zombi/animation.py`. The idle, walk, backward-walk and run checks agree within the printed 1e−6 m precision; section 5.5 gives the reference ranges and cycles.

## 8. Open questions

- Decoder/evaluator limits (T15): per-joint weights are implemented (2026-11-11: the two take-in animations that carry them, [census](census.md) 3; `EdgeAnimation/AnimationTrackList.cpp`); bit-packed channels are rejected, and relative/additive blends, user channels, stored poses and command 4 are not implemented, **none of which any shipped animation uses or any tree builder emits** (census.md 3). The original equations and layouts remain in sections 1–2.
- Iron-sight action weights assume the global setting bit `0x1000` is off, which `0x1019CDE0` guarantees for single player, the only mode shipped; the multiplayer branch is unreachable (`PuppetActions::variablesSet`, T15).
- Node types 7, 9, 10 by name; mix modes 1 (lead) and 2; the speed-mix node's play.
- `ACT_KitMerge`'s end (`0x8062D0`): the tree's root is visited (`+0xFF8` vt+4, visitor `0xCADE24`, slot 9 `0x84AC90`) and every action node playing a replaced slot is set to that action again at once (`0x77BE50(number, 4)`). **Mirrored 2026-11-24 (M028; a 2026-11-10 attempt had been reverted):** `Modifier::merge` keeps the visitor's list (every slot taken) and the tree's root takes the visitor (`replacedSlotsVisit`: an action node whose number is in the list is set again with `0x77BE50(number, 4)`, flag 4 meaning no transition and, under a blend father, the blend's share set to 1; then its children). The effect the attempt had (the first-person camera 0.21 m lower for 150 frames in the backpack kneel) does not come back: the kneel's run makes no kit merge at all (counted). The `+0xFD8` bitset and the global's vt+`0x1C` call (`0xDB9258`) are reference counting and are not kept. The weight visitor `0xC9DC70` also runs at the end of `0x77BE50`'s no-transition path and of `0x77B310` (`NodeAction::weightsVisit`).
- ES03 fields `+0x14`, `+0x1C`, `+0x24`–`+0x2C`; EA05 `+0x14`, `+0x30`; the item bytes `+0x10`, `+0x13`; the action byte `+3`.
- The order of the action kit component's (re)init (`0x75B7C0`) and the puppet's init (`0x1007B560`), which builds the tree the former clears; what the job's descriptor (`0x6E3580`) points the locals it writes at (7, The skeleton).
