# Untraced-items audit (2026-11-16)

Read-only audit of every "not traced / not mirrored / not implemented / unverified / inferred" note in `engine/src`, `tools` and the docs, made after the facelift's waves 2c and 2d. The question was whether an important such note was lost in the facelift, and which notes are out of date. Nothing under `engine/src` was changed, built or run; Ghidra was read (the DLL and `ZOMBI.exe`) where an item had to be settled. What changed: this file, 19 new rows in [../open-traces.md](../open-traces.md) (OT-1223 to OT-1241), and one doc line ([../formats/vfx.md](../formats/vfx.md), the table row of the global colour and size).

## 1. Answer

- **Nothing was lost in the facelift.** The marker comments of `engine/src` before wave 1 (commit `a479aec7`) and now were extracted and compared: 706 comment blocks that carry a missing-piece or limit phrase before, 706 now; 6 had no text match and all 6 are still in the tree (rewrapped or re-labelled). The counts of `[I]` markers (1,388), `T###` citations (494), `OT-` citations (20) and `LOG_WARN` calls (199) are identical before and after. The facelift moved and re-wrapped text; it dropped none.
- **The trackers were already near-complete.** [../marker-sweep.md](../marker-sweep.md) (2026-11-13) had swept the same markers against [../open-traces.md](../open-traces.md). What it left without a row were its `N-A` (19 items), `N-B` (6) and `N-C` (1) lists. Those are the real gaps; this audit gave each a verdict, and added rows for the ones still real.
- **Real untracked items: 19 rows, none large.** Three are visible in the game (a dead zombie keeping its rain effects, the aim not starting after a weapon raise, and possibly grab states), the rest are census items or latent gaps. The five that matter most are in section 5.
- **Outdated notes: 8** (6 in code, 1 doc line fixed here, 1 tracker row), section 4.

## 2. What was swept, and the counts

| Source | Raw hits | Distinct items | Result |
|---|---:|---:|---|
| `engine/src`, 2,012 files (1,055 `.cpp`, 844 `.h`, 36 `.mm`...), the phrases of section 6 | 3,878 lines (3,208 carry `[I]`) | 706 comment blocks with a missing-piece or limit phrase | verdicts below |
| `engine/src` `LOG_WARN` / `rt.error` stand-ins (messages that say "isn't implemented / mirrored / supported") | 45 | not de-duplicated | covered by marker-sweep 3.3, [../open-traces.md](../open-traces.md) rows or the census, except the two that became rows (OT-1229, OT-1240) |
| `tools/*.py`, `*.sh` | 70, nearly all "stub" of the emulator goldens | 0 | no untraced note: the stubs are the goldens' design |
| `docs/*.md`, `docs/formats`, `docs/gameplay`, `docs/gpe` (77 docs outside the trackers) | 309 marker lines | 133 lines cite no address, `T###` or `OT-` | the 20 "Open questions" / "Not done" sections read in full: every open item has a row, or is a retail check (c.md) or a field meaning with no consequence (OT-0480, OT-0582) |
| AI function table (`data/abi_map.csv` against `engine/src`) | 377 natives with DLL call sites | 64 without an engine slot | OT-1228 |

Verdicts for the 706 comment blocks (a block is one comment; counts are blocks, not rows):

| Verdict | Blocks | How decided |
|---|---:|---|
| (b) untracked and still real | 22 | read at the code site; the items with a gameplay or data consequence checked in Ghidra; they became OT-1223 to OT-1233 (comment sites) |
| (c) outdated | 6 | contradicted by code that mirrors the thing (section 4) |
| (a) tracked or (d) harmless | 678 | not split: a block is tracked when one of its addresses is in a tracker row or it cites a live `T###` (435 blocks) or one of its identifiers is in a row (49); the 222 that matched neither were all read (the unmatched ones are comments on what the original itself does, telemetry, debug displays, network paths, field meanings with no consequence, or limits tracked by subject without the address) |

**Limit of the automatic test:** it is an upper bound. The 22 blocks of (b) were found by reading the marker-sweep's `N-A` list against the code, and 20 of them matched the automatic test anyway (an address or a `T###` in the same comment that is in some row), so the test cannot be used to prove a comment tracked. The 435 address-matched blocks were therefore not read one by one; about 60 of their addresses were looked up in the trackers and the docs, and every one that had no row is in section 3.

