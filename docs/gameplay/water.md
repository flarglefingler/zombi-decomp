# Water

Trace of the PC game's water. `[V]` means the exe (`0x…` below `0x10000000`), the DLL (`0x10…`) or the shipped data settles the point; `[I]` marks an inference, each with a row in [../deviations.md](../deviations.md).

Water in ZOMBI is one thing in the data: MOTION's **floating zones** (`.mtn` body type 3, [../formats/motion.md](../formats/motion.md) 1c, 4.8). Two systems read them:

- the engine's MOTION: the physics bodies in a zone (props, corpses, thrown objects) float, are damped, and splash and ripple as they fall in (section 2);
- the gamecode's water ray (`rabbids::Puppet`, `0x102754D0`): the characters, player and zombies, wade, ripple, splash and, deep enough, change how they move and act (sections 3 to 5).

There's no water shader or water volume besides: the visible water is ordinary `SplashRabbids` surfaces ([../formats/material.md](../formats/material.md)), and `LD_FakeWater_*` objects are only the zones' carriers.

## 1. The zones in the data [V data]

All 12 floating zones of the game, every one a static phantom of boxes in collision group 15 (rules `0x41012`: groups 1, 4, 12 and 18, the props, the physical ragdolls and the projectiles), with query flags `0x40058` (bit `0x40000` is the water mask the gamecode's rays ask for). Every zone has Density 0.4 (× 1000 kg/m³), the applied linear damping 0.2 horizontal / 0.4 vertical, angular 0.2, VelocityUpMaxNorm 0.4 m/s, sleep thresholds 0.05 / 0.05 / 0.5 s, and two visual effects and one sound:

| `.mtn` (key) | World (level state) | Boxes (sound id) | Effects | Wave period / half amplitude / speed |
|---|---|---|---|---|
| `LD_Physics_Water_SwampMain` (`95D00743`) | `MBukPaBFS_Topo_LD` (the front swamp) | 4 (18) | water | 2 s / 0.01 m / 2 m/s |
| `LD_Physics_Water_UndergroundMain` (`95D01250`) | `MBukPaBFU_Topo_LD` (the front underground) | 2 (18) | water | 4 / 0.005 / 2 |
| `LD_FakeWater_ExtThames` (`E42003FF`) | `MThaToBe_TopoSAS1_LD` | 1 (18) | water | 2.1 / 0.0075 / 1 |
| `LD_FakeWater_ExtThames` (`AED04877`) | `MThaToBe_Topo_LD` (the Tower beach) | 2 (18) | water | 3 / 0.02 / 1 |
| `Water($E6D)_2` (`E6D0490E`) | `MBukPaBRQ_Topo_LD` | 1 (18) | water | 3 / 0.02 / 1 |
| `LD_MudWater_Tunels_2($110)_0` (`11000080`) | `MThaToCI_Topo_LD` | 1 (18) | water | 2.5 / 0.01 / 1 |
| `CG_Dirty_Water_1` (`53D01AEB`) | `MBrkLnChCa_Topo_LD` | 1 (18) | water, **no sound** | 3 / 0.01 / 1 |
| `CG_DirtyWater_Sewers` (`53D031A9`) | `MBrkLnChSe_Topo_LD` (the church sewer) | 1 (18) | water | 3 / 0.01 / 1 |
| `MTN_Water` (`AFD0C78A`) | `BrkLnGS_Topo_LD` (the gas station) | 1 (18) | water | 3 / 0.02 / 1 |
| `MTN_Water` (`AFD0ACD6`) | `BrkLnNur_Topo_LD` (the Nursery) | 1 (20) | mud | 3 / 0.02 / 1 |
| `CIRCUS_MuddyWater` (`53D001D7`), `($53D)` (`53D00277`) | `MBrkLnCh_Topo_LD` | 1 each (20) | mud | 3 / 0.02 / 1 |

"Water" effects are `VFX_DynObj_Generic_Splash_Water.obj` (`5800AE9F`: a PAR and an AI, `SFX_ParticuleAutoDestroy`, which ends it) and `VFX_DynObj_Generic_Ripples_Water.obj` (`5800AE9C`: a PAR alone); "mud" the `_Mud` pair (`5800AEA7`, `5800AEA4`). The sound is `GPE_PHY_FallOnWater_Rd.set` (`91D02FBA`, SLib type 3), a random set without a Material switch. The boxes' sound ids are the `GMat_Sound` surfaces 18 Water_Medium and 20 Mud ([../formats/physics.md](../formats/physics.md) A.1.8); no zone has 19 (Water_Puddle). A zone's top is the water line.

## 2. MOTION's floating zones (the engine) [V exe]

### 2.1 The zone

The type-3 `.mtn` body (vtable `0xCA2ED8`, 0x130 bytes) reads its tail with `0x73FE40` (keys of the two visual effects at `+0xE0`, `+0xE4`; the sound's key and type at `+0xF0`, `+0xF4`; the eleven `m_floatingZone*` floats from `+0xFC`). Its after-loading (`0x73CEB0`, vt+`0x18`, which the modifier's AfterLoading `0x7C8150` runs before making the bodies) takes the loader's objects of the two keys (`0x742250`: `DAT_00DB9258` vt+`0x28`) into `+0xE8`, `+0xEC`; the sound is loaded into `+0xF8` at the read (`0x742140`). Its create (`0x73E630`) is a static library body made a phantom (`0x724F70`: `0x878C80`; the wrapper's overlap flag `0x40`, `0x79BAC0`, and floating flag `0x400`, `0x7291A0`), then the zone's parameters into its wrapper: the density, the horizontal and vertical linear and the angular damping through vt+`0x110` / `0x118` / `0x120` / `0x128` (`+0xEC` … `+0xF8`), VelocityUpMaxNorm, the three sleep thresholds, the wave's period, half amplitude and speed as they are (`+0xFC` … `+0x114`). The wrapper's `+0x118`, the factor a shot's impulse takes in water (`0x7247C0`), keeps the constructor's 0.5 (`0x7237B0` sets every default: 0.4, 0.2, 0.4, 0.2, 0.4, 0.05, 0.05, 0.5, 3, 0.02, 1, 0.5).

