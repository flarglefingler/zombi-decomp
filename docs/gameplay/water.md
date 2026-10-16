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

- `water_prop_float` (zd_player, the front swamp): the swamp's props in the water at load (the red water canister at (−128.44, −31.78)) take the zone, bob with its wave at the surface (−6.51 … −6.53 against the zone's top at −6.53) and get their ripples (15 in the swamp zone) without a splash or sound (they entered within 20 physics frames of their activation).
- `water_corpse_float` (zd_player): a zombie placed in 1.2 m of swamp water and killed; when its ragdoll goes limp (3.55 s) its hips enter, the zone plays `GPE_PHY_FallOnWater_Rd` and copies the splash and a sixteenth ripple; the corpse sinks to the bottom and floats back up, its hips at −6.72, 93% under.
- `water_corpse_splash` (render): the same at 3.9 s, the splash over the water.

Needs retail: the splash's and ripples' size on a corpse; the splash sound's position (#189); a floating corpse's height.