| Area | Blocks | (b) blocks | (c) blocks |
|---|---:|---:|---:|
| `Rabbids/` (gamecode) | 401 | 14 | 5 |
| `LyN/` (engine) | 245 | 8 | 0 |
| `Host/` | 40 | 0 | 1 |
| `Abi/` | 20 | 0 | 0 |

The marker-sweep's own list is settled as: 19 `N-A` items = 4 tracked by an existing row (N-A-15 by OT-0050, N-A-16 by T327 / T333 / T334, N-A-17 by known-bugs #102, N-A-19 by T324 / T331), 1 harmless (N-A-01), 3 outdated (N-A-04, N-A-08, N-A-10), 11 still real (10 rows below); the 6 `N-B` and the 1 `N-C` became rows.

## 3. The untracked items that are still real (new rows)

Every one has an OT row dated 2026-11-16. Size S is about an agent-hour, M a few hours.

| OT | Where (current tree) | The note's text | Why it matters | Verdict and start |
|---|---|---|---|---|
| OT-1223 | `Rabbids/Bunnies/BunnyActor/BunnyActor.cpp:526`, `BunnyActor.h:538-539` | "(the puppet's CharacterVFX: 0x10266250: [I] not mirrored.)" | Every zombie death calls `0x10266250` (the rain's three attached objects destroyed); the engine clears them only at the decay. A zombie killed in rain keeps its rain effects. A (S), Ghidra-verified | `BunnyActor::deathStart` calls `CharacterVFX::rainFxClear` (`CharacterVFX.cpp:191`) |
| OT-1224 | `Rabbids/Behaviours/Player/PlayerArms.cpp:285-294` | "(StartDirect of 0x32, from 0x100EB600: the aim, not mirrored)" | Aim held through a weapon take-out starts the aim in the original (`0x100FB390` sets +8, `0x100F8F40` starts it); ours never does. A (S), Ghidra-verified | mirror both halves |
| OT-1225 | `Rabbids/Entity/ActorDamage.cpp:332`, `Actor.h:318` | "(0x10255AC0, the effects' timers: not mirrored.)" | six timed records at Actor +0x330..+0x344, released at 0; the writers are unknown. A (S) | find the writers first; none means B |
| OT-1226 | `Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h:430-432, :445` | "the weapon puppet's water test (0x10273F90 into +0x6A8), the upgrades' visuals and the game flow's sequence aren't mirrored"; "its exit 0x10053D30 isn't mirrored" | a weapon in water and the holster exit. A (S to M) | diff `0x100502C0`, `0x10053D30` |
| OT-1227 | `Rabbids/Bunnies/BunnyController/BunnyController.cpp:207-229` | "[I] the other four aren't mirrored, nor are their behaviours" | four of five grab transitions have no action; `unmirroredEnter` only logs. A (S, census first) | which grab states the data reaches; zero means B beside OT-0686 |
| OT-1228 | `LyN/AiNative/LibraryLoading.cpp:97` | (no comment: "every slot null") | 64 natives the DLL calls have a null table slot (list in the row); the gamecode does the arithmetic itself, no doc says each DLL caller is mirrored. A (M) | Ghidra xrefs per native |
| OT-1229 | `LyN/Skeleton/Skeleton.cpp:80-83` | "morph targets follow when set, and they aren't read" | no census over every shipped `.skn` (only the player's skeleton checked). B, census | `tools/zombi/skeleton.py` over all `.skn` |
| OT-1230 | `LyN/Objects/GameObject.cpp:273-280`, `GameObject.h:196-202`, `LyN/World/Objects.cpp:1357-1365` | "a hierarchy child's kept local position (+0xC, 0x62F7F0) ... aren't mirrored" | the one caller scales a father-less object. B | leave documented |
| OT-1231 | `Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.cpp:270` | "(OBJ_ZoomSet(object, +0x3C) first: the object's zoom, not mirrored.)" | Ghidra: `0x6D3F00` is `OBJ_ScaleSet(obj, s, s, s)`, `+0x3C` is `m_Debug_Scale` (default 1). B, census of puppets with a value other than 1 | census |
| OT-1232 | `Rabbids/Puppet/Puppet.h:193, :603`, `Weapons/Projectiles/Projectile_SentFromHand.cpp:72`, `Player/PlayableActor/PlayableActor.h:160`, `PlayableActor.cpp:245` | "[I] Its writer isn't traced", "(its destructor, 0x10049880, isn't traced)" | untraced writers of Puppet +0x1F0 and PlayableActor +0xCDC; both read as 0. B | xref pass |
| OT-1233 | `LyN/Actions/Tree/NodeAction.h:49-50`, `LyN/Sound/SLib/Resources/PlayModes.cpp:601-603`, `LyN/Sound/SnlModifier.cpp:689` | "+0xB0 ... isn't mirrored: nothing the engine runs sets it"; "no shipped chain has" flag 0x100 | B | leave documented |
| OT-1234 to OT-1239 | marker-sweep 3.4 `N-B-01` to `N-B-06` | developer features not built, non-box sectors, enemy manager sound instances, online screens, extra micros / surround binds, localizer modes 5 to 7 | each is B with its proof in marker-sweep; now a row each | leave documented |
| OT-1240 | `LyN/Sound/SnlModifier.cpp:687` | `LOG_WARN(".sld version %u: its tail isn't read")` | no written census of the shipped `.sld` versions. B, census | census |
| OT-1241 | `docs/sound_audit/gaps.md` SA-024 (marker-sweep `N-C-01`) | the exe's reverb is XAudio2's own; the engine's is a stand-in | the one retail capture that would tune it. C | retail-checklist |

Checked and not added (no consequence or already tracked): `m_Invert` "isn't read" in `Rabbids/Triggers/TriggerTestGamePad.cpp:27` and `TriggerTestObjects.cpp:405` (the original does not read it either), `Host/Render/Metal/Forward.mm:525` and `RendererImpl.h:534` (OT-0119; the smog blend OT-0143), `LyN/Particles/ParticleSimulation.cpp:662` (OT-0536), `Rabbids/Behaviours/Zombies/ZombiePursuit.cpp:483,159` and `Rabbids/Puppet/PuppetRagdoll.cpp:197,171` (curve-editor markers and debug displays), the `0x102E1280` tracking notes (telemetry, score.md), the weapon and DRC "no reader" fields (T37, T71, T89). N-A-01 (`Rabbids/Entity/ActorDamage.cpp:179`, "slib::ai vt+0x140 ... not mirrored") is harmless: Ghidra shows vtable slot `0xD210F0` of the exe's `slib::ai` (`0xD20FB0` + 0x140) points at `0x41EB70`, a bare `ret`.

## 4. Outdated notes (verdict c) and the patches

Code files are not edited by this audit; the facelift's merge waves rewrite them, so the owner of each file applies the line below. Each patch replaces the quoted text; line numbers are the tree at `13db8bcd`.

| File:line | Says now | Fact | Replace with |
|---|---|---|---|
| `engine/src/Host/Render/Metal/Lights.mm:372` | `g.color[3] = 1.0f;  // shadow distance fade: computed per frame by the engine, not decoded` | `Shadows.mm:157-286` traces the fade (`0x506AC0`) and writes it into `color[3]` each frame | `// the shadow distance fade: Shadows.mm overwrites it each frame (0x506AC0)` |
| `engine/src/Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h:295` | `macro map's (0x102ACCF0: [I] not mirrored)` | `macroMapTravelClose` mirrors `0x102ACCF0` (`DrcManagerApps.cpp:183`) and `close` calls it (`DRCManager.cpp:630-634`) | `macro map's travel close (0x102ACCF0, macroMapTravelClose)` |
| `engine/src/Rabbids/Puppet/Steering.h:77-78` | `[I] climbing's 0x10281FF0 isn't mirrored: the GoTo)` | `climbingGoTo` mirrors it (`Steering.cpp:578`, called at `Steering.cpp:221`) | `climbing's 0x10281FF0 is climbingGoTo)` (fixed in wave 4.10) |
| `engine/src/Rabbids/Puppet/Steering.h:116-116` | `[I] What they drive (0x102824B0's re-rolls) isn't mirrored yet: only the table's cursor moves.` | `tickVariations` (`Steering.cpp:456-482`) runs the five ticks and re-rolls with the gamecode's generator | `0x102824B0's ticks and re-rolls are tickVariations.` (fixed in wave 4.10) |
| `engine/src/Rabbids/Weapons/Projectiles/ProjectileKinds.cpp:44-45` | `[I] that class isn't mirrored yet, docs/gameplay/gore.md 13, package 1` | `SFX_ParticuleAutoDestroy` is mirrored (`Rabbids/Effects/SFX_ParticuleAutoDestroy.h`, used by `Projectile_SentFromHand.cpp:332`); only the trail's `0x1011FDF0(0, 0)` call is not made, and the bullet has no trail template | `the class is mirrored; the 0x1011FDF0(0, 0) call isn't made (the bullet has no trail template)` |
| `engine/src/Rabbids/Bunnies/BunnyActor/BunnyActor.h:538-539` | `[I] Not mirrored: the puppet's effects (0x10266250) and the hanged one's rope (+0xE7A without +0xE8A, 0x10098600)` | `0x10098600` is `playerZombieKilled`, mirrored (`BunnyActor.h:108`, `BunnyActor.cpp:540`); only `0x10266250` is missing (OT-1223) | `[I] Not mirrored: the puppet's effects (0x10266250, OT-1223)` |
| `docs/formats/vfx.md:39` | "their use isn't traced" | the colour multiplies at the draw (`0x492859`), the size scales the generators (`0x4E6D60`); the same file says so at line 122 | **fixed in this commit** |
| `docs/open-traces/a-rendering.md` OT-0165 | row says the use "isn't traced" and asks to fix `vfx.md:39` | the doc line is fixed; the exe readers are named in `ParticleDefinitions.h:264-268` | delete the row and subtract it from the counts in `open-traces.md` (left to the A2 owner so the counts move once) |

Not outdated, though they looked it: `BunnyActor.cpp:526` (the rain clear is still missing), `Actor.h:332` (paf types 0x400 and 0x40000 are OT-0686).

## 5. The five most important items for the user

1. **OT-1223, the rain effects on a dead zombie** (S): visible, Ghidra-confirmed, one call to add.
2. **OT-1224, the aim after a weapon raise** (S): a player input path (aim held through a take-out) that the original handles and ours drops; Ghidra-confirmed.
3. **OT-1227, the other grab states** (S, census first): the only item that could change what a zombie does; the census may turn it into B.
4. **OT-1228, 64 null table slots** (M): not a behaviour difference today, but it is the one place where "the gamecode reaches the engine only through the table" is not true, and no document says so.
5. **OT-1225, the Actor's effect timers** (S): an unknown writer; if one exists it is a timed effect that never ends in ours.

## 6. Method and limits

- **Phrases**: not traced, untraced, not / isn't / aren't implemented, mirrored, transcribed, ported, out of scope, TODO, FIXME, XXX, stub, stand-in, placeholder, unknown, `[I]`, inferred, guess, approximat, not seen, never seen, unverified, not decoded, not built, not reproduced, not modelled, not handled, not supported, not yet, isn't run, not done, untested, not verified, unclear, uncertain, not known.
- **Facelift test**: both trees' comment blocks were extracted per file (a `//` run or a trailing comment), matched across the move by word overlap above 0.6; the six misses were read.
- **Coverage test** (automatic): a block matches when one of its addresses is in a tracker row, when it cites a live `T###`, or when a long identifier of it is in a row. The trackers for this test are the OT files except `d.md`, [../deviations.md](../deviations.md) and [../known-bugs.md](../known-bugs.md). See the limit in section 2.
- **Ghidra**: used for OT-1223, OT-1224, OT-1225, OT-1231 and N-A-01 only; every other verdict is a read of the code and the tracker. No game data was read, no census was run (the rows that need one say so).
- **Not done**: the 133 doc lines without a citation were sampled by section, not read one by one outside the 20 sections named; the Wii U and PS4 docs were not swept.