The world keeps its zones in list `+0x9C` (`0x729E10`: in the world, enabled, flag `0x400`) and the bodies inside one in list `+0xAC` (in the world, enabled, `+0x98` set).

### 2.2 In and out (`0x79D140`, post-frame step 8)

The zone reads its overlap reports of the frame ([../formats/motion.md](../formats/motion.md) 4.8): a body that **began** to overlap it (state 0) and isn't static takes the zone (`0x79C0F0`); one that **parted** (state 2) leaves it and loses its ripples (`0x79BD50`).

`0x79C0F0` (a body's +`0x98`): leaving a zone, its own damping (`0x729580` with `+0x9C` on every axis; `+0x24` = `+0xA0` and the library's) and sleep thresholds (`+0xA4` … `+0xAC` into the library) come back, each kept value then −1, flag `0x1000` cleared; entering one, its linear damping (`+0x18`), angular damping (`+0x24`) and the library's sleep thresholds (`0x87FD90` / `0x87FD50` / `0x87FDC0`: −1 without the body's own; 0 for a static body) are kept and the zone's applied: linear per axis horizontal, horizontal, vertical (`0x79C640`), angular, sleep 0.05 / 0.05 / 0.5 s; flag `0x1000`; then the lists. While in a zone the body's damping and sleep setters only change the kept values (`0x729520`, `0x728EC0`, `0x729B50`, `0x729AD0`, `0x729BD0`) and its getters return them (`0x725A10`, `0x725500`).

A body entering that is **body 0 of its entity** also gets the effects, at its entity's enabled bodies' box centre (`0x72DBB0`, `0x7255A0`) with the zone's top as z:

