# Gore: blood, wounds, heads and limbs

Research for blood and gore: what a hit on a zombie spawns, the blood decals on walls and floors, the wounds painted on the zombie, the head-smash stages and the exploding head, dismemberment, the blood on the camera, the arms and the weapon, the gore sounds, and the Japanese version's switch. The hit itself (the bat, the paf, the damage, the combo meter, the reactions) is [melee.md](melee.md); the zombie is [zombies.md](zombies.md); the particle format is [../formats/vfx.md](../formats/vfx.md). Sections:

1. Summary
2. The pieces: classes, templates, data
3. A hit on a zombie
4. Heads
5. Dismemberment
6. Blood on walls and floors: projected textures
7. Blood on the zombie: material animation channels
8. The player: camera, arms, weapon
9. Sounds
10. Region and options
11. Original bugs
12. What the engine has and lacks
13. Implementation plan
14. Open questions and retail checks

**Conventions** as [zombies.md](zombies.md): `0x10…` the DLL, others the exe; [V] read in code or data, [I] inferred with the reason. `CV+0x…` is a field of the zombie's `rabbids::CharacterVFX` (the effects block at `BaseEnemy_Puppet+0x5D4`), `HR+0x…` of the hit behaviour (melee.md 5.3), `PA+0x…` of the player. Bone names are the zombie skeleton's (`H_M_reg_Skelet.skn`): `Head` `0x07C159A2`, `HeadDeform1` `0x64C9BE01`, `Neck` `0x8023796D`, `Spine` `0x530EC1CB`, `Spine1` `0x8F39FA4E`, `Chin_FACE` `0x864EE6AB`, `LeftArm` / `RightArm` (upper arms) `0xEB830ADA` / `0x6BB3F727`, `LeftForeArm` / `RightForeArm` `0x89B93A80` / `0x7257A1AA`, `LeftUpLeg` / `RightUpLeg` (thighs) `0x176183F0` / `0x757F1291`, `LeftLeg` / `RightLeg` (shins) `0x060DF401` / `0x863D09FC`.

## 1. Summary