- unless its entity was activated in the last 20 physics frames (`+0x158` + 20 > the manager's frame `+0x14`): the splash (visual 0) scaled by the entity box's diagonal (`0x72DEE0` × 2), and the sound with parameter `0x7D` = clamp(speed, 2, 6) × 0.5 × clamp(speed, 0.25, 1.5) × 4 (its speed `√((vx² + vy²) + vz²)`, `0x478EA0`);
- the ripples (visual 1), scaled by the box's horizontal diagonal (`0x79BF20` × 2), kept with the body on the zone's list `+0x11C` (8-byte entries: the body, the effect's reference).

A copy (`0x79BC20`) is the template's duplicate (object vt+`0x80`(1)) placed there (vt+`0x1C`), applied (vt+`0x6C`(1)) and rendered (vt+`0x74`(1)), then `0x79C5A0`: its first PAR modifier's global size (`+0x1AC`, which is its particle item's `+0x16C`: the step hands it to the generators, `0x538480` → `0x4E6D60`) multiplied by the scale, and each sub-system's emission on (`0x7E96E0`). The splash's `SFX_ParticuleAutoDestroy` ends it; nothing else tracks it.

The sound (`0x79BB30`) plays through MOTION's `0x72ED60`: on the surface of the body's first shape (its `.mtn` shape's sound material, `+0x14`), for the zone's MOTION modifier, **following the zone's object** ([../known-bugs.md](../known-bugs.md) #189), then its parameter `0x7D` (SLib vt+`0x88`).

Then every ripple, last to first: let go once its effect is gone (`0x79BDD0`); else placed on the zone's top at its body's buoyancy point (`+0xB0`, `+0xB4`), emitting while the body isn't wholly under the water line (`0x79C5A0`(effect, `+0xBC` ≠ 1, 1)).

### 2.3 Buoyancy (`0x79C6D0`, every substep, list `+0xAC`)

For a body in a zone that isn't keyframed and goes up slower than VelocityUpMaxNorm (`vz < 0.4`):

```
box, c = its box (vt+0x1C) and centre; zone box, zc
near = |view 0's camera (the world's +0x7618 +0x60) − c| < 20
level = zone top + (near ? cos(2π · fmod(|zc − c| − speed · t, speed · period) / (speed · period)) · halfAmplitude : 0)
        (t the physics time, the manager's +0x18; fmod in double, _CIfmod)
f (+0xBC) = 1, or (level − box.min.z) / (box.max.z − box.min.z) when box.max.z > level
if f > 0:
    J = (0, 0, ((((volume · f) · f) · Density · 1000) · −g.z) · h · the body's floating sensibility (+0x8C))
    P (+0xB0) = c; when f < 1: the box's half extents from the inertia (vt+0x64, body frame) and mass
        a² = ((−I00 + I11) + I22) · 3 / (2m), b² = ((I00 − I11) + I22) · 3/(2m), c² = ((I00 + I11) − I22) · 3/(2m)
        o = (X·a · (0,0,−1), Y·b · (0,0,−1), Z·c · (0,0,−1)) · (1 − f)   (X, Y, Z the body's axes)
        P = c + R · o   (0x48D030 on the body's matrix with its translation overwritten by c)
    impulse J at P (vt+0x34, not a shot), waking the body only when near
```

So the water line waves only within 20 m of the camera, a body near the camera is woken every substep (it never sleeps there), and one far from it falls asleep with the zone's thresholds. The `.mtn`'s floating sensibilities of the zombie's ragdoll (`Fixed_Part_skeleton.mtn`, bodies 0–9: 0.6, 0.7, 0.7, 0.3, 0.3, 0.4, 0.9, 1.5, 0.8, 1.5) float the corpse with its hips just under the surface.

### 2.4 Deactivation and removal

A body made inactive (`0x729D10`) or leaving its world (`0x726490`, from `0x72E3F0`) first runs `0x799F00`: a body that isn't a zone has its overlaps gathered and its reports made at once (`0x799DB0`, `0x799780`); every zone it overlaps has its reports of it marked state 3 (and gets one more report on its list `+0x78`, which the next `0x799780` clears unread). A zone's exits (`0x79D6C0`, post-frame step 1) let go of the ripples of each state-3 body. A floating zone made inactive also lets its bodies out (`0x79C010`: each report not of state 3 whose body is in it) and every ripple.

### 2.5 The gamecode's query

Body vt+`0x130` (`0x7257B0`) returns the zone a body is in (`+0x98`). The projectiles' water test (`0x10044CC0`) asks it for their body 0: a flare or molotov in water is put out (`0x100498B0`) and its effect skipped (`0x10044F30`) ([throwables.md](throwables.md) 3, 5; deviations.md T200). In the engine it's `physics::zd_Body::zd_FloatingZoneGet`.

### 2.6 In the engine and checks

`motion/zone_floating.cpp` mirrors `0x79C0F0`, `0x79C010`, `0x79C6D0`, `0x79D140`, `0x79D6C0`, `0x79BC20`, `0x79BB30`, `0x79BD50`, `0x79BDD0`, `0x79C5A0` and `0x799F00` in the exe's scalar order; `motion/sound_play.cpp` is `0x72ED60` (the contact sounds' too); the world runs the buoyancy as its pre-substep and the exits and zones as post-frame steps 1 and 8. The visual templates are the world's models of the keys (`wor::Objects::model`, [I] T235).

- `water_prop_float` (the headless mode, the front swamp): the swamp's props in the water at load (the red water canister at (−128.44, −31.78)) take the zone, bob with its wave at the surface (−6.51 … −6.53 against the zone's top at −6.53) and get their ripples (15 in the swamp zone) without a splash or sound (they entered within 20 physics frames of their activation).
- `water_corpse_float` (the headless mode): a zombie placed in 1.2 m of swamp water and killed; when its ragdoll goes limp (3.55 s) its hips enter, the zone plays `GPE_PHY_FallOnWater_Rd` and copies the splash and a sixteenth ripple; the corpse sinks to the bottom and floats back up, its hips at −6.72, 93% under.
- `water_corpse_splash` (render): the same at 3.9 s, the splash over the water.

Needs retail: the splash's and ripples' size on a corpse; the splash sound's position (#189); a floating corpse's height.

## 3. The characters' water ray (`0x102754D0`) [V DLL]

`rabbids::Puppet`'s water: the player's first-person puppet casts it at the object pass's end (its listener `+0x300`, vtable `0x10322D00`, registered by `0x1007B520`; vt+`0x40` `0x1007B6D0`: while the object applies the other puppet `+0x2DC` is placed at its position, `0x10072810`, then the ray), a zombie's body last in its after-physics callback (`0x100867A0` at `0x100869B1`). The third-person puppet's listener (`0x1007FBA0`) casts none, and a zombie's own listener (vtable `0x10323C28`, vt+`0x40` `0x101FFEF0`) is empty.

**The fields** (the constructor `0x102708B0`, the init `0x10275DC0` at `0x10275EE2`): `+0x28C` in water, `+0x28D` deep (behaviour `0x58`'s, 4), `+0x28E`/`+0x28F` a zombie's hands dipped, `+0x290`/`+0x291` the deep entry's / exit's sound played (the init: 0 / 1), `+0x294` the depth, `+0x298` the surface's z + 0.02, `+0x29C` the water's material (−1), `+0x2A0` / `+0x2A4` the living and the dead body's ripples (the init forgets them without destroying them, [../known-bugs.md](../known-bugs.md) #192).

**The ray**: depth, level and in-water cleared (not the material), then a ray of 2 m straight down from 2 m above the object's position with query mask `0x40000` (only the floating zones' boxes answer it, 1), one hit: the depth `2 − distance`, the level `(start.z − distance) + 0.02`, the material the hit's sound id (18 water, 20 mud), in water. A ray starting inside a box doesn't hit it ([../formats/motion_library.md](../formats/motion_library.md) 9), so a character more than 2 m under reads as dry; no shipped box is that deep.

**In water, with the SFX manager** (the AI manager's `+0x4C`; else the out-of-water path): its actor a player (vt+`0xAC` then vt+`0x12C`), dead (`+0x1B4` not above 0); the slot the living ripple or, dead, the dead body's (the living one destroyed first, `0x10272820`). With no ripple in the slot (just in, or just dead): the ripple made at the object's matrix, not destroyable by itself (`0x102728D0`; the SFX manager's types, `Mng_SFX`: dead `0x75` `VFX_Zombies_BloodUnderWater`, else 18/19 `0x6E` `VFX_Zombies_Generic_Ripples_Water`, 20 `0x71` `…_Ripples_Mud`); and off the ground (vt+`0x164`: the ground timer `+0x234` > 0), the splash on the surface (`0x6F` `…_Splash_Water`, `0x72` `…_Splash_Mud`) and the fall's sound, the player's item 5 (`PC_Fs_Male_Land_SWITCH` → `PC_Fs_Male_Land_WaterMedium_Rd`), a zombie's item `0xE` (`Zmb_Bsc_Sfx_Body_Land-Fall_SWITCH` → `Zmb_Gen_Sfx_BodyFall_Water_Rnd`), on the Material switch 18 whatever the water ([../known-bugs.md](../known-bugs.md) #191), into `+0x1A0`. Every frame the ripple is placed on the surface under the object. A living zombie on the ground: each hand (bones `0xB675F36C`, `0x75F94D30`) at or under the level dips once (`+0x28E`, `+0x28F`), a splash on the surface at its x, y (`0x73` `VFX_Zombies_Arm_Splash_Water`, `0x74` mud), no sound; above it the dip is forgotten. A dead or airborne zombie stops there. The player, in any state: deeper than 1.2 m, item 7 (`PC_Fs_Male_Walk_WtrDeep_Enter`) once into `+0x18C`; no deeper than 1.14 m after an entry, item 8 (`…_WtrDeep_Exit`) once.

**Out of water**: the hands' dips forgotten, both ripples destroyed (`0x10272820`), the deep sounds' state back to "exit played".

**What reads it**: `0x10273F60` (deep: `+0x28D`, or in water deeper than 1.2 m) and `0x10273F90(d)` (in water deeper than `d`), and the footsteps' surface (`0x10274760`: in water deeper than 0.01 m no ground ray, the surface 22 Water_Shallow to 0.36 m, 18 Water_Medium to 0.72 m, 17 Water_Deep deeper for the water types 18/19, else 18; the effect's place the foot's bone, under the surface, [../known-bugs.md](../known-bugs.md) #190).

## 4. The player [V DLL]

**Wading**: the footsteps take the water's surfaces by the depth (3), whose `PC_Fs_Male_Walk_*` sets are the Material switch's water entries; the player's footstep effects are null. The ripple follows the player on the surface; falling in splashes. The move input's speed factor in water (`0x100EEBC0` at `0x100EF85A`: `speedFactor_InWater`, `PadControl_Move_SpeedFactorInWater.crv`: 0 m → 1, 0.75 → 0.7, 1.3 m and deeper → 0.55) reads the depth ([../player.md](../player.md), Move input).

**Deep water** (deeper than 1.2 m): the actor's update (`0x100DB340` at `0x100DBC90`) starts **behaviour `0x58`** in place of the arms' (`0x12`, `0x13`) when it may (prio 2, channels `0x11`, blocked `0x10`; vtable `0x1031A730`, factory `0x1000E1C0`):

- enter (`0x100F8AF0`): the puppet in deep water (`+0x28D`, `0x102722B0`), the weapon lowered at 1.5× (`0x100E5A40(1.5)`);
- update (`0x10105900`): once lowered (`0x100E6D30`), `Backpack_Lift_TakeOut` (120, `FPS_FGH_W00_Bag_Select_In`; its signals play `PC_Fol_Crouch`, `PC_Fol_BagOff`, `PC_Fol_Land`) and the backpack object (`m_BackpackTemplate`'s copy, vt+`0x1B8`) shown and linked to RightProp1 (`0x9820BF06`); when it has played, the bag held: `Backpack_Lift_Move` (122) faster than 0.05 m/s on the ground, else `Backpack_Lift_Wait` (121, `FPS_WAIT_W00_Bag_Water`), asked again when another action plays or it has ended; no deeper than **1.08 m**, `Backpack_Lift_TakeIn` (123) and done when it has played;
- exit (`0x100FA660`): the bag hidden and unlinked, the puppet out of deep water (`0x102722C0`), the weapon raised (`0x100E5870(1)`).

While it runs the puppet is deep, which the rest reads: no run (`0x100ED280`), no aim (`0x100DC4B0`), so no shot, push, weapon cycle, scanner or reload (the controller's tests, flag 8 of `PA+0xDE8`; [firearms.md](firearms.md)), no interaction (`0x10161400`), no inventory take-out (`0x101F8B30`), the DRC applications unusable deeper than 1 m (`0x102AA510`), a paired action's end doesn't raise the weapon (`0x100F9B20`), a death by a fall is `Die_FallInWater` (`0x100DD790`). The IK (`0x10079530` at `0x1007A222`) brings the shoulders part of the way back from where the pitch carries them: each one's rotation slerped from before the pitch (captured after the arms' offsets, `0x1007967D`) toward after by `m_IK_DeepWater_VerticalRotationCurve` at the pitch (+`0x640`, `DeepWater_VerticalRotation.crv`: −2 → 0.568, +2 → 0.21), its translation by `m_IK_DeepWater_VerticalPositionCurve` (+`0x648`, within 0..1), so the bag stays over the head when looking up or down.

**The water on the lens**: the camera's update (`0x10195AC0`) asks for it while the camera's object is below the surface (the target's puppet's object's z + its depth, strictly) or the actor is under a water curtain ([weather.md](weather.md) 2), on each change (`+0x300`): on, `0x100E5130(under)` (a copy of `m_Water_OnScreen`, `VFX_Camera_Water_OnLens.obj`, `+0xB4C`, kept in `+0xF78` in the viewports `0x200020`/`0x300070`, its clock `+0xF7C` from 0; or the clock of one still there brought back into its full part; under the water, at the fade in's end at once); off, `0x100E5270(0)` (the clock at least at the hold's end). Each update (`0x100E5300`) fathers the copy to the camera's object 0.15 m along its sight, switches it on and fades its visual's material animations (opacity `0x10006` on every level of every sub-material) in over `m_Water_FadeInTime` (1 s), holds `m_Water_DurationTime` (0.8 s), out over `m_Water_FadeOutTime` (1 s), then destroys it, and that update ends before the curtain's part. So the lens plays once per change, not for as long as the view stays under. The copy's own particle system (`VFX_Camera_Water_OnLens.par`, header flags `0x20`: neither apply nor render) stays off: the switch is the object's (`OBJ_ControlApplySet`, `OBJ_ControlRenderSet`) and the PAR modifier's init takes its own flags from the header ([formats/vfx.md](../formats/vfx.md), Systems on run-time objects), so only the visual shows (`water_lens`). The fields' offsets are the registration's (`0x100EA340`). `Exec_DisplayPlayerWaterScreen` (`0x1001F720`) calls the same pair; no shipped script uses it.

**Not reached**: kit actions 70 / 71 (`Weapon_Water_Wait` / `_Move`) have no requester; `Test_PlayerIsInDeepWater` (`0x100339A0`) isn't in any shipped script; the HUD reads no water test but the reload's flag.

## 5. Zombies [V DLL, data]

The water ray gives a zombie its ripple, its hands' splashes, the fall's splash and sound and, dead, the blood under the water (3). In deep water (`0x10273F60`: deeper than 1.2 m, zombies never set `+0x28D`) the **compass rose** (`0x1026CD60`) asks for the water walks: `0x20050` (roaming and walking), `0x20051` (close range), whose actions are single looping items of `ZMB_MOV_STD_*_Water*` (197/198 for walk style A, 217/218 B, 237/238 C, 267/268 E, 287/288 F, 307/308 G, the rages' 327/328, 347/348, 367/368), and its speed is the action's (`ACT_ItemSpeedGet`): 1.506 / 1.644 m/s for style A (and F, the rage), 0.892 / 1.481 for B, C, E, 1.246 / 1.533 for G; so a roamer in deep water moves at the water walk's speed. A ladder (category 3) or a crawler (4) keeps its own; there are no water waits, turns or detections. Shallower than 1.2 m the walks are the dry ones, with the water footsteps (3) and the splash effect for 22 and 18 (the puff for 17, #190).

**The blood under the water** (the red ripples of a body killed in water) is the dead body's ripple (3), made at the first ray that finds the zombie dead in water and moved onto the surface under its object every frame. `VFX_Zombies_BloodUnderWater.obj` (`5800BD09`, control `0x420C43`) is an `SFX_ParticuleAutoDestroy` whose reflection (`5800BD0A`) sets nothing, so the class's defaults hold (0.5 s to start, no life, no decay, no sound, no projector). Its `.par` (`5800BD07`) has two elements, both emitting at once (`0x107`, following the object), whose particles stay where they were born (no `0x40` / `0x1000`):

- `BloodUnderWater_Bubbles.pam`: 10 a second for 4 s, each living 5 s, on a disc in an emitter plane (orientation 3), `VFX_Zombies_Bubbles.mat`, dark red (palette 0 `(0x1E, 1, 1)`), growing to twice their size, quickly at first (`c_0}2_fast.crv`), with the alpha curve below through the palette's alphas (0, then `0x8E`);
- `BloodUnderWater_Puddle_Zlocked_Big.pam`: one burst of 6 after 1 s, each living 8 to 12 s, flat on the world's XY plane (orientation `0xF`), 0.4 to 0.7 m and growing linearly to twice that over its life (`c_0}2_linear.crv`), dark red between `(0x1C, 1, 1)` and `(0x33, 3, 3)` (random colours, `0x800000`), `VFX_Explosion_Generic_Water.mat`. Its alpha (`c_0fast}slow1slow}linear0_3.crv`, through the palette's alphas 0 and `0xA1` / `0x66`) comes in within the first 2 % of its life, holds to 15 % and fades out linearly to its end, so the red rings spread and fade.

Because it is made as one that can't be destroyed (3), the copy lasts as long as the body stays in the water ([../known-bugs.md](../known-bugs.md) #192). Its emitters still run only once, so the red puddle shows from about 1 s after that ray to 9 to 13 s after it, and the bubbles for the first 9 s; after that the copy draws nothing. Nothing else turns water red. Type `0x75` is only this slot's (the DLL's other pushes of `0x75` are a UI colour and a world modifier's ID). Neither the floating zones (2) nor the gore read the water: the readers of the water tests and of the puppet's water fields are the ones listed in 3.

Also from the depth, already mirrored with it: a hit reaction's water combo (`0x80044`, `0x10260650`), the grab's water generics for a crawler's player (`0x100A20A0`), the loot's search in water (`0x101774D0`, `0x10177B70`, `0x10177D70`) and its sound (`0x1008D8E0`: item `0x38` for the body deeper than 0.1 m, empty in the basic banks). Nothing else: no drowning, no path cost, no refusal to follow into water; a body's fall start is skipped in water deeper than 0.1 m (the Entity's `0x10253210` at `0x10253C04`, whose fall behaviours `0x15` / `0xE` zombies don't mirror yet). The water emerges (`0x4000002`..`4`, actions 520–522 `ZMB_SPAWN_UNDER_WATER_VAR_*`) are spawner animations ([zombies.md](zombies.md) 3).

## 6. In the engine and checks (2026-10-15)

`rabbids/puppet/puppet_water.cpp` mirrors `0x102754D0`; the first-person puppet's listener (`HumanPuppetFPS::zd_Start`, `objectPassEnd`) and the zombie's after-physics call it; `rabbids/behaviours/player/behaviour_deep_water.cpp` is behaviour `0x58`, started by `PlayableActor::armsStart`; the IK's shoulders are in `HumanPuppetFPS::ik`; `playable_actor_water_screen.cpp` is the lens (`0x100E5130`, `0x100E5270`, `0x100E5300`) and `CAM_PlayableActorCamera::waterScreenCheck` its request; the stubs of the run, the interactions, the footsteps' surface and the compass rose read the water now. `ZOMBI --headless --water` prints a puppet's water (and the lens's clock). [I]s: deviations.md T236.

- `water_player_deep` (the headless mode, the front swamp, 1.2 m of water): the fall in splashes (`PC_Fs_Male_Land_WaterMedium_Rd`, 0.58 s), the ripple follows, the deep entry plays (`PC_Fs_Male_Walk_WtrDeep_Enter`, 0.83 s), behaviour `0x58` runs, the take-out and the bag held (121).
- `water_zombie_wade` (the headless mode): a zombie placed in the same water chases the player with the water walk at 1.506 then 1.644 m/s, its ripple held, its hands' splashes as they dip.
- `water_lens_curtain` (the headless mode, a BRQ water curtain): the lens copy made at once, its clock through 2.8 s, then destroyed, not remade while the player stays under.
- `water_corpse_blood_fx` (the headless mode): a zombie killed in the same water. At its death (2.02 s) the living ripple is replaced by the dead body's `VFX_Zombies_BloodUnderWater` (waiting 0.5 s, then alive), which is held for the 20 s while the body floats.
- Renders: `water_player_bag` (the bag held over the head in the swamp, its ripple and the floating tyre and ball), `water_lens` (the curtain's water on the lens), `water_corpse_blood` (10 s: the red puddle around the floating body) and `water_corpse_blood_after` (20 s: the puddle gone, only the floating zone's ripples left).

Needs retail: the bag-over-head look and its timing; a zombie's water walk speed; the lens's look and that it plays once; the deep exit's sound when climbing out; the red ripples' look and length (about 1 to 13 s after the death).

## 7. What depends on water

**The flare and the molotov** [V DLL; deviations.md T200]: the projectiles' water test (`0x10044CC0`) asks their body 0 for its floating zone (body vt+`0x130`, `0x7257B0`, the engine's `zd_FloatingZoneGet`), and a flare or molotov in one is put out in flight (`0x100498B0`) and makes no effect (`0x10044F30`). The engine side answers it since 2026-10-15 (2.5), and the projectiles ask it since 2026-10-16 ([throwables.md](throwables.md) 9.4): from the front swamp's bank a flare (`flare_water_out`) and a molotov (`molotov_water_out`) reach the water 15 m out and are gone, with no flare and no fire. A projectile's body (group 18) is what enters the zone, so it also floats, splashes and ripples like a prop (2).

**Rain on water** [V data, DLL]: neither the water ray nor the floating zones read the weather, and the weather manager reads no water. The water surfaces' own ripples (`VFX_Swamp_Water_Ripples.mta` in `VFX_Swamp_Water.mat`, the church's and catacombs' likewise, `VFX_Water_DoorRipple.mta`) are permanent layers (active, group 0), whatever the weather, and the surfaces' objects aren't in the weather's lists (the water ray's and the zones' code was scanned for the weather; every reader of the two water tests and of the puppet's water fields is listed in 3). What rain does to water in the data is the puddles': of the objects named for water, swamps, puddles, ripples or rivers, the 77 with a list flag are all `PFB_VFX_WaterPuddle*`, `PFB_VFX_OilPuddle*` and `VFX_Toilets_WaterPuddle*`, with `m_ListFlagInit` `0x20`, list 5, whose rain layers the weather manager switches ([weather.md](weather.md) 2); the rain's surface splashes (`.ssg`, [weather.md](weather.md) 4) spawn on their generators' own triangles and read no water either. Nothing is left to hook here.

## 8. Surface rendering audit (2026-10-20)

The reported flicker, darkening under the flashlight and loss of shine concern the shared
renderer, including Front Underground and the crypt approach. **The report remains open.**
The correction below is verified independently; it is not established as the cause of those
symptoms.

| Part | Result and evidence |
|---|---|
| Water materials | **Verified [V data].** Front Underground's `VFX_DarkWater*` uses dark-depth, surface and foam layers. The crypt uses `VFX_Swamp_Water_Surface`, separate caustics and the swamp's other layers. Both surface families use the BC5 `VFX_Distortion_Noise_01_NM` for their animated normal map and refraction. Their authored intensity, colour, animation and UV scales are unchanged. |
| Normal and refraction calculations | **Verified for the sampled PC variant [V cache].** `fxlist_PC.fxl` PS key `0x8AE`, mask `0x0007004001407C86`, resolves to entry `0x1A22CA`: instructions `+0x4A4..0x57C` blend the two normal samples and reconstruct Z; `+0x7CC..0x8DC` distort the copied scene, reject shifted samples outside its alpha mask and composite with depth transparency. The port follows these operations. |
| Flashlight response | **Verified shader equations [V cache, exe].** VS key `0x6184021007C860AE`, entry `0xE626E`, accumulates omni and spot colour/direction per vertex (`+0xAC4..0xD14`). The PS normalizes the interpolated direction, uses an unsaturated normal/direction dot for diffuse and the reflected view vector for specular. `0x4CF280` selects up to 3 omni, 6 spot and 2 environment lights; `0x4CEC70`, `0x4CEDD0`, `0x4CEEE0` supply the constants. A narrow beam can illuminate nearby opaque geometry much more strongly than the water. This does not establish that every live darkening report is original behaviour. |
| Environment reflection factor | **Fixed [V cache, exe].** The forward shaders incorrectly multiplied box attenuation by the view's deferred environment intensity. `0x4CEA10` supplies box constants without that factor. The Sfx VS above (`+0x8DC..0xA14`) and BasicRabbids VS `0x61840000000930AD`, entry `0x53976` (`+0x67C..0x874`), multiply attenuation by the constant 4 alone. The shared forward helper now does the same. Deferred lighting retains its own factor. The measured Front Underground view's factor was 1, so this correction cannot explain that capture's appearance. |
| Angle-dependent caustics | **Existing original behaviour, not a general diagnosis.** Bounding-centre sorting (`0x4D10D0`, `0x4A9F40`) and the crypt's overlapping layers are documented in [known-bugs.md #16](../known-bugs.md). Temporary solid-colour water draws at yaw 90° and 100° showed intact surface coverage. Those two views do not rule out flicker elsewhere. The temporary shader and draw logging were removed. |

**Checks.** `water_visual_crypt_90` and `_100` capture the pool from
`(-88.5, -49.5, -4.9)`, pitch −50°, at the same material time.
`water_visual_underground_torch_on` and `_off` start at
`(-91, 43, -7.97)`, yaw 180°, aim down with the same mouse input and differ by an actual
flashlight toggle. The beam's three light objects were present only in the on capture's
water light list. Saves/configuration are scratch directories.
The two torch captures start with the player standing in the water. Until 2026-11-12 they showed
the water and walls lit (mean brightness 15 of 255): the first-person puppet's reset
(`0x10276570`, the base puppet's, which the object's init runs through the AI modifier's reset,
`0x632250` -> `0x7032B0`) was not run, the puppet's ground timer started at 0 and the player's
first water update counted as airborne, which made the entry splash (`0x6F`, `…_Splash_Water`) and
the fall's sound at the start. With the reset (OT-0243) the timer is 0.1 s from the start, as in the
exe, so no splash is made and the captures are dark (mean 6.5 on, 5.7 off): the earlier pictures
were the spray of that splash in front of the camera, lit by the beam, not the water. Turning the
splash off alone (the rest of the old behaviour kept) gives the dark pictures back, and turning
the timer's 0.1 off alone gives the bright ones. The captures therefore no longer show the beam's
effect on the water well; a view aimed at the water from a standing start outside it would.
Against the pre-correction build, those four renders, `nursery_water` and
`zombie_visor_armored` are pixel-identical (maximum channel difference 0). Only those six
cases ran, with `-j 2`; no full suite. These views exercise the water and another user of
the shared helper, but their unchanged output is not a demonstration that the live report
is resolved. The removed multiplier is settled by the PC instructions above.

**Needs retail / reproduction.** Compare a stationary water surface with the flashlight off/on,
then turn slowly without walking, in Front Underground and at the crypt pool. Record the
camera position and a short clip of the reported discontinuity. The tested shader equations
do not close the renderer's existing gaps: forward light collection is still in scene/item
order rather than the original sector traversal order, and forward sun lighting remains
T190. No replacement water model, extra fill light, reordered water layers or specular
boost was added.