- **Nearly all of it is gamecode** driving data: one class, `rabbids::CharacterVFX`, holds a zombie's effect templates and runs its gore; `rabbids::SFXManager` picks the impact effects on the environment; `rabbids::SFX_ParticuleAutoDestroy` is the AI of every effect object (a duplicated template: particles, sometimes a mesh, sometimes a projected texture), which destroys it when done. The templates live in the kit worlds `_kit_VFX_weapons` (`06D02352`) and `_kit_VFX_characters` (`06D02497`) [V].
- **A bat hit on a zombie** ([V] `0x10260650`, `0x10267A00`, `0x102657C0`): two `VFX_Blood_Zombies_CricketBat` particle bursts at the hit (the zombie's hit table lists the bat twice), a blood wound projected on the head's skin material, and, when the reaction animates, a ray 5 m along the hit's direction that puts a 1 m blood splatter (`VFX_Blood_Splatter_03_DA`) on the wall or floor behind, for 22.5 s plus a 3 s fade.
- **Heads**: the first animated head hit on a living zombie blows the top of the skull off (`HeadDeform1` shrunk to 1 %, a half-head mesh and blood on `Head`); the killing head hit takes the head off (`Head` shrunk, a neck stump mesh and a blood spurt on `Neck`, the zombie's voice stopped). The bat always marks the head (melee.md 5.1), so **every bat fight goes: half head on the first animated hit, head off at the kill**. The finishing blow smashes the head the same way (`HeadBreak`). Hats fly off on the first head hit.
- **Dismemberment** exists: a heavy hit (combo level 3) on a forearm or a shin cuts it (the bone shrunk to 1 %, a stump mesh with bones and flesh, half the time a dangling flesh "pendulum" on physics); explosions cut random limbs; the bear trap tears off a shin. The bat never cuts limbs (it always hits the head).
- **Decals on walls and floors** are projected textures: an effect object asks the exe's `K3D_TextureProjectorManager` (the gamecode's `Interface`) for a projector. Weapon impacts keep theirs until 19 newer impacts have been made (a cap of 20 counting the new one); the zombie's blood splash lasts its 22 s.
- **Blood on the zombie** is material animation: the outfit materials carry a library of inactive layers (rain, putrefaction, burning, blood light, blood heavy…), switched on by channel; a wound adds one of four projection slots to the "blood light" (or, on a heavy hit, "blood heavy") projector layer, a radial gradient over a dark red foam texture. Decay switches the putrefaction channel on. Bullet holes are queued but the exe's `MATANIM_AddHole` is empty on PC, and the zombies have holes off anyway.
- **The player**: a headshot kill or a bat hit within 2 m (`m_Headshot_ProjectionDistance`) puts blood on the camera (`VFX_Zombies_Generic_BloodOnCam` 0.15 m in front), and restarts the blood layer of the first-person arms and of the weapon in hand, which fades by its own curve. The bite puts blood at the player's neck.
- **No gore option, no regional cut on PC**: a "Japan version" flag swaps the gore templates for tamer `_JAPAN` ones and drops the flesh pendulums, but it's set only for territory 2, which the PC boot environment never reports [V].
- **Two features never show in the original**: the blood pool under a body (`m_BloodPuddle_SFXTemplate`, its trigger is never armed) and the blood mouth's periodic spurt (`m_BloodMouthSpread_SFXTemplate`, never spawned). Reproduce both as absent (11).

## 2. The pieces

### 2.1 Classes [V]

| Class | Hash, size | Registration / constructor | Role |
|---|---|---|---|
| `rabbids::CharacterVFX` | `0xDCF126E8`, `0x35C` | `0x1026BB30` / `0x10264C00` | a zombie's effects; `BaseEnemy_Puppet+0x5D4` (zombies.md 7.1) |
| `rabbids::HitEntry` | `0xF54C690A`, `0x28` | `0x1026C9B0` | one weapon type's hit effect (`m_Hit_SFXTemplates`) |
| `rabbids::Dismemberment` | `0xAC1FF0F9`, `0x18` | `0x1026C810` | one stump or pendulum (`m_Dismemberment_Templates`) |
| `rabbids::SFX_ParticuleAutoDestroy` | `0x2EB5C458` | `0x10120670` / `0x1011F7A0` (vtable `0x1032BEE8`) | the AI of an effect object |
| `rabbids::ProjectedTexture` | `0x2C4DD6B3`, `0x20` | `0x10120500` | an effect's decal |
| `rabbids::SFXManager` | `0x5CDB4C07` | `0x1028F060` | the impact effects by weapon and game material (`Mng_SFX.obj` `F6000B8D`, the AI manager's `+0x4C`) |

**`CharacterVFX`'s fields** (offsets in the block): `m_VisualId_Normal` +0, `m_VisualId_Skeleton` +4, `m_MatAnimId_Default / _Electrified / _Burning / _Decay_Normal / _Decay_Ashes / _Decay_HeadShot` +8..+0x1C, `m_BoneId_Default` +0x20, `m_BoneId_TeslaPlug` +0x24, `m_BoneId_Head` +0x28, **`m_bCanGetHoles` +0x2C**, **`m_bCanGetDismembered` +0x2D**, **`m_Hit_SFXTemplates` +0x30**, the special zombies' and burning / electrocution templates +0x40..+0xA8, **`m_Headshot_SFXTemplate` +0xB0 (`_JAPAN` +0xB8), `m_HalfHeadshot_SFXTemplate` +0xC0 (+0xC8), `m_Headshot_Bloodspurt_SFXTemplate` +0xD0, `m_Exploded_SFXTemplate` +0xD8, `m_BloodSplash_SFXTemplate` +0xE0, `m_BloodPuddle_SFXTemplate` +0xE8, `m_BloodMouth_SFXTemplate` +0xF0, `m_BloodMouth_BoneId` +0xF8, `m_BloodMouthSpread_SFXTemplate` +0xFC, `_TimerMin / Max` +0x104 / +0x108, `m_Normal_Decay_SFXTemplate` +0x10C, `m_Dismemberment_Templates` +0x114, `m_Pendulum_Probability` +0x124, `m_FinishHim_SFXTemplate` +0x128 (+0x130), `m_TrapBloodSplash_SFXTemplate` +0x138**, the rain, jammer and water curtains +0x140..+0x18C, **`m_ProjectedTexture` +0x194** (the wound textures). `HitEntry`: `Weapon` +0 (the weapon type, melee.md 2.2), `SFXTemplate` +4, `SFXTemplate_Fire` +0xC, `SFXTemplate_Armored` +0x14, `RandomRotateSFX` +0x1C, `HoleSizeMin / Max` +0x20 / +0x24. `Dismemberment`: `SFXTemplate` +0, `SFXTemplate_JAPAN` +8, `bLeftLeg` +0x10, `bRightLeg` +0x11, `bLeftArm` +0x12, `bRightArm` +0x13, `bPendulum` +0x14.

Life cycle: the `BaseEnemy_Puppet` constructor (`0x100CDD80`) constructs it (`0x10264C00`, which **takes one draw of the gamecode's random table**: `CV+0x33C = (table + 1) × 0.4`, the first period of the rain's check, `0x1026AF90` ([zombie_types.md](zombie_types.md) 12.4)); its init `0x1026B410` keeps the puppet (`CV+0x358`), its object, skeleton and table (`+0x1A4`, `+0x1A8`, `+0x1AC`); `0x10269930(start)` clears it (every effect destroyed, the sets emptied, the channels off) and with "start" shows `m_VisualId_Normal`, enables it (`CV+0x1C1`) and starts the blood mouth (4.5): the puppet's init (`0x1008E180`) calls it with 1 through its vt+`0x18C` (`0x1008D920` → `0x100D01A0`), the destroy callback (`0x100866D0`) and `0x10262D50` with 0; every frame the puppet's after-physics callback (`0x100867A0`, zombies.md 2.3) runs its update `0x1026AC20` (the queued holes, the decay's end, **the cut bones' shrink**, the burning arms, the blood mouth's timer, the puddle test, the rain and water curtains, the special zombies' parts: [zombie_types.md](zombie_types.md) 5, 7, 8, 9, 12). `CV+0x1C1` (enabled) and `CV+0x1BE` (decaying) gate every effect.

### 2.2 The zombie's values (`Fixed_Part_Puppet_AI.reflx` `38D0262C` over `rabbids_BunnyPuppet.rflxi` `46D025FA`) [V data]

| Field | Value |
|---|---|
| `m_bCanGetHoles` / `m_bCanGetDismembered` | **0** / 1 (class default) |
| `m_BoneId_Default` / `_Head` / `m_BloodMouth_BoneId` | `Spine1` / `Head` / `Chin_FACE` |
| `m_Headshot_SFXTemplate` | `VFX_Blood_Zombies_HeadShot.obj` (`06D00024`: particles + `VFX_Blood_Zombies_PieceOfHead.vii`) |
| `m_HalfHeadshot_SFXTemplate` | `VFX_Blood_Zombies_HalfHeadShot.obj` (`5800ADB8`: particles + a half-head mesh) |
| `m_Headshot_Bloodspurt_SFXTemplate` | `VFX_Blood_Zombies_BloodSpurt.obj` (`4BD03AEB`) |
| `m_FinishHim_SFXTemplate` | `VFX_Blood_Zombies_HeadBreak.obj` (`58008F30`: particles + a mesh) |
| `m_Exploded_SFXTemplate` | `VFX_Blood_Zombies_Smash.obj` |
| `m_BloodSplash_SFXTemplate` | `VFX_Zombies_Generic_BloodSplash.obj` (`8AD00EAD`: no particles, a projected texture, 6) |
| `m_BloodPuddle_SFXTemplate` | `VFX_Zombies_Generic_BloodDeadZombi.obj` (never spawned, 11) |
| `m_BloodMouth_SFXTemplate` / `Spread` | `VFX_Zombies_Generic_BloodMouth.obj` (`Blood_MouthLeak`) / `…_BloodMouthSpread.obj` (never spawned); timers 10–30 s |
| `m_Normal_Decay_SFXTemplate` | `VFX_Zombies_Generic_Desintegration.obj` |
| `m_TrapBloodSplash_SFXTemplate` | `VFX_Blood_Zombies_BearTrap.obj` (particles + a 1.4 m splatter decal) |
| `m_Pendulum_Probability` | 0.5 (class default) |
| `m_ProjectedTexture` | [`VFX_Gradient_Radial_02_DA.tex` `06D002B9`] (each element an `ai::TextureRef`, the key its `m_key`) |
| the `_JAPAN` templates | `VFX_Blood_Zombies_HeadShot_Japan`, `…HalfHeadShot_Japan`, `…HeadBreak_Japan`, the four `…Shot_Japan` limbs |

`m_Hit_SFXTemplates` (19 entries; holes are off for zombies, so the hole sizes don't matter):

| Weapon type | `SFXTemplate` (armoured: `VFX_Impact_ArmorZombies_HandGun` for all but 9) | Rotate | Hole |
|---|---|---|---|
| 1, 13, 14 | `VFX_Blood_Zombies_HandGun` | 1 | 0.3–0.5 (1) |
| 2, 15, 16 | `VFX_Blood_Zombies_ShotGun` | 1 | 0.6–0.8 (2) |
| 4 | `VFX_Blood_Zombies_Crossbow` | 1 | |
| 5 | `VFX_Blood_Zombies_MachineGun` | 0 | 0.1–0.25 |
| **6 (twice)** | **`VFX_Blood_Zombies_CricketBat`** (`580083B7`: `Blood_CricketBat_Drops`, `Drops2`, `Splash`, `Splash2`, `Splash3`) | 1 | |
| 8 | `VFX_Blood_Zombies_Pick` | 1 | |
| 9 | `VFX_Impact_Generic_Footkick` | 0 | |
| 10 | `VFX_Blood_Zombies_Turret` | 0 | 0.5–0.7 |
| 11, 12, 19, 20 | `VFX_Blood_Zombies_AutomaticWeapon` | 1 | |
| 17, 18 | `VFX_Blood_Zombies_Sniper` | 1 | |

`m_Dismemberment_Templates` (10): one stump per limb (`VFX_Blood_Zombies_LegLeftShot`, `LegRightShot`, `ArmLeftShot`, `ArmRightShot`, each `Blood_BodyPartShot_*` particles + a `…ShotBones.vii` and a `…ShotFlesh.vii` mesh, with its `_Japan` twin), and six pendulums (`VFX_Flesh_Pendulum1..3` for either arm, `4..6` for either leg: a skinned flesh strip with its own skeleton and `.mtn`, no Japanese twin).

The zombie actor's (`Zombie_Actor.reflx` over `rabbids_BunnyActor.rflxi`): `m_Damage_HeadshotMultiplier` 3, `m_Damage_HeadshotRemoveHeadProba` 1 (no reader found [I]), `m_DamageExplosion_EjectionThreshold` 150..250, `m_DamageExplosion_DismemberedLimbThreshold` 50..200, `m_DeathDuration` 6, `m_DecayDuration` 5.

### 2.3 Effect objects: `SFX_ParticuleAutoDestroy` [V]

Fields: `m_TimeToStart` +0x30, `m_LifeTime` +0x34, `m_DecayTime` +0x38, `m_SfxType` +0x3C, **`m_ProjectedTexture` +0x40** (`m_Debug` +0, `m_texture` +4, `m_scaleMin` +8, `m_scaleMax` +0xC, `m_zDepth` +0x10, `m_offsetLocal` +0x14), `m_CanBeDestroyed` +0x60, `m_DestroyAfterLife` +0x64. Class defaults (`46D02661`): start 0.5 s, life 0, decay 0, type −1, scale 0.8–2, depth 10, offset (0, 0, 0.1), can be destroyed 1, destroy after life 1.

- **Init** (`0x10120470`, vt+`0x14`): `+0x65` cleared, and `BeforeDestroy_CB` (`0x1011F6E0` → `0x1011FDC0`, the projector released at once) hooked on its own AI modifier with id `0xDFFFF` (`0x1000B280`), which the object's deletion runs (`0x6311A0` → `0x630940`). Its reset (vt+`0x10`) is empty; the constructor leaves the state at 5 and the sub-effects' flag `+0xEC` at 1.
- **Start** (`0x1011FF80`, its vt+`0x18`): its particle systems listed (`OBJ_MdfCountGetByType(obj, 10)`, `OBJ_MDFGet`); `m_SfxType` ≠ −1 plays a sound of its kit (100 → item `0x1E`, 101 → `0x1F`, else 0) through its sound helper (`+0x68`), which it only gives its object's kits at the start's end (`0x10039B30`), so on a fresh copy nothing plays (known-bugs.md #62); a projected texture when `m_texture` is set (6.1); state 4 with the timer at `m_TimeToStart` (at least 0), or straight to 1 (ending) with neither particles nor a projector.
- **Update** (`0x1011FB40`, vt+`0x48` from AIRoot's `0x10251910`; vt+`0x4C` and `+0x50` are empty): state 5: `OBJ_ControlApplySet(obj, 0)` and nothing else; the timer falls by dt (not below 0); 4 → 3 when it's 0 (timer = `m_LifeTime`); in 3, when `m_CanBeDestroyed`: with a life (> 0) nothing until its timer is out, then every listed system stopped (`0x1011FDF0(1, 1)`); without one at once; then once every system is dead (`PAR_AreAllSubFXDead`) → 2 (timer = `m_DecayTime`); in 2 at 0 → 1, else the projector's alpha follows the timer (`Interface` vt+`0x28`(handle, timer / decay)); **but** with `m_DestroyAfterLife` 0 and the SFX manager's `m_DecalImpact_DestroyAfterMaxDisplay` set, the decay holds at its start until the manager retires it (`+0x65`, 6.2); 1 (in the same update): the projector released (vt+`0x10`(handle, 0)), the object destroyed when it's a duplicate (`OBJ_DestroyRequest`), state 0. So with no life and no decay, 3 → 2 → 1 → 0 in one update, the frame after the last system's death.
- `0x1011FDF0(canBeDestroyed, stop)` sets `m_CanBeDestroyed` and with "stop" every listed system's sub-systems (`MDF_Geti` 0x32) get `MDF_Seti(0x3D, i, 0)` (each call stops them all, [../formats/vfx.md](../formats/vfx.md), Systems on run-time objects); `0x1011FE80(on)` (when it changes `+0xEC`) sets every sub-system of every PAR modifier emitting or not (`PAR_SubFX_Seti(MDF_Geti(0x33, i), 0x3A, 0x3A, on)`); `0x1011FDC0` releases the projector at once (vt+`0x10`(handle, 1)).

**Spawning one** (the Puppet's `0x102728D0(template, bone, matrix, canBeDestroyed)`): nothing unless the template's reference is loaded (`+8` > 0, `+4` its object); `OBJ_Duplicate` of the template; its `SFX_ParticuleAutoDestroy` (`0x1003E560`) given `m_CanBeDestroyed` = the argument (`0x1011FDF0(arg, 0)`); the place `matrix`, or the puppet's object's matrix without one; without a bone the copy is set there; with one, set there and linked to the puppet's table on that bone (`TBL_LinkCreate` + `TBL_LinkOffsetSet`) with the offset the matrix relative to the bone (`SKL_GlobalGet`, inverted by `0x1005F560`, then `0x10012790`: matrix × inverse(bone)), or without a matrix the frame `0x102FF6F0` makes of the sight (0, 1, 0) and the banking (1, 0, 0) (X (0, 0, −1), Y (0, 1, 0), Z (1, 0, 0): the effect's Z along the bone's X axis, not the identity), so it follows the bone; applied, then rendered; every `.mtn` of it activated (`physics::Interface` vt+`0x2C` → vt+`0x40`: the pendulums' and debris' bodies); returns its reference (`OBJ_ObjRefGet`). The impacts on the environment use `0x1028E430` instead (6.2).

## 3. A hit on a zombie

### 3.1 Where the gore sits in the hit's enter (`0x10260650`, melee.md 5.3) [V]

After the damage is applied and the combo meter has graded the hit (`level` 1–3, `animate` `HR+0x8C`), with `dead` = health 0 now, `headshot` = the bone is `Head`, `armour` = the armour took it (`HR+0x89`):

```
dead and level 2: level = 1 or 3, one LCG draw (rand % 2)                        // 0x102609F6
killedByHeadshot = dead and headshot and not armour
gore = not armour and (killedByHeadshot or (level 3 and bone != Spine) or (headshot and animate))
(dead and headshot or type & 0x100000) and not armour and the attacker is a player (Entity +0x54 == 0x15)
    within its m_Headshot_ProjectionDistance (2 m, 3D, the objects): the player's blood (8.1)   // 0x100DC660
a crossbow (weapon type 4): its bolt, the sender, linked to the hit bone and listed (0x10269250, CV+0x2C0)
if gore:
    part = bone; on a headshot: part = HeadDeform1 unless dead; the hat knocked off (the puppet's 0x1008CA20, 4.3)
    not a doctor zombie (A+0xD2E, ZombiTunning m_bIsDoctor) or not a headshot:
        weapon type 4: the part noted (CV+0x2D4 set), nothing cut
        else, unless the part is already cut (an explosion cuts again): CUT(part) (5.1), then the zombie's
             sound 0x32 Zmb_Gen_Sfx_Hit_Dismember, 0x35 Zmb_Gen_Sfx_Hit_Scalp_Off for a headshot
the reaction (actor vt+0x140, 0x10096850: its generic action and sound, 9)
killedByHeadshot: SPLASH(pos, dir, tilted) (3.4); the voice cut (the puppet's 0x10274FB0(0): its voice stopped, item 0x52 never plays, 4.2)
else unless weapon type 9 (the push):
    the melee weapons' stance work (the reaction's)
    damage != 0, weapon type != -1, not (already dead and weapon type 10):
        HIT_SFX(pos, dir, damage, type, weapon type, level, bone, armour) (3.2)
        not armour and animate: SPLASH(pos, dir, tilted)
```

Crossbow insertion (`0x10269250`) uses the neck origin directly for `Neck`; other bones blend
the projected hit with the bone's horizon. With the reaction's gore flag, `0x102696BF–0x10269771`
reads the first three floats of `SKL_LocalGet` (the local X axis), transforms them by the bone's
global rotation and subtracts 0.23 times that direction before calculating the link offset.
These are rotation components, not the local translation. `crossbow_head_attachment` checks a
real lethal headshot through corpse settling; `crossbow_head_corpse` captures its placement.
The intermittent live report of an absent bolt still needs comparison at the affected corpse.

`CUT`, `HIT_SFX` and `SPLASH` are `CharacterVFX` methods on the enemy puppet's `+0x5D4` (`0x102663C0`, `0x10267A00`, `0x102657C0`). Corrections for [melee.md](melee.md) 5.3 and 8: `0x10267A00` is this hit effect (particles, hole, wound), not "the impulse and ragdoll"; within it `0x10267F70` is the hole (empty on PC, 7.3), not a wound decal, and `0x10271400` hands the wound to the `Shape_Manager` (every hit on a mapped bone, channel `0xF` for a heavy one), not a bone impulse. Two other hit-family enters call them too: `0x10261630` (`SPLASH` at the zombie's own position along −dir, untilted, when it kills) and `0x10261830` (`HIT_SFX` with level 1 and `Spine`) [V; which behaviours they enter is the hit reactions' work].

### 3.2 The hit effect, `0x10267A00` [V]

```
not decaying, enabled
for every HitEntry whose Weapon == the weapon type (no break: the bat's two entries both play):
    t = SFXTemplate; type & 0x200 (fire): SFXTemplate_Fire; armour: SFXTemplate_Armored
    t set: up = (0, 0, 1); RandomRotateSFX: up turned about the hit's direction by MTH_FloatRand(0, 2π)
           (the engine's random table); frame Z = the direction, Y = up (0x102FF9F0); at the hit position;
           spawned (0x102728D0, no bone, can be destroyed) and kept in CV+0x2A0's list
    size = HoleSizeMin + LCG × (HoleSizeMax − HoleSizeMin)          // a gamecode LCG draw for every entry
    size > 0: a hole (0x10267F70: only with m_bCanGetHoles; queued, then MATANIM_AddHole, empty on PC: 7.3)
the wound, by bone:  Head → region 1, s = 0.1 + LCG × 0.1
                     Spine → region 4, s = 0.2 + LCG × 0.1          (0x10116070)
                     LeftForeArm, RightForeArm → region 4, s = 0.1 + LCG × 0.1
                     LeftLeg, RightLeg → region 2, s = 0.15 + LCG × 0.1
                     any other bone: nothing
    the bone's world position and rank (SKL_GlobalTranslationGet, SKL_RankByChannelGet)
    descriptor (0x1011F710): texture = m_ProjectedTexture[LCG % count], position = the bone's, direction = the
        hit's, half-extents 0.4 s, roll = LCG × 2π − π, far 1, near −1   (draw order: s, roll, texture)
    the Shape_Manager's channel 0xE (0xF when level == 3), region: MATANIM_AddProjDesc (7.2)
```

So a bat hit, with its two entries, draws the engine's random table twice and the gamecode's LCG five times (two hole sizes, then size, roll and texture). The wound sits on the hit **bone**, not the hit point: the bat's always on `Head`.

### 3.3 What the bat's hit looks like

`VFX_Blood_Zombies_CricketBat` (`.par` `580083B5`, its AI the class defaults: the particles start with the object, which is destroyed once they're all dead and its 0.5 s start timer is out), twice, at the swept capsule's hit point, its Z along the paf's direction (the player's sight, melee.md 5.1 [I]) with a random roll; a wound on the head (a radial gradient 0.08–0.16 m across, 7.2). Each bat hit within 2 m also bloodies the camera, the arms and the bat (8.1). On a wall, the bat's own impact (6.2).

### 3.4 The blood splash behind, `0x102657C0(pos, dir, tilted)` [V]

```
not decaying, enabled, m_BloodSplash_SFXTemplate set
v = −dir; tilted: v = blend(v, (0, 0, 1), 0.25) (0x103006B0)
ray from pos over −5·v (5 m along the hit's direction, tilted down), physics::Interface ray, the zombie's
    object ignored, world 0, one hit (vt+0x84(0, world, ray, 1, params))
a hit: frame Z = v, Y = (0, 1, 0), at the hit point → m_BloodSplash_SFXTemplate spawned, kept in CV+0x2B0's list
```

`VFX_Zombies_Generic_BloodSplash` is only a projected texture: `VFX_Blood_Splatter_03_DA`, scale 0.9–1.1, depth 0.85, offset (0, 0, 3), life 22 s, decay 3 s, destroyed after its life (class default). Its list is destroyed with the zombie's decay (7.4), so a splash lasts 22.5 s + a 3 s fade, or less if the body decays first.

## 4. Heads

### 4.1 The stages [V]

`CUT(part)` (5.1) maps `HeadDeform1` → the half head and `Head` → the head off:

| Stage | When (3.1) | `CUT` | Shown |
|---|---|---|---|
| **Half head** | `gore` on a living zombie's head: a head hit that animates (or a level-3 one) | `HeadDeform1` shrunk to 1 % (4.4); `0x102678D0(Head)` | `m_HalfHeadshot_SFXTemplate` on `Head` (`CV+0x25C`; `_JAPAN` with the flag); hats off |
| **Head off** | `gore` with the zombie dead: the killing head hit | `Head` shrunk; its ragdoll body 6 disabled; `0x10267940(Neck)` | the blood mouth stopped; the half head's effect removed; `m_Headshot_SFXTemplate` (`PieceOfHead`, the neck stump) and `m_Headshot_Bloodspurt_SFXTemplate` on `Neck` (`CV+0x254`, `+0x258`); the voice cut (4.2); the wall splash (3.4) |
| **Head smash** | the finishing blow (4.2) | `Head`, as above | the head off's effects, and `m_FinishHim_SFXTemplate` (`HeadBreak`) on `Neck` |

Each stage plays once (`CV+0x1BA`, `+0x1B9`, `+0x1BB`). The stage's effects are spawned with "can be destroyed" 0, so the meshes and spurts stay on the corpse until its decay or the clear (`0x10269930`) destroys them. A headshot that doesn't animate (within the combo's no-animation timer), isn't heavy and doesn't kill cuts nothing. `m_Damage_HeadshotRemoveHeadProba` (1 for zombies) has no reader [I: no access to `Actor+0x1C4` as a float in the Actor's or the zombie's code].

The scripts' `Exec_DoHeadShot` (`0x1023CAE0`, on a spawner's zombie) starts its hit behaviour 7 with a paf made by `0x102626A0(1, 2000, 10, …)` [I: the arguments' meaning], so a scripted headshot takes the same path.

**The bat** marks every hit as a head hit (type `0x100032`, melee.md 5.1), and the first hit always animates (the combo's first grade): the first hit takes the top of the skull off, the kill (the sixth, or a critical) takes the head off. Firearms do the same on head hits; a non-head hit never touches the head.

The zombie head meshes are skinned to `HeadDeform1` (every `ChGen_Nak_Z_*` head `.geo` holds its hash [V: byte search]), so shrinking it collapses the vertices it carries; `VFX_Blood_Zombies_HalfHeadSHot.PC.geo`, `…PieceOfHead.PC.geo` and the limbs' `…Shot*` meshes aren't skinned [V: no bone hashes] and ride the bone through the table link.

### 4.2 The finishing blow's kill

The zombie puppet's vt+`0x5C` is `0x100861D0` [V: vtable `0x10323A38`]: with 1, the pad's rumble (`0x102BE6B0`, 1.0 for 0.3 s), `CUT(Head)` and `0x10267630` (`m_FinishHim_SFXTemplate`, or `_JAPAN`, on `Neck`, oriented by the neck's horizon). The Puppet's signal read (`0x10271420`) calls vt+`0x5C` with each list-**5000** signal's id and vt+`0x58` with each list-**4000** one's, so the finishing animation's signal can do it; melee.md 6 has behaviour `0x53` calling vt+`0x5C(1)` past ratio 0.3 itself. Correction for melee.md 6: this is the head smash of the kill; the health's part isn't traced.

The headshot kill also silences the zombie: the puppet's `0x10274FB0(0)` clears its voice flag (`+0x1C8`), stops its own list (`+0x1B4`) and asks for item `0x52` (`Zmb_Bsc_Gen_Vox_HIT_HeadExplo_CUTTER`, priority 255) in that list, which `0x10274E90` refuses: it plays only with the flag set or into another list. So the item never plays, and the zombie just goes quiet (known-bugs.md #79) [V: the disassembly, `0x10274FB9`, `0x10274E97`..`0x10274EAB`].

### 4.3 Hats

On the first `gore` headshot the puppet's `0x1008CA20` (once, `P+0xACA`) duplicates the outfit's hat (body part `0x40` of the `Shape_Manager`, `TBL_DuplicateShapeObj`) where it's worn, as a physics object (its `.mtn`'s dynamic body) pushed at the hit's point along the hit's direction raised by 1.5 up, × `m_HatEjection_ImpulsionFactor` (`P+0xA4C`, 20), its collisions with the zombie's own bodies switched off, and hides the worn one [V; mirrored: `Bunnies/BunnyPuppet/BunnyPuppet.cpp`, the details in [zombie_types.md](zombie_types.md) 4.4, where the armored zombie's helmet goes the same way with a sound]. The thrown hat stays in the level. Its contact sounds are its `.mtn`'s, MOTION's.

### 4.4 The cut bones

The update shrinks every bone in the cut set (`CV+0x2CC`) each frame (`0x10266F00`): `SKL_LocalGet`, the rotation rows scaled by 0.01 (translation kept), `SKL_LocalSet`. The children follow, so the whole limb or head collapses into the joint [V]. Tests on the set: `0x10266D00(bone)` cut?, `0x10266DA0` the head's on (the look-at `0x100CF1F0` skips a cut head), `0x10266E60` a shin cut.

### 4.5 The blood mouth

Every zombie drools: the start (the puppet's init, 2.1) spawns `m_BloodMouth_SFXTemplate` on `Chin_FACE` (`0x10265430`, `CV+0x264`; not when the head's cut) and draws a 10–30 s timer from the gamecode's table; the update counts it down and then counts a 1 s "spread" (`0x10265540`, a new table draw each time), toggling `CV+0x268`, which is never made (11). The death's enter (`0x10262980`) and the head-off stop it. `VFX_Zombies_Generic_BloodMouth.obj` is a `.par` alone, without an AI: its one element starts on its own (flag 4, 30 particles a second, no end), linked to `Chin_FACE`, until the clear destroys it [V data; the engine's drool emits so].

## 5. Dismemberment

### 5.1 `CUT(part)`, `0x102663C0` [V]

```
only with m_bCanGetDismembered, and the part not cut yet
part → (stump bone, ragdoll body):  RightLeg → (RightUpLeg, 4)     LeftLeg → (LeftUpLeg, 3)
                                    LeftForeArm → (LeftArm, 8)     RightForeArm → (RightArm, 10)
                                    Head → (Neck, 6)               HeadDeform1 → (Head, none)
other parts: nothing
the part added to the cut set (CV+0x2CC; shrunk every frame, 4.4)
the ragdoll's body disabled (the puppet's MTN 1, Fixed_Part_skeleton.mtn: physics vt+0x2C → vt+0x28(body) → vt+0xDC(0))
Head: the head off (4.1)       HeadDeform1: the half head (4.1)
a limb:
    the objects stuck on that bone (CV+0x2C0: crossbow bolts) unlinked and dropped to the floor (0x10268F70)
    frame = the stump bone's global matrix (SKL_GlobalGet), the part's position
    candidates: every Dismemberment entry flagged for this limb (LeftLeg ↔ bLeftLeg, …), pendulum or not
        (Japan: a non-pendulum entry's SFXTemplate_JAPAN)
    a random stump among them (0x10046D90: the LCG) spawned on the stump bone, kept
    not Japan, a pendulum among them and a table draw <= m_Pendulum_Probability (0.5):
        a random pendulum (the LCG) spawned on the stump bone
```

So the forearm and the shin are lost, and the stump (`…ShotBones` and `…ShotFlesh` meshes with the `Blood_BodyPartShot_*` particles: a splash, a spray, drops and blood on the floor) hangs on the upper arm or the thigh, half the time with a flesh strip swinging on its own physics.

### 5.2 What cuts limbs [V]

- **A heavy hit** (combo level 3: dead, more than 120 damage, or the third grade, melee.md 5.3) on a forearm or a shin, not armoured (3.1). Firearms only: the bat always hits the head.
- **Explosions** (type bit `0x1000`, `0x10260650`): `0x10254A90` takes `round(damage / random(m_DamageExplosion_DismemberedLimbThresholdMin..Max))` limbs (a table draw), `0x102673F0` spawns `m_Exploded_SFXTemplate` on `Spine1` and cuts that many random limbs among the two forearms and the two shins (plus the head when more than two), each pick an LCG draw. `0x10254B90` decides the ejection. (Mirrored with [zombie_types.md](zombie_types.md)'s package 4: once per body (`CV+0x1BC`, its effect `+0x270` let go by the clear), not decaying; the bone the hit takes is the first limb cut, a forearm replaced by the next cut, a leg by the head.)
- **The bear trap**: the brain's wolf-trap state `0x16` (one of its callbacks, `0x100B6A20`, registered with it at `0x100B1A9D` [I: which of the state's callbacks it is]) does `CUT(RightLeg)`; the trap's blood is `m_TrapBloodSplash_SFXTemplate` (`0x1026ABA0`, from the trap behaviour `0x100A12A0`).
- **Crossbow bolts** (weapon type 4) never cut: they note the bone (`CV+0x2D4`).

### 5.3 A zombie without a shin [V]

`0x10266E60` (a shin cut) changes the movement step's soft collision (`0x1008DA80`, `P+0x2B2`), the navlink types the zombie's paths may use (BunnyActor vt+`0xF0` `0x10097450`: 9), the link-crossing actions (`0x10097020`) and the scripted phases' moves (`0x100ADA60`). The leg fall and the crawl themselves are the hit reactions' (melee.md 5.3). All four read the effects' cut set since 2026-10-07: the zombie gets up as a crawler and crawls for good ([zombies.md](zombies.md) 6.6, regression case `zombie_crawl_shin`).

## 6. Blood on walls and floors: projected textures

### 6.1 The effect's projector

`SFX_ParticuleAutoDestroy`'s start (`0x1011FF80`) [V], with `m_texture` set, fills a 0x88-byte descriptor (constructor `0x1011F710`, the exe's `0x523560`) and hands it to the exe's projector manager (the DLL's `Interface` global `0x1039A0B4`, vt+`0xC`), keeping the handle at `+0xE8` (−1 none):

```
size = m_scaleMin + LCG × (m_scaleMax − m_scaleMin)            // one gamecode LCG draw: the full width and height
L = |m_offsetLocal|, p = the object's position
dir = −(the object's Z axis), kept at +0xD4 (a direction already at +0xD4: origin raised by L on z instead)
desc: texture m_texture; origin p − dir·L; direction p − origin; width = height = size;
      roll = LCG × 2π − π (one draw); far = m_zDepth + 2 · m_offsetLocal.z; near 0.05; alpha 1; depth fade 0.5;
      lifetime 0; fade time 2
```

So the projector stands `|offset|` back from the object along its −Z and shoots through it, its box running from 0.05 m to `far` past that origin: an impact (Z = the surface normal, 6.2; the class's offset (0, 0, 0.1)) projects a square of `size` metres from 0.05 m in front of the wall to `m_zDepth` + 0.1 m into it; the zombie's splash (offset 3, depth 0.85) from 2.95 m in front of the struck surface to 3.85 m behind it. The decay fades it (vt+`0x28`(handle, timer / decay)), the end releases it (vt+`0x10`(handle, 0)). The projector exists from the effect's start, not after `m_TimeToStart`.

| Effect | Texture | Scale (m) | Depth, offset | Life / decay |
|---|---|---|---|---|
| `VFX_Zombies_Generic_BloodSplash` (3.4) | `VFX_Blood_Splatter_03_DA` | 0.9–1.1 | 0.85, (0, 0, 3) | 22 / 3 s |
| `VFX_Blood_Zombies_BearTrap` | `VFX_Blood_Splatter_03_DA` | 0.8–1.4 | 1.6 | 22 / 3 s |
| `VFX_Zombies_Exploding_C4Blood` | `VFX_Blood_Splatter_01_DA` | 7 | 1, (0, 0, 1) | 22 / 3 s |
| `VFX_Impact_RottenMeat` | `VFX_Blood_Splatter_03_DA` | 0.8–2 | 10 | |
| `VFX_Impact_CricketBat_Concrete / Glass / Metal / Wood` | `VFX_CricketBat_{Concrete,Glass,Metal,Wood}Impact_DA` | 0.4–0.5 / 0.5–0.6 / 0.3–0.4 / 0.4–0.5 | 0.01 | 5 / 1 s, kept (6.2) |
| `VFX_Impact_Gun_Default`, `_Optimized` | `VFX_Decal_Concrete_01_DA` | 0.1–0.14 | 0.01 | 5 / 1 s, kept |
| `VFX_Impact_Generic_Concrete / Metal / Wood / Glass / Glass_Big` | `VFX_Decal_{Concrete,Metal,Wood}_01_DA`, `Glass_02`, `Glass_01` | 0.08–0.12 / 0.08–0.11 / 0.1–0.14 / 0.18–0.35 / 1.2–1.6 | 0.01 | 5 / 1 s, kept |
| `VFX_Impact_ShotGun_Default`, `MachineGun_Default`, `Turret_Default` | `VFX_Decal_Concrete_01_DA` | 0.08–0.12, 1–1.2, 0.09–0.11 | 0.01 | 5 (4) / 1 s, kept |
| `VFX_ImpactWall_Generic_MolotovCocktail` | `VFX_Decal_Explosion_01_DA` | 8 | 0.1, (0, 0, 1.5) | 22 / 3 s |

(The splash's and the C4's files also hold an `m_key` beside `m_zDepth`, a field `ProjectedTexture` doesn't register: ignored, reflection.md.)

### 6.2 Impacts on the environment: `SFXManager` [V]

`0x1028E1F0(object, position, normal, game material, weapon type)` (the bat's wall hit from its paf `0x10065AF0`, once a swing, `H2H+0x785`; the firearms' from `0x1003C820`, `0x10048260`, `0x10063600`):

```
an object with custom bit 0x40000000: nothing
the table by weapon type: 1, 0xD, 0xE, 0x11, 0x12 → m_PistolSFX (+0x1A0); 2, 0xF, 0x10 → m_ShotgunSFX (+0x308);
    4 → m_PistolSFX; 6, 8, 0x15, 0x16 → m_MeleeSFX (+0x470); 9 → m_FootSFX (+0x5D8);
    0xA, 0xB, 0xC, 0x13, 0x14 → m_ImpactOptimized (+0x740); else m_GenericSFX (+0x38)
the template (0x1028E610) = the table's m_SfxByMat[material] (44 game materials), else its m_SfxDefault, else
    the generic table's m_SfxDefault (none in the data)
none: nothing, but a melee hit still asks for its impact sound (with the manager's own object, +0x1C)
weapon type 4 or 9, or materials 37..40: the template itself moved there (vt+0x1C), not duplicated
else (0x1028E430): OBJ_DuplicatePosSet at the position, OBJ_BankingSet(normal, its sight), applied and
    rendered, then the cap (0x1028ECC0): count + 1, appended to the list; once the count reaches
    m_DecalImpact_MaximumDisplay (20) the oldest is marked retired (its +0x65) and dropped from the list
the impact's sound (0x102A4F10: the bullet / melee / turret / boot / arrow sound kit by type, switch = the material)
```

So **19 impact decals stay, with a 20th fading**: the impacts have `m_DestroyAfterLife` 0 and the manager's `m_DecalImpact_DestroyAfterMaxDisplay` is 1 (class default), so each keeps its decal until the cap retires it: the count reaches 20 with the 20th impact, which retires the first (it fades over its 1 s), and since the counter (`+0x8B8`) is never decremented every later impact retires the oldest too. The excluded-materials list in `Mng_SFX.reflx` (37, 38) is under a hash no field registers (`m_ListExcludedMatForDecal`): ignored.

The bat's table (`m_MeleeSFX`, by game material): 4 `VFX_Impact_CricketBat_Concrete`, 5–9 `…Metal`, 10–13 `…Wood`, 14 `…Glass`, 18–19 `…Water`, 20 `…Mud`, 42–43 `VFX_Impact_RottenMeat`; nothing else, and no default. The generic table (4 concrete, 5–8 metal, 10–12 wood, 14 glass, 18–19 water, 20 mud, 42–43 rotten meat) serves the weapon types no other table takes, and also **fills the pistol's and the shotgun's empty materials**: the manager's reset (vt+`0x48`, `0x1028E7F0`, run by the AI manager's init) replaces each of their 44 entries whose template isn't loaded with the generic table's entry, empty or not [V]. So the pistol's (0 and default `VFX_Impact_Gun_Default`, 12 `VFX_Impact_Generic_WoodenFence`, 41 `VFX_Impct_Ladder_Gun`, 42 `VFX_Impact_RottenMeat`) take `VFX_Impact_Generic_Concrete` (a 0.08–0.12 m concrete decal) on 4, `…_Metal` on 5–8, `…_Wood` on 10–11, `…_Glass` on 14, `…_Water` on 18–19, `…_Mud` on 20 and `VFX_Impact_RottenMeat` on 43, and `Gun_Default`'s 0.1–0.14 m concrete mark only on its own 0 and the materials neither table has (1–3, 9, 13, 15–17, 21–36; 37–40 move the template, above); the shotgun's (0 and default `VFX_Impact_ShotGun_Default`, 41, 42, 43) the same generic ones. `ZOMBI --headless --gore` with the Browning or the shotgun on the Safe House's concrete: `VFX_Impact_Generic_Concrete`, material 4.

### 6.3 The exe's projector manager [V unless marked]

The gamecode's `Interface` is the exe's **`K3D_TextureProjectorManager`** (registered under the name "Interface" by `0x00609110`; instance `0xD30588`, made by `0x5233F0`; vtable `0xC6F8DC`). The text projector (`textProjector::Interface`, `rabbids::Message`'s floating texts) renders its text into a texture and goes through the same manager; so does the editor's `Projector` modifier (type `0x54`), though no `.prj` ships.

| Slot | Function | |
|---|---|---|
| +`0xC` | `0x5238A0` | create: id = a counter (`0xD9505C`, from 0); the descriptor copied into command 0; returns −1 when its lifetime (`+0x3C`) isn't 0, though the projector is still made |
| +`0x10` | `0x523D60` | release(id, now): with 1 out of its sectors and deleted at once, with 0 by command 1 |
| +`0x14` | `0x523E80` | update: the descriptor refilled (command 2) |
| +`0x18` | `0x404A00` | count |
| +`0x1C` / +`0x20` / +`0x24` | `0x523BD0` / `0x523B10` / `0x523CB0` | size / matrix (the texture matrix isn't rebuilt) / far (commands 3–5) |
| +`0x28` | `0x523A70` | alpha (command 6 → `+0xEC`) |

Commands go to the render queue (`[0xD93CB0]`, `0x477AF0`, double-buffered) and run at the start of the frame's render (`0x477AB0(4)` in `0x480830`), before the views, so a projector shows in the frame that made it [I: with the render thread on, it runs the previous buffer]. The handler (`0x523760`) makes a `0x160`-byte projector (`0x522330`, a K3D item: type `0x8000000`, its box (−w/2, −h/2, near)..(w/2, h/2, far) in its frame, max distance 10000), fills it (`0x523F20`: the matrix with Z = the direction and Y = (0, 0, 1) made orthogonal (`0xB63390`), rolled about Z (`0xB63EA0`), at the origin; the texture; the half sizes, near, far, alpha, depth-fade fraction; the creation time) and **registers it in the sectors its box touches** (the visibility manager vt+`0x98` → `0x4A2EC0`, at most 8, sector 0 if none; vt+`0x48`). It's never re-registered. There's **no cap, no budget and no oldest-first removal** in the exe: the 20-impact cap is the gamecode's (6.2). A view keeps the projectors of the sectors it reaches whose box is inside its volume (`0x47D820`) and collects them by type into its projector list (`0x4A93C0`).

**The pass** (`0x4BD490`, the renderer's `+0x2F1C`) runs in the G-buffer step (`0x47FAF0`) **after the opaque draws and the CrackDirt decals, before FillHole and the lights**. Per projector, in list order (`0x4BD680`): its spot light when it has one (`+0x10C`; never from the gamecode), an SH sample at its origin (the pixel shader doesn't use it), the box's screen rectangle (`0x522D80`), a **stencil volume**, then a quad drawn with `core/textureProjection.fx` **`tech_TextureProjection_Deferred`** into the albedo and light-parameter targets (SrcAlpha / InvSrcAlpha, RGB only) over the pixels the stencil passes. The depth-stencil states are `0x4ABA00`'s table at renderer `+0x14FC` (depth mode × 20 + stencil mode; `0x5BD6D0` turns them into D3D's, compare functions in GL order, `0x5BA9F0`):

- **The volume** (as the lights do): `0x518D00` clears bit `0x02` over the rectangle (`0x518D30`: state (0, 6), `0x518E00`: depth ALWAYS, stencil ALWAYS, REPLACE 0 under write mask `0x02`; `core/utils.fx tech_QuadStencil`, no colour writes, blend `0x14`); `0x519420` draws the renderer's box mesh (`+0x2F48`, a cube of side 2, `0x484FB0` → `0x4CE130(2.0)`) through the volume (`0x5230C0`: the box × 1.05 about its centre) and the view's projection, with no culling, state (1, 7) (`0x518EC0`: depth LESSEQUAL without writes, stencil ALWAYS, **INVERT bit `0x02` where the depth test fails**) and `tech_GeomStencil`: bit `0x02` ends up set where a surface lies inside the box (an odd number of its faces behind it).
- **The test**: state (0, 5) (`0x519000`): stencil EQUAL to `0x82` under read mask `0x82`, so a pixel takes the projection when it is inside the volume and has **bit `0x80`**; on pass, ZERO under write mask `0x02` when the device's `+0x6C7C` bit 3 is set (`0x5A2D00`), which nothing sets (`0x59FDF0` clears it): write mask 0, and `0x518D00`'s clear, made only without that bit, resets bit `0x02` for each projector instead.
- **Bit `0x80`**: the G-buffer list's draws write it (renderer `+0x2EF4`, its begin `0x4BCD00`, drawn after the "Z Color buffer" pass `+0x2EFC`, which writes depth only: [render_order.md](../formats/render_order.md) 1; in the forward mode (`+0x3E0` = 1) the depth prepass `+0x2F38`, `0x4CA930`, writes state 2's 0x01 everywhere instead): `0x5AF770` picks the list's `+0x228` / `+0x22C`, states 3 (`0x519080`: ALWAYS, REPLACE with **0x81**), over `+0x220` / `+0x224`, states 2 (`0x519050`: REPLACE with 0x01), for a draw whose flags have `0x1000000` (`DAT_00D9B558`, `0x475BE0`); `0x4000` (`DAT_00D9B54C`, the z test) picks depth mode 1 over 0. The flags are the instance's draw mask through the view's (`0x47F5E0`: `(mask | 0xFEB9BDCA) & renderer+0x270 | mask & 0xFEB9BDCA`, `+0x270` = `0x014E4235`), which keeps bit `0x1000000` as the `.vii`'s. Level geometry has it (25,401 of the 27,446 `.vii`, `0x014E4235`), as the particle systems do (`u32_DrawMask` `0x014E4231`, their item's visual instance's, `0x7EA4D0` vt+`0x18`; `0x4DC540`'s default); characters' parts, the first-person arms (`0x000E4335`), the held weapons (`0x000E4335` / `0x004E4335`), the gore pieces and the physics props (`0x004E4235`) don't, and the puppets clear it on their own visuals (`0x10276570`). So **no blood or impact mark lands on a zombie, a corpse or the player's arms and weapon**, whatever stands in the box; the CrackDirt list (`0x4BD320`: states (0, 0) and (1, 0)) leaves the stencil as it is. Its constants (`0x522550`): `mat_viewToTexture` = the inverse view × the projector's world-to-texture matrix (`0x522920`: inverse(world) × an off-centre orthographic box (`0xB63A40`) × the bias u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z − 1); `f4_AlphaParams` = (alpha, −k, k) with k = 1 / clamp(fade fraction, 0.01, 1); `f4_ProjDirection` = −(its Z in view space); `f4_LightParam` = (0, 0.4, 0). With `USE_NORMAL_ATTENUATION` (always):

```
the pixel's view position from the G-buffer's depth → (u, v, w) in the projector's box
a = tex(u, v).a × saturate(k (1 − |w|)) × saturate(1.5 N·(−dir)) × alpha
albedo       = lerp(albedo, tex.rgb / BIAS_ALBEDO, a)
light params = lerp(params, (0, 0.4, 0), a)
```

So a decal is painted into the G-buffer and made matte on every pixel its box holds, whatever drew it (walls, props, CrackDirt decals; characters [I], 14), and lit with the surface; forward draws don't take it. With the fraction 0.5 (k = 2) the depth fade is 1 over the box's middle half and ramps to 0 over its outer quarter at each end.

### 6.4 Where an impact lands: the ray's surface [V unless marked]

A bullet's impact (`Effect_BulletImpact`, `0x1003C820`) is placed at its ray's hit: the record's point (`+0xB0`) and normal (`+0x3C`), the hit's surface as the game material ([firearms.md](firearms.md) 4, 8.4). The ray is `physics::Interface`'s (vt+`0x84`, the library's `0x7336A0`) on "Physics Main World" with the mask `0x50801`, so it meets only the MOTION shapes whose query flags answer it ([../formats/motion_library.md](../formats/motion_library.md) 9.2): the level art's **render meshes** (group 7, query flags `0x55`) and not the LD surfaces the player walks on (group 0, `0xAA`; [../formats/motion.md](../formats/motion.md) 3.1). The two can lie apart: at the Front Gates each ambulance (`PFB_Vh_Ambulance`, its body `Vh_Ambulance02.obj`) is a MOTION triangle mesh of its own render mesh (`Vh_Ambulance02.mtn`: group 7, `0x55`), while the player's collision is a box in the level's `TOPO_Col_Front_W` (its `.coi`, and its `.mtn` in group 0, `0xAA`) whose faces stand 4–6 cm outside the van's flat back, and at the front, square across the van, 0.41 m in front of the bonnet at 1.2 m up and 0.85–1.3 m in front of the sloping windscreen. A bullet passes the box and strikes the van itself: its windscreen (sound id 14, glass) with the glass's own normal, its bonnet or body (7, metal).

What the impact shows there:

- **The particles** sit at the hit, in the frame the SFX manager gives the copy: its Z the hit's normal (`OBJ_BankingSet`, 6.2), so a quad of orientation 1–3 lies in a plane of that frame ([../formats/vfx.md](../formats/vfx.md), Quads). `VFX_Impact_Generic_Glass` (the pistol's material 14, from `m_GenericSFX` by the reset, 6.2) has five emitters: `Glass_SpecialDecal` (one particle, no speed, orientation 3: the quad in the emitter's XY plane, **lying on the glass**; a sprite of `VFX_Impact_Generic_Glass.mat`, whose four materials are two glass pieces, `…_Glass_Decal` and `…_Glass_DecalBat` [I: which one by its name]) and four debris bursts (`Glass_DebriesFast`, `…FastRadial`, `…Out`, `…Linger`, camera-facing).
- **The projected mark** (`VFX_Decal_Glass_02_DA`, 0.18–0.35 m; `VFX_Decal_Metal_01_DA` 0.08–0.11 m for metal; 6.1) paints the G-buffer pixels its box holds, from 0.05 m in front of the hit to 0.11 m behind it (`m_zDepth` 0.01 + 2 × the offset 0.1), and only those of draws with the decal bit (6.3): the van's body takes it (its `.vii` draw mask `0x014E4235`), its windscreen doesn't, being a forward draw (`Gl_Vh_AmbulanceGlass.mta`, alpha mode 2) with no G-buffer pixel: on glass the hole is the `Glass_SpecialDecal` particle, and the projected mark lands on what lies within 11 cm behind the glass, if anything.

So in the game a shot at the van's windscreen leaves the glass hole on the glass, and one at its bonnet a metal mark on the bonnet. **The engine until 2026-10-07** cast its rays at the collision objects (the COBs) with the MOTION surface read behind them (deviations.md T8): the bullet stopped on the `TOPO_Col_Front_W` box, took the windscreen's glass surface from behind it, and spawned the glass impact on the box's face, its hole quad floating 0.8–1.3 m in front of the windscreen and facing the shooter; on the bonnet the metal mark's box (−0.11..+0.05 m) ended 0.30 m short of the paint and no mark showed. The rays then met the MOTION stand-in's render meshes, and since MOTION package 7 they are the library's on the bodies themselves (T8 retired): `ZOMBI --headless --wog M04M05_FrontGatestoFrontGatesSASshelter --start -19.78,6.96,0,220.3 --give WPN_HandGunBrowningMP_Entity --input "30 .;30 RMB;2 RMB+LMB;40 RMB" --melee --gore` hits the windscreen at (−24.19, 3.21, 1.50), normal (0.55, 0.40, 0.73), material 14, `VFX_Impact_Generic_Glass` (it was (−23.62, 3.69, 1.50) on the box, normal (0.75, 0.66, 0), and the bullet penetrated on to two more collision objects ([firearms.md](firearms.md) 4.2), leaving two more impacts 28 m and 34 m further on; now the ray's three hits are all the van's own triangles, and the press takes each object once); with the aim about 5° lower (`5 . 0,4` first) the bonnet at (−23.86, 3.49, 1.12), material 7, its metal mark painted (it was the box at (−23.62, 3.69, 1.14), no mark).

## 7. Blood on the zombie: material animation channels

### 7.1 The layer libraries [V]

Every zombie outfit, skin and head material (149 `.mta`, each one BasicRabbids layer) names a sub-material ([../formats/material.md](../formats/material.md), `.mta` `+0x20`): `VFX_Zombies_Generic_Shaders.mat` (`06D10083`) or `VFX_Zombies_Generic_SKIN_Shaders.mat` (`06D10D80`). Making a material animation instance of a part (`MATANIM_CreateInstanceAnim`; `0x4EB000` → `0x4EA9F0`) clones every layer of that library and appends it ([../formats/material.md](../formats/material.md), Material animation instances). The library's layers are all inactive, and their **group** (`.mta` `+0x14`) is the channel the gamecode switches:

| Channel | Layer | Used by |
|---|---|---|
| 1, 2 | rain light / heavy | the rain |
| **`0xB`** | Putrefaction | the decay (7.4) |
| `0xC` | Burning (2 layers) | burning |
| **`0xE`** | **Blood Light**, a `K3D_material_Projector` (`VFX_Zombies_Generic_Shaders_BloodLight.mta` `06D10084`) | wounds (7.2) |
| **`0xF`** | **Blood Heavy**, Projector (`…_BloodHeavy.mta` `06D100B6`) | the wounds of a level-3 hit |
| `0x10` | BlackBurnt | burning |
| 20, 21, 22, 23 | Transparent, DistortWave, EyesFX, Death | specials |
| 31, 32, 33, 255 | Scanner, Virucide, Virucide head (skin only), SuperRedEye | gadgets, specials |

The zombie's `Shape_Manager` keeps those instances by channel (`+0xA4`, built by `0x1027A4B0` from the first visual of the table's shape objects, the head (`+0xC0`) and the accessory (`+0xE4`): per sub-material an instance, per level its group (`MATANIM_CustomBitsGetInst`); entries of `0x20` bytes with the part's **region** (`+0x18`): a shape object's is the body part of the first of `m_Objects` the table links to it (`0x1027A8C0`), the head's and the accessory's 1; the body parts are bits, 2 the lower body, 4 the arms and upper body, 16, 32, 64 the eyes, hair and hat among the subway's zombies, 0 a part no definition names). Its update (`0x10278D90`) builds the map at the second update after the set-up (`+0xEC` counts, `+0xF0` armed by `0x10278FD0`), then, unless `+0xF1`, switches the weather's rain channel on (the AI manager's `+0x84`'s `+0xDC`, 1 or 2, regions `0x7F`) and runs the channel calls made before the map (queued at `+0xD4`, 12 bytes each, while the map is empty). A channel's node has a state (`+0x14`, on at once for group 0): a call that asks for the state it has does nothing, whatever its regions. Its channel calls: `0x1027B550(channel, on, regionMask)` (`MATANIM_SetInt(…, 0x10000001, on)` on the entries of a region in the mask whose object lives, when the state changes; queued until the map exists), `0x1027B490(channel, param, value)` (`MATANIM_SetFloat` on every entry), `0x1027AB70(channel, param)` (`MATANIM_GetFloat` of the first entry whose object renders and whose level is on, 0 without). The puppet's `0x102742D0` / `0x102742F0` / `0x10274290` forward to them (the object's `Shape_Manager`, `0x100717C0`). Mirrored: `Rabbids/Puppet/Outfits/Shape_Manager.cpp`, `Puppet::channelSet` / `channelFloatSet` / `channelFloatGet`; the decay's mask `0x7F` leaves a part of region 0 (one per subway zombie) without putrefaction. The instances themselves belong to the visual's render instance: `K3D/Visual/VisualModifier.cpp` (`VisualModifier::matAnimCreate` / `matAnimCustomBits` / `renderUpdate`, `0x4D0B30` / `0x4D2610` / `0x52A470`; [../formats/material.md](../formats/material.md), Material animation instances).

### 7.2 Wounds [V]

The hit effect's wound (3.2) goes through the puppet (`0x10271400`) to `Shape_Manager 0x10279FF0(region, channel 0xE or 0xF, descriptor, bone rank, 1)`: for each entry of that channel and region, the layer switched on and **`MATANIM_AddProjDesc`**(instance, layer, descriptor, bone rank, attach 1) (ABI 2706, exe `0x7D4EA0`). In the exe the call becomes a material-animation command (`0x7D4910`, cmd `0xC`) that reaches the layer's vt+`0x8C`, which only `K3D_material_Projector` implements (`0x4FD980`, vtable `0xC6E250`):

- **four projection slots per layer**, then the oldest is replaced (`+0x94` cycles); each keeps the texture, the projector's matrix **in the bone's space** (attach 1: the wound follows the bone), an orthographic box (half-extents 0.4 s, depth −1..1 m), the bone rank, the fade (1) and the depth-fade fraction (0.5);
- **no lifetime**: a wound stays until replaced or until the instance goes (7.4).

**Drawing** [V]: a Projector layer with projections is its own forward, alpha-blended draw of the zombie's part (pass mask `0x808088`, `0x20808088` lit; no shadow pass) with `material/ProjectorMaterial.fx` `tech_ProjMat`: up to four projectors (`USE_PROJ2..4`), their matrices re-posed from the bones every frame (`0x4FE8D0`), the projected texture's alpha (`VFX_Gradient_Radial_02_DA`, a radial gradient) × the angular fade (flags bit 1) masking a dark red liquid (`VFX_Liquid_Foam_1_DA` × (0.30, 0.02, 0.004), normal map `VFX_Distortion_Noise_01_NM`, UVs × 3.5 [I]), lit with specular 0.5 / 100 and the environment at 1.0 (flags `0x32`), blend state 37. Only projector 1's distance is × 1.5 (a shader quirk). So each wound is a glossy dark-red blot about 0.08–0.24 m across, centred on the hit bone as the hit read it. The PC cache's variants light it as a non-blended draw would be (known-bugs.md #76: a quarter of the ambient, the SH on the wrong normal, so the blot is nearly black away from a light) and bump it along the raw tangent stream (#77). The class's data, update and shader: [../formats/material.md](../formats/material.md), Projector class data.

**Where it lands.** The descriptor's origin is the bone's world position when the hit reads it (`SKL_GlobalTranslationGet`, in the zombie's AI, before its action kit and its move in the frame), while the command runs at the render's start (in the frame of the hit) and takes the bone's matrix then, so the projection keeps, in the bone's space, the bone's motion over that frame. In the engine a standing zombie's hit reaction moves the head 7–24 cm in that frame (the bat's knockback: the body 0.17 m, the head 0.24 m), which is two to four times the box's half-width: the blot lands beside the head, where the head was, and only a lying zombie's wound (6 mm) lands on it [deviations.md T58 (5)]. **The skeleton's two buffers, traced and mirrored 2026-11-11 [V code]:** the skeleton modifier keeps two global-matrix buffers (`+0x4C` / `+0x58`, the index `+0x48`) and three flags: `+0x64` (the buffer at the index holds the owners of the current locals), `+0x65` (the locals changed) and `+0x66` (an update ran since the last hand-over). A bone read (`SKL_GlobalTranslationGet` → `0x6379F0` → `0x637F50`) waits for a pending job (`0x638D90`, which sets `+0x64`), recomputes the buffer at the index (`0x638420`, which sets `+0x64`) only when `+0x64` is clear, and returns the matrix from the buffer at the index (times the object's matrix, `0x62F340` first); every local-matrix setter (`0x6381C0`) and the action kit's update (`0x6E8F70`, which first drops the skeleton's job, `0x638C30`) clear `+0x64` and set `+0x65`. The skeleton's update (`0x637560`, vt+`0x3C`, in the frame's preparation before the render, `0x63BC00` → `0x63B910` → `0x63B9C0`, for the visible objects) with `+0x65` set queues the compute (`0x6375E0`) into the buffer at the index and sets `+0x66`. The objects' state changes (`0x610AE0`, after the preparation) give the one with flag 2 `0x6382C0`: it hands the buffer at the index to the render bindings (`0x63DAC0`: every modifier's vt+`0x48`) and, with `+0x66` set, flips the index (`0x6382A0`) and clears `+0x66`, **without clearing `+0x64`**. So a read made before the next frame's animation update (the zombie's AI, its hit behaviour: `+0x64` is still set) returns the buffer at the flipped index, the pose of the update **before** the last one, while a read after the action kit's update (`+0x64` clear, the buffer recomputed or the job waited for) returns the current pose, and the render's bindings hold the last update's. [The engine mirrors it, `skl::Modifier`: two buffers, the three flags, `prepare()` for 0x637560, the flip in the state change; the visuals' palettes and the wounds' bone matrices take the buffer the last update wrote (`renderOwners`).] **What it does to the wounds' offsets: little.** The wound's descriptor takes the bone's world position from the hit's read: the bone's object-space pose (now the older one) through the object's **current** matrix. The 7–24 cm of a standing zombie's wound is the object's move in the hit's frame (the knockback, after the read), which the buffers don't change: the older pose only adds the bone's own animation step over one frame, a few millimetres. The run `zombie_wound_rows` measures it (`tools/check_wound_offset.py`, `--gore`'s `bone offset`): the six wounds lie 0.086, 0.252, 0.153, 0.243, 0.058 and 0.241 m from their bone against 0.086, 0.246, 0.153, 0.237, 0.058 and 0.233 m with one buffer: no doubling (the earlier prediction of about twice the offset counted the pose step as if it were the move). Which reads see the older pose follows from the frame's order (`--bone-reads`: 283,957 gamecode bone reads in that run, 41,519 of the older pose): the reads in the object pass before the action kit's update (`BaseEnemy_Puppet::look`, the sight read, from `Entity::commandResolve` and the behaviours' commands; `BunnyActor::lootRefresh` and `finishHimRefresh`, from `update1`; `CharacterVFX::hitEffect`, the wound and the hit's blood, from `BehaviourHitReaction::enter` and its ragdoll variant) and, for a skeleton whose action kit didn't update that frame (a corpse, a frozen puppet, an object the sectors don't apply: the flip's pose stays the answer), the after-physics callbacks (`BunnyPuppet::callbackAfterPhysics` → `BaseEnemy_Puppet::headMatricesCache`), the engine's own readers (MOTION's bone bodies and repulsive zones, the physics queries on bone shapes, the table's shape placement) and the headless tool's rows (which read the drawn pose, `boneDrawn`); the reads after the update in the frame (the puppets' after-apply callbacks, the camera's) see the current pose. A visible effect: a one-frame delay of the finish-him prompt's point (the run's `finish 1` row one frame later). The retail check (question 9) stays: shoot or bat a standing zombie's head from the front and measure the blot's distance from the hit; the trace predicts 5–25 cm. **Retail (the maintainer, 2026-10-01):** in ZOMBI PC the wounds don't land where the shot or the hit lands either ("the wounds ... don't even go where I actually shoot"), so the offset is the original's behaviour, not ours.

### 7.3 Holes

`m_bCanGetHoles` is 0 for every zombie, and on PC **`MATANIM_AddHole` (exe `0x829D80`) is an empty function** (the engine's native too), with `basic.fx`'s `samp_HoleMasks` declared but never sampled [V]. The gamecode still queues holes (`0x10267F70` → `CV+0x290`, flushed by `0x10268100` to `Shape_Manager 0x10274020`, which makes instances and calls the stub): nothing to see.

### 7.4 Decay [V]

The decay behaviour's enter (`0x10262B30`) calls the actor's vt+`0x1B8` (BunnyActor `0x10095F60`: `+0xE8B` = 1, then `CV`'s decay start `0x10265D90`): `CV+0x1BE` set; `m_VisualId_Normal` and `m_MatAnimId_Decay_Normal` kept as the current ids (`CV+0x1E0`, `+0x1E4`); every effect of the zombie destroyed (the hit effects' and splashes' lists, the mouth, the head stages, the puddle, the burning and electrified ones, the special parts' linked objects, `0x10266250`); channel `0x3D` off, `0xC` and `0xD` off, **`0xB` (putrefaction) on with its clock restarted** (param `0x1C` = 0); `m_Normal_Decay_SFXTemplate` (`VFX_Zombies_Generic_Desintegration`) placed at `Spine1` in an upright frame, not linked. Then each frame (`0x102661A0`): once the putrefaction's opacity (param `0x1E`) reads 1, channel 0 (the outfit itself) goes off; once its threshold (`0x1D`) reads 1, the decay effect is destroyed and `CharacterVFX` disabled (`0x10266160`). So the body rots in, then dissolves by the layer's threshold curve. The decay behaviour and its start are mirrored and exercised by `corpse_lifecycle` (2026-11-05; [zombies.md](zombies.md) 5.9); its duration is the DLL's literal seven seconds, not the reflected `m_DecayDuration`. The corpse probe follows the material clock, opacity and threshold through removal; the clear's channels (0x10269930: `0x3D` off for regions `0x30`, then for each of the object's visuals `0xC`, `0xD`, `0xB`, 2 and 1 off for `0x7F`; the wounds' `0xE` and `0xF` stay on) are made (`Rabbids/Effects/CharacterVFX.cpp`).

## 8. The player

### 8.1 A headshot close by (`0x100DC660`, PlayableActor) [V]

From the zombie's hit (3.1): a kill by a headshot, or any bat hit (type `0x100000`), within `m_Headshot_ProjectionDistance` (`PA+0xB68`, **2 m**) of the player:

- `m_Headshot_BloodScreen` (`PA+0xB60`, `VFX_Zombies_Generic_BloodOnCam.obj`: `Blood_OnCam.pam`) duplicated, `OBJ_SetViewportVisibility(0x200020, 0x300070)` (each component's vt+`0x5C`, `0x632B40`: the copy's PAR and AI do nothing with it, `0xBC68D0`; a visual would queue render command `0x45`, `0x756450`) and its reference listed (`PA+0xF68`, the copy's vt+`0x14`). The player's update (vt+`0x50`, `0x100DB2E0` → `0x100DC8B0`) drops the gone ones (in order, `0x100D8C80`) and, for each other one whose father (`OBJ_HieGetFather`) isn't the camera's view object, places it 0.15 m along that object's sight (`0x1031F1CC`), turned as it (vt+`0x30` with its sight and banking), and fathers it there (`OBJ_HieSetFather`); then an effect that doesn't apply is applied (`OBJ_ControlApplySet`) and rendered if it doesn't render. The view object is the first of the player's cameras (`+0x328`'s `+0x38`, `+0x3C`), its vt+`0x54` (`0x10192140`: `m_EmptyObject`'s copy, which the player's camera hasn't, else its own object); with no camera the DLL asks the camera manager something and calls through a null pointer. The copy, like the template, is neither applied nor rendered at first (its control `0x400C43`): `Blood_OnCam.pam` is one 0.151 m particle, white, alpha 0xFE falling slowly, of `VFX_Zombies_Generic_BloodOnCam.mta`, a faint red film over the view;
- the arms (vt+`0x12C`'s puppet `+0xBC`, its vt+`0x94(0)`, its object's `Shape_Manager`, `0x100717C0`, region 4): channel `0xE` off first when the blood is on (`0x1027B550(0xE, 0, 4)`), then on (`0x1027B550(0xE, 1, 4)`) with its clock (param `0x1C`) at 0 (`0x1027B490`);
- the weapon in hand (vt+`0x1D4`, its puppet's vt+`0x94(0)` object): its first visual's levels of group `0xE` off first when the blood is on (`0x10010E20`), then on with their clock at 0 (`0x1005C470` with SetInt `0x10000001` = 1 and SetFloat `0x1C` = 0); `PA+0xF90` = `0xE` is set here only, so with no weapon in hand it keeps its value;
- `PA+0xF88` = 1, `PA+0xF84` = 4.

The arms' and the weapons' libraries are `VFX_Survivors_Generic_SKIN_Shaders.mat` (`06D10D7D`: Blood Light `06D11707` group 14, Blood Heavy `06D11708` 15; named by the arms' `ChCom_M_Arms00_Misc_Drt1_FPS.mta` and 21 others) and `VFX_Weapons_Generic_Shaders.mat` (`06D1009A`: Blood Light `06D1009B` 14, Blood Heavy `06D1009C` 15, rain 1 / 2, Pickable 51, Highlighted 52, ScanVisibility 53; named by the `M01_CricketBat*` and 113 other weapon materials). Their blood layers are SplashRabbids (`VFX_Blood_PJ_Light_01_DA` / `_NM`, `VFX_Blood_Weapon_01_DA`) whose curves run on the material clock: param `0x1C` the clock, `0x1E` the opacity curve's value, `0x1D` the threshold's [V, the class's `0x501310` / `0x500CA0`]. Each frame (`0x100DC8B0`): with the blood off, it comes back on when the arms' channel `PA+0xF90` reads an opacity (`0x1027AB70(+0xF90, 0x1E)`). With it on, each frame the arms' opacity reads 0 (`+0xF90` set) `PA+0xF84` falls by one, never reset, so the curve's start and end share the four; at 0 the arms' channel goes off in region 4 and then 2 (the second call finds it off already: `0x1027B550` switches on a change only); the weapon's group goes off (`0x100D8A40`, `0x1005C470`'s walk with one functor: SetInt `0x10000001` = 0) unless the opacity isn't 0 (then the update stops there); with the opacity 0 and the count 0 the blood is off and `PA+0xF90` 0. Without a `Shape_Manager` the opacity counts as 1 and nothing dries. So **the bat and the arms bleed with every close hit and dry by the layer's opacity curve**, restarting at each hit; there's no lasting "bloodier and bloodier" state. Both layers take `c_blood_on_hands_opacity.crv` (`06D1028B`) and `c_blood_on_hands_threshold.crv` (`06D1028E`), each over x 0..10 (Bezier), on the clock that the hit sets to 0 and the layer's update (`0x503580`) advances by the frame's dt in seconds: the opacity rises to 0.6 at 0.15 s and 1 at 2.5 s and falls to 0 at 10 s, while the alpha test's threshold drops from 1 to 0 by 0.15 s and rises to 0.126 at 10 s. So the blood is heavy for about 5 s, faint at 8 s and gone at 10 s, and the channel goes off at the fourth frame that reads 0, about 10.07 s after the hit [V: the curves, the clock, `0x100DC8B0`; renders at 0, 2, 5, 8, 10 and 20 s after a close bat hit].

### 8.2 Other blood on the player [V]

- The bite: the player puppet's vt+`0x58` (`0x100746F0`, called with the list-4000 signals' ids) with `0x69` spawns the SFX manager's template 105 (`VFX_Zombies_Generic_BloodGrabAndBite`) on `Neck`; the third-person human puppet's (`0x1007DA00`) takes 100 (`BloodDeath`) and `0x6D` (the nurse's bite, on `Spine1`). The zombie's own vt+`0x58` (`0x10086280`) knows only the specials' ids (`0x6A`, `0x6B`, `0x6C`, `0x70`), so a zombie animation's blood signals do nothing.
- The hit screen is the HUD's ([../formats/fire.md](../formats/fire.md) 7.5, done). `GrabBiteParams::m_displayBloodScreen` is 0 in the data.

## 9. Sounds [V names and items; the reaction's choice belongs to the hit reactions]

On the zombie's voice kit (the merged `Zmb_Basic_Male_0N.snk`; items in decimal):

| Item | Sound | When |
|---|---|---|
| 53 (`0x35`) | `Zmb_Gen_Sfx_Hit_Scalp_Off` | a cut on a headshot: the half head, the head off (3.1) |
| 50 (`0x32`) | `Zmb_Gen_Sfx_Hit_Dismember` | a limb cut |
| 83 (`0x53`) | `Wea_Imp_Bat_Zmb_Alive` (switch) | the reaction (`0x10096850`): a melee head hit on a living zombie |
| 80 (`0x50`) | `Zmb_Bsc_M1_Vox_HeadShot_Hit_SWITCH` | the reaction: another head hit |
| 81 (`0x51`) | `Zmb_Gen_Sfx_HeadShot_Explo_SWITCH` | the reaction: a killing head hit that cut |
| 82 (`0x52`) | `Zmb_Bsc_Gen_Vox_HIT_HeadExplo_CUTTER` (priority 255) | asked for by the voice cut at a headshot kill, never played (4.2, known-bugs.md #79) |
| 21 (`0x15`) | `Zmb_Gen_Sfx_Death_WithHead` | a kill that isn't a headshot, by a weapon other than melee or the push |

The reaction's switch value is the weapon's class (0 firearms, 1 the crossbow, 2 melee, 3 the pick, 4 the push). Items 20, 24, 25, 26, 40 and 44 (the other reactions') aren't in `Zmb_Basic_Male_01.snk` [V: its item list]. The impacts' sounds are the sound manager's (`0x102A4F10`), on the impact effect's kit with the game material as the switch (`VFX_Impact_*.skm`); the bat's swing and the finishing blow's are the weapon's (melee.md 8).

## 10. Region and options [V]

- The **Japan version** flag is `[DAT_10379E8C]+0x1139` (the game object's), set in its constructor (`0x1018F370`, at `0x1018F507`) to `bootEnvironment::Interface` vt+`0x18`() == 2. It picks `m_Headshot_SFXTemplate_JAPAN`, `m_HalfHeadshot_…_JAPAN`, `m_FinishHim_…_JAPAN` and the dismemberments' `SFXTemplate_JAPAN`, drops the flesh pendulums, and answers the scripts' `Test_IsJapanVersion` / `Test_IsNotJapanVersion` (`0x10030DA0`, `0x10030FF0`); it also turns the subtitles' default off (`0x1018E490`).
- On PC vt+`0x18` (exe `0xB95A70` → `0x462DD0`) returns the boot environment's territory, which its constructor (`0x608CF0`) sets to −1, read as 1. Its only writer is vt+`0x14` (`0xB959F0`), and none of the interface's users (the exe's `0xD9360C` / `0xD91F18` holders, the DLL's `0x1035C2E0`) calls it [V: their call sites; I that nothing else reaches it]. **So PC is always the full version.**
- There's **no gore or blood option**: the options' reset (`0x1018E490`, groups 0–5: brightness, gamma, display, audio, subtitles and one more) has none.
- The `HitEntry` entries in the data carry an `SFXTemplate_JAPAN` the class no longer registers (ignored).

## 11. Original bugs

To reproduce (known-bugs.md #52–#56, #79):

1. **No blood pool under a body**: `CV+0x1C0`, which `0x10265610` needs before it rays down 0.5 m from `m_BoneId_Default` and lays `m_BloodPuddle_SFXTemplate`, is only ever cleared (`0x10265E73`, `0x10269A70`; a linear sweep of the DLL's code finds no other write) [V]. The puddle is mirrored and stays unreachable (13, Phase 0): nothing sets the trigger.
2. **No blood-mouth spurt**: the 10–30 s cycle toggles `CV+0x268`, but nothing ever spawns `m_BloodMouthSpread_SFXTemplate` into it (`CV+0xFC` has no reader) [V].
3. **The bat's blood plays twice**: `m_Hit_SFXTemplates` lists weapon type 6 twice and the hit effect plays every match (3.2) [V].
4. The impact counter (`SFXManager+0x8B8`) is never decremented: from the 20th impact on, every new one retires the oldest, so 19 marks stay (and one fades) where `m_DecalImpact_MaximumDisplay` says 20 [V].
5. Latent: the projector's lifetime path (`0x4BD7A4`) computes creation − now, so a projector with a lifetime never expires, and its expiry would release an id (`+0x98`) nothing writes; the gamecode never gives a lifetime [V].
6. **The head-off's voice cut never plays**: `0x10274FB0(0)` clears the flag `0x10274E90` needs to play into the voice's own list just before asking it for item `0x52` (4.2) [V].

`MATANIM_AddHole` being empty isn't listed: it's the PC port's renderer, and no zombie has holes.

## 12. Implementation

[V] Material impacts and projected decals, blood on the camera and weapons,
character wounds, head/limb cuts, thrown parts, ragdoll reactions, burning and
corpse decay are implemented. §§2–11 specify the binary paths and data.
The gamecode is in `Rabbids/Effects/`, `Rabbids/Weapons/Projectiles/`, `Rabbids/Bunnies/`
and `Rabbids/Behaviours/`; the engine's rendering and physics paths are covered
by [../formats/vfx.md](../formats/vfx.md),
[../formats/motion.md](../formats/motion.md) and
[../formats/gpu_sprite.md](../formats/gpu_sprite.md).
Remaining host representations and verification gaps are recorded in
[../deviations.md](../deviations.md) (T38, T44, T47 and the decay entries).

The effect-runtime limits remain T42 (kit-template representation, first-step/
prewarm timing, particle RNG, PAR registration/setter/getter paths; the effect
spawn's MOTION activation is mirrored, OT-0333). Projector command timing, collection order, coplanar depth
marks and unload/lifetime behavior remain T43. Character-template draw order,
cut-body/hole/electrified paths and teardown details remain T47/T38; normal
burning and corpse decay being implemented does not close those separate paths.

## 13. Checks

The `bat_blood_on_cam`, `zombie_ragdoll`, `survivor_body`, `zombie_finish_blow`,
`zombie_type_explosive` and corpse-decay cases cover the visible transitions.
Fire fixtures cover burning deaths; `corpse_lifecycle` checks normal decay
([throwables.md](throwables.md)).


## 14. Open questions and retail checks

Open:

1. ~~The projector pass's stencil (state 5, read mask `0x82`): whether characters and the first-person body keep bit `0x80` and so take the decals (a splash projected through a zombie standing at the wall).~~ Traced (6.3): only draws with draw mask bit `0x1000000` mark bit `0x80`; characters, the arms and the weapons don't take the decals.
2. ~~What sets `SFX_ParticuleAutoDestroy+0xD4` (the second branch of 6.1).~~ A zone effect, on its persistent effects before their start (`rabbids::Effect_Explosion`, `0x1003F3A0`; `directionSet` in `Effects/SFX_ParticuleAutoDestroy.h`). (~~The projector's `f4_ProjDirection` axis~~: −the world Z axis, `0x4FE8D0`.)
3. Who reads `CharacterVFX`'s `m_MatAnimId_*` (all 0 for zombies) and `m_Damage_HeadshotRemoveHeadProba`; channels `0xD` and `0x3D`, which the zombie library doesn't have.
4. ~~Which behaviours enter at `0x10261630` and `0x10261830`~~ The hit-landing behaviour (`0x10261630`, `Behaviours/HitBehaviours.cpp`) and the hit-surface behaviour (`0x10261830`, `Behaviours/HitBehaviours.cpp`), both mirrored.
5. The construction order of a zombie's `CharacterVFX` (its table draw) against the spawn's other draws (zombies.md 3.1): at the fixed part's insert into the body [I].
6. The zombie's voice kit for the reactions' items 20, 24, 25, 26, 40 and 44, absent from `Zmb_Basic_Male_01.snk`.
7. The region names of the `Shape_Manager`'s entries (1, 2, 4).
8. Whether the render updates the material animation instances of a character no view collects (`0x529FF0`'s callers): the engine updates every registered item's (deviations.md T44 (1)).
9. ~~Which skeleton pose a hit's bone read sees against the one the render instance's binding holds~~ Traced and mirrored (7.2): the read returns the buffer left by the update before the last one (the flip keeps `+0x64`), the binding the last one's; the offset it adds is the bone's animation step (millimetres), the 5-25 cm being the object's move. Open: the blot's distance from the hit in retail (shoot or bat a standing zombie's head from the front).

Worth checking in retail (the PC version):

1. One bat hit on a zombie's head: does the top of its skull go (a half head with the brain showing), and does the killing hit take the head off at the neck with a spurt?
2. Bat hits close by: blood on the screen every time, and on the bat and the hands. Time how long the hands' and the bat's blood lasts after a single close hit: here (8.1) it's heavy for about 5 s, faint at 8 s and gone at 10 s, and every new close hit starts it again.
3. A blood splatter about 1 m across on the wall or floor behind a hit zombie, gone after about 25 s.
4. No blood pool under the bodies, and a steady drool from the zombies' mouths without spurts.
5. Bat marks on concrete, wood, metal and glass that stay until 19 newer impacts have been made; then the oldest fades.
6. A shotgun or a heavy firearm hit on a forearm or a shin cuts it, with a stump and sometimes a dangling strip of flesh; the zombie crawls without its shin.
7. Hats fly off on the first head hit.
8. No gore option in the menus.
9. A bat hit on a standing zombie's head: does a dark blot appear on the face, or beside it (7.2)? And on a zombie lying down? **Checked (the maintainer, 2026-10-01):** the wounds land away from where you shoot or hit, as here.
10. A headshot kill: the zombie's voice stops at once, with the head's explosion sound but no separate vocal cry (known-bugs.md #79).
11. Shoot an ambulance's windscreen at the Front Gates, head-on and then from the side: is the bullet hole on the glass, and does it stay after you walk round? Then its bonnet and its body: does a small metal mark appear where the bullet hit (6.4)?
