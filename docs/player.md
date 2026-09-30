# The player

Research for engine milestone 1: walk the Safe House in first person. Sections:

- the flashlight (the "accurate flashlight");
- the player's sounds;
- movement, camera, crouch and vault (to come, from the player-controller research);
- physics and collision, in [formats/physics.md](formats/physics.md) (COB, DYN, zones, queries) and [formats/motion.md](formats/motion.md) (rigid bodies, ragdolls).

**Conventions**
- Addresses `0x10xxxxxx` are in the gamecode (`AInative/bin/dll/Rabbids.win32.f.dll`); the others are in `ZOMBI.exe`.
- [V] means read in code or data; [I] means inferred.
- `PA+0x…` is a field of `rabbids::PlayableActor`, the player: class hash `0x6AFBA810`, size `0x1038`.
- The tuning values come from reflection data, [formats/reflection.md](formats/reflection.md):
  - class defaults in `rabbids_PlayableActor.rflxi` (`46D02608`);
  - the player's own values in `PC_Actor.reflx` (`A8D00068`, in the player kit world `_kit_PC_character`, `Wor_F6000AA9`);
  - the first-person puppet's in `Puppet_HM_First.reflx`.

## Flashlight

### Object and lights [V]

The torch is one object, `PC_SpotLight.obj` (`44D0529D`, the template `m_flashLightTemplate`), duplicated at spawn (`0x100E72C0`, `OBJ_Duplicate`). Its seven light components (role 9) are fetched by index with `OBJ_MDFGet(obj, 9, 0, k, 0)`, and each one's base intensity is read with `MDF_Getf(light, 1)`, the multiplier (`+0xE0`).

| k | File | Kind | Flags | Colour × multiplier | Near → far | Cone (inner / outer rad) | Driven by |
|---|---|---|---|---|---|---|---|
| 0 | `PC_SpotLight.lig` | spot, high beam | `0x2810459` | (0.988, 1, 0.867) × 1.2 | 1.5 → 20 | 0.10 / 0.525 | `PA+0xE88`, base `+0xE70` |
| 1 | `PC_SpotLight_Third.lig` | omni, 3rd-person fill | `0x800001` | same × 0.42 | 0 → 1.63 | | `+0xE8C` / `+0xE74` |
| 2 | `PC_SpotLight_FPS.lig` | omni, 1st-person fill, no specular | `0x880009` | (1, 0.957, 0.8) × 0.42 | 0.45 → 2.2 | | `+0xE90` / `+0xE78` |
| 3 | `PC_SpotLight_Spec.lig` | omni, specular only | `0x7800009` | same × 0.5 | 0 → 1.0 | | never driven |
| 4 | `PC_SpotLight_Low.lig` | spot, low beam | `0x2810458` (disabled in the file) | (0.988, 1, 0.867) × 0.9 | 1.5 → 16 | 0.10 / 0.45 | `+0xE94` / `+0xE7C` |
| 5 | `PC_SpotLight_Third_Low.lig` | omni, 3rd-person fill | `0x800001` | × 0.32 | 0 → 1.63 | | `+0xE98` / `+0xE80` |
| 6 | `PC_SpotLight_FPS_Low.lig` | omni, 1st-person fill | `0x880009` | × 0.32 | 0.45 → 2.0 | | `+0xE9C` / `+0xE84` |

**The spots** have:
- normal attenuation 0.5 (high) / 0.45 (low);
- shadow level `+0x92` = 2, LOD distance 25, blur 0.2, distance-attenuation power 0.33, `+0xAD` = 255;
- the cookie `FlashLight_DA.tex` (`68047BBC`);
- render mask `0xC000`, light mask 1.

**At spawn:**
- `MDF_Seti(lowSpot, 2, …, 1)` switches the low spot on. For a light, int parameter 2 sets flag bit 0 (enabled), 3 clears it, and 1 is the colour (`0x7E9060`).
- `SetBeam(PA+0xEA0)` (`0x100E2550`) drives the other beam's three lights to 0. `PA+0xEA0` is the high-beam flag, 0 at start, so the torch starts on the low beam.

**Lights at zero cost nothing.** A light at multiplier 0 fails the luminance × |multiplier| ≥ 1/255 test ([formats/lighting.md](formats/lighting.md), `0x506EB0`), so the inactive beam costs nothing, not even a shadow map [I].

**The specular light** (k 3) is never touched, and the object is set visible every frame. So a 1 m specular-only glint follows the player **even with the torch off** [V code; the visual effect is I].

### Placement (`0x100E36F0`, every frame, dt from `TIME_GetDT`) [V]

```
if game flags have bit 3, 4 or 8: return                  // pause / cinematic [I]
torch.setVisible(true)
if !PA+0xECE:                                             // no one-shot override
    off = OffsetPos, rot = OffsetRotations, k = BlendCoef (third person: the *_Third values)
    R = the first-person puppet's head joint, world matrix:
        SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex) (0x1007A850, kept at puppet +0x6D8)
        (fallbacks: the camera object, then the actor's own object)
    pos = R.T + R.X·off.x + R.Y·off.y + R.Z·off.z
    R rotated about its local Z, X, Y by rot            // 0x10024BE0, 0x10024A40, 0x10024B10
    M = slerp(torch.matrix, R, clamp(k·dt, 0, 1)); M.T = pos    // shortest arc, 0x10301CE0
else: PA+0xECE = 0; M = the saved matrix (PA+0xED0) [I]
torch.setMatrix(M)                                        // all seven lights share it; spots shine along +Y
```

- **Values:**
  - `OffsetPos` (−0.15, 0.2, −0.1) (`.reflx`);
  - `OffsetRotations` (0, 0, 0) (`.rflxi`);
  - `BlendCoef` 100 (`.reflx`; the `.rflxi` default is 30).
  - Third person: (−0.2, 0.5, 0), (0, 0, −0.1), 20.
- **Lag:** the position doesn't lag. The rotation lags only above 100 fps (at 144 fps it moves 0.69 of the way per frame).
- **The joint** is `m_HeadFrame_JointIndex` = `0x9FD413BF` in `Puppet_HM_First.reflx`. It's a bone id whose name isn't resolved yet. The torch follows the arms rig's head, not the camera.

### Intensity, battery and curves (same function) [V]

State:
- `battery` (`PA+0xEC0`, starts at 99), `tSinceOff` (`+0xEC8`), `tBlink` (`+0xEC4`), `tCurve` (`+0xEBC`);
- the curve modes: blink (`+0xEB0`), cinematic (`+0xEB4`), jammer (`+0xEB8`); −1 means none;
- the fade-in / fade-out flags (`+0xEAD` / `+0xEAE`).

```
on = PA+0x950 (m_displayFlashLight)
old = tSinceOff; tSinceOff += dt; f = 0
if !on:
    if fadeIn and a fade-in curve:  f = tCurve >= maxX ? 1 : curve(tCurve += dt)   // scripted, lights up while "off"
    elif cinematic >= 0:            f = Cinematic[i](tCurve += dt)
    else:
        if !PA+0xECD: if old + dt >= Timeout (1.0): battery = min(99, battery + FillinSpeed (1.333)·dt)
        else:         battery = max(0, battery − ConsumeSpeed·dt)   // SetOn's third argument; 0 in every caller seen
        tBlink = tCurve = 0
else:
    if jammer >= 0:                 f = tCurve < maxX ? Jammer[i](tCurve += dt) : 0     // dead once the curve ends
    elif fadeOut and a curve:       f = tCurve < maxX ? curve(tCurve += dt) : 0
    elif blink >= 0:                f = Blink[i](tCurve += dt)
    elif cinematic >= 0:            f = Cinematic[i](tCurve += dt)
    else:
        battery = max(0, battery − (highBeam ? ConsumeSpeed 0.275 : ConsumeSpeedLowBeam 0.15)·dt)
        if battery > 0:
            f = battery > MinToBlink (10) ? 1 : BatterieBlink(tBlink += dt)   // c_flashlight_blinking_batterie.crv, 10 s, wraps
            tSinceOff = tCurve = 0      (tBlink = 0 while above MinToBlink)
        else: SetOn(false)                                   // plays the Off sound
    (Glitch sound when f crosses 0.01, gated by PA+0xECC, which is only ever written 0: dead)
active beam: MDF_Setf(spot, 1, base·f); MDF_Setf(fill1st, 1, firstPerson ? base·f : 0);
             MDF_Setf(fill3rd, 1, thirdPerson ? base·f : 0)
HUD battery gauge: FUN_100E2650(round(battery))
```

**Curves** are evaluated with `MTH_FloatCurve` (ABI 746); their length comes from `MTH_FloatCurveMaxXGet` (748).
- `c_flashlight_fadeIn`: 7 s, stuttering up to 1.
- `fadeOut`: 1 s, down to 0.
- `blinking_1..10`: 0.8–5 s.
- `cinematic_1..10`: 5 s, wrapping.
- `Jammer_1..3`: 3–4 s, no wrap.

**Scripts** (`Exec_SwitchPlayerFlashLightMode`, `0x10022F90`) set these modes; each mode setter resets `tCurve`.

| Mode | Effect |
|---|---|
| 0 | clear everything |
| 1 | fade in |
| 2 | fade out |
| 3–12 | blink curve 0–9 |
| 13–22 | cinematic curve 0–9 |
| 23 | switch off |

**Other callers:**
- Radar-jammer zombies set a random jammer curve (`0x100962C0`) and clear it (`0x10096300`).
- `Exec_ResetPlayerHealthAndFlashLight` (`0x10021F30`) refills health and the battery.
- `m_flashLight_BatterieMinToOrange` (25) has no reader in the DLL: it's HUD-only or unused.

**The HUD gauge** shows `1 − battery / 99` while the battery is at or below MinToBlink. Otherwise it shows for 8 s after a toggle.

The high-beam first-person fill uses the third-person fill's base (`+0xE74` instead of `+0xE78`); known-bugs.md #21.

### Input (end of `0x100E36F0`) [V]

```
if !held:            if pending: SetOn(false); pending = false        // a tap while on turns it off, on release
elif just pressed:   if on: pending = true; t0 = TIME_Get()
                     else: SetOn(true)                                 // on at the press
elif pending and TIME_Get() > t0 + HighBeamToggleHoldTime (0.25 s):
                     SetBeam(!highBeam); pending = false               // hold: switch the beam, stay on
```

`SetOn(x)` (`0x100E2470`):
- Unless game flag bit 6 is set, it plays the On (off → on) or Off (on → off) sound.
- It then stores the state and updates the HUD: 1 off, 2 low, 3 high.
- The beam isn't reset when the torch goes off.

### Shadow [V data, I renderer]

Both spots take the regular spot shadow path ([formats/lighting.md](formats/lighting.md), Spot shadow maps).
- **Flags:** `0x40` (shadow), `0x10` (distance blur), `0x400` (projected mask) and `0x800000` (the forward 4-tap filter). Flag `0x10000` is untraced.
- **Map:** level 2, a 1024² map; the pool has exactly one of that size. The camera is at the light, so the map is always at full level.
- **Not VSM:** flag `0x400000` isn't set.
- **Casters:** whether the first-person arms and weapon cast into it depends on their draw masks (not checked).

### Zombie stimulus (for later) [V]

`rabbids::ActorDetector` has `m_detectFlashLight` = 1 and `m_detectFlashLight_Radius` = 50. The test is `0x10257F20`, called from `0x10258C60`. A zombie detects the torch when all of these hold:
- it's within the radius;
- the torch is lit (`0x10180670` reads the high spot's multiplier, so only the high beam counts);
- the direction to it is within 0.2618 rad (15°) of the torch's axis;
- a ray from the torch to the zombie, ignoring the player's puppets, is clear.

Spawner templates also carry `m_Stimulus_FlashLight`.

### Differences from the viewer's temporary torch

The viewer torch is `Renderer::setTorch` plus `viewer.cpp` `updateTorch`.

| Game | Viewer |
|---|---|
| At the arms' head joint, offset (−0.15, 0.2, −0.1) in its frame, rotation slerped by 100·dt | Camera + right·0.2 − up·0.15, aimed along the camera, no smoothing |
| All seven lights at the torch; the fill at the torch | Fill at the camera |
| The specular-only light (0.5×, 1 m) is always on | Missing |
| Intensity = base × f (battery, flicker, curves); low beam at start | Constant |
| Battery, low-battery flicker, auto-off | None |
| Spot shadow, 1024², the cookie through the shadow mask | No shadow; cookie projected directly |
| On at the press; hold > 0.25 s toggles the beam; release sooner turns it off | On at release; 0.4 s hold |
| On/off sounds | None |

## Sounds

### How the player plays a sound [V]

`actor->vt+0x98(item, instanceList, switchVar, switchValue, kitRank)` goes to the first-person puppet (`PA+0xBC`, `HumanPuppetFPS`) via `0x1025C000`, `0x10274DE0`, `0x10039F00` and `0x1003A1C0`.

- **The kit** is the puppet object's sound-kit component of that rank, type `0x16` (`FUN_10039B30`). The puppet object is `Puppet_HM_First.obj` (`A8D00496`).
  - Rank 0 is `Puppet_HM_First.skm`, which uses `PC_Gen_Sfx.snk` (`8B00FDA5`): effects.
  - Rank 1 is `Puppet_HM_First_Voice.skm`, which uses `PC_Male_Gen_02.snk` (`8B00F46D`): the voice.
  - Both are play mode 0 (bank only), so **no condition graphs are needed** for the player.
- **The switch.** If `switchVar ≥ 0`, it first sets the switch variable (`slib::ai` vt+0x4C → `0x5CAD00`: per owner, 0 = global).
- **The play.** `SND_Play(kit, item, owner, flags)` (ABI 1538). It's not restarted while the same item is still playing in that instance list (`FUN_10039C30`).
- **After each play**, instance parameter 10 is set from `puppet+0x270`. Its meaning is unknown, and ragdolls clear it.
- **Parameter ids** (`slib::ai` vt+0x88, `SND_InstanceParamSet`, exe `0xC32B90`):
  - `0x6E..0x7D` are instance parameters 0–15 (user-insert sources 3–18);
  - `0x96..0xB5` are global parameters 0–31 (sources `0x13..0x32`; the table at `0xD9C794`).
  - In both cases source = id − `0x83` ([formats/sound.md](formats/sound.md), user inserts).

### Footsteps [V]

**Cadence.** Steps are timed by speed, not by animation events (`HumanPuppetFPS` `FUN_10075D60`, from the puppet update `0x10074AE0`):

```
if not on the ground (puppet+0x234 > 0) or state & 0x400: tStep = tSpin = 0; return
v = speed (puppet+0x264)
if v <= 1e-7:                                         // turning in place
    d = FPS_spinning_FootstepsDelays(|turn speed|)
    tSpin = d > 0 ? min(3600, tSpin + dt) : 0
    if d >= 0 and tSpin >= d: tSpin = 0; every ScuffFrequency (2)th step is a scuff (type 4), else type 0
    tStep = 0; return
d = FPS_FootstepsDelays(v)                            // <= 0: no steps
tStep = d > 0 ? tStep + dt : 0
if d >= 0:
    if tStep >= FolleyDelay (−0.05) + d and !foleyDone: foley (run ? 10 + side : 6 + side); foleyDone = 1
    if tStep >= d: step (run ? 8 + side : side); tStep = 0; foleyDone = 0; side ^= 1; tSpin = 0
```

- "Run" is gait `+0x2B0` == 1.
- The foley plays 0.05 s *before* each step.
- The step delay curve (`FPS_FootstepsDelays.crv`, `6D003B13`), by speed:

  | Speed | Step delay |
  |---|---|
  | below 0.4 m/s | no steps |
  | 0.4 m/s | 1.25 s |
  | 2 m/s | 0.66 s |
  | 3.2 m/s | 0.44 s |
  | 5.2 m/s | 0.30 s |
  | 8 m/s | 0.22 s |

- Turning in place (`FPS_spinning_FootstepsDelays.crv`, `A8D01585`): nothing below 0.25 rad/s, 1.04 s down to 0.18 s at 5 rad/s.

**Step type to `PC_Gen_Sfx` item** (`FUN_102745D0`; the sound plays at the puppet object's position, not at the feet):

| Type | Item | Sound |
|---|---|---|
| 0 | 0 | `Walk_L_SWITCH` |
| 1 (and other unlisted types) | 1 | `Walk_R_SWITCH` |
| 8 / 9 | 2 / 3 | `Run_L` / `Run_R` |
| 4, 5 | 4 | `Scuff_SWITCH` |
| 6 / 7 | 70 / 71 | `PC_Fol_Walk_L` / `_R` |
| 10 / 11 | 72 / 73 | `PC_Fol_Run_L` / `_R` |

**Surface** (`FUN_10274760`):

```
if not in water (puppet+0x28C) or depth (+0x294) <= 0.01:
    m = GroundRay(pos + 0.3·up, −up); if m < 1: m = the last material (+0x1F4)    // 0 "Generique" = no hit
elif water type (+0x29C) is 0x12 or 0x13: m = depth <= 0.36 ? 22 : depth <= 0.72 ? 18 : 17
else: m = 18
play(item, switch Material (4) = m, kit 0)
if a wet counter ((DAT_1038d7b4+0x84)+0xDC) > 0: also item 14 (PC_Fs_Male_Walk_WetAdd) [I: rain]
```

**The ground ray** is `FUN_102A9050` on the `GMatManager`.
- **Segment:** it starts at `start − 0.5·dir` and runs `dir × m_Direction_CoefAdd` (1.5) long, so a footstep's ray goes from pos + 0.8 to pos − 0.7 in z. It ignores the puppet.
- **Query:** it goes through `physics::Interface` (exe `0x644330` → `0x7336A0`). The first hit's `vt+0xC` (`0x7347D0` → `0x645540`) returns the surface's sound id:
  - on mesh collision (shape type 5), the triangle's element → the object's `.mat` → `.mta` `+0x20`, the field `MAT_SoundTypeIdGet` (ABI 648) reads (the `.mta` loader `0x54CAF0` stores it from data offset 18);
  - on other shapes, the shape's own sound id at `+0x14`.
- **The id** is a value of the **Material** switch variable (`Variables_SWITCH.sva` `87006F2A`, variable 4, 54 values). Some: 0 Generique, 1 Dirt, 2 Gravel, 3 Sand, 4 Concrete, 5 Metal_Hard, 7 Metal_Hollow, 10 Wood_Hard, 16 Porcelain, 30 Carpet, 34 Plastic_Boomy, 50 NONE.

**Speed.** `HumanPuppetFPS` vt+0x6C (`FUN_1007AEC0`) sets **global 11** every frame: the speed, or −|turn speed| while standing. The footstep MODEL sets map it through:
- `PC_Fs_Male_Walk_Vol.crv`: −8 dB when still, 0 dB at 5 m/s;
- `PC_Fs_Male_Walk_Pitch.crv`: pitch ×1.053 to ×1.2.

### Other movement sounds [V]

- **First move** (`FUN_10100CC0`): when |v|² > `m_FoleyWalkFirstMoveSpeed` (0.7, compared squared) and the timer is armed:
  - it plays item 69 (`PC_Fol_Walk_FirstMove`) and forces a footstep on the next frame;
  - it re-arms after 2 s (`FirstMoveTime`) at or below that speed.
- **Crouched breathing:** when moving starts while crouched, voice item 15 (`ONO_CROUCH_BREATH_SRVM2`). It stops when not crouched or when the speed drops to ≤ 1e-4.
- **Landing** (`FUN_100DB340`):
  - It tracks air time.
  - On touchdown it casts `GroundRay(pos, down)` (pos + 0.5 → pos − 1.0).
  - If the air time is over 0.25 s and `+0xC70` is set:
    1. a rumble/shake (`FUN_100E31B0(0xC, 2, −2, 0)`) [I];
    2. **global 10** = the fall height (`+0x304` − z), which drives `PC_Fs_Male_Land_VolFStrengh.crv`: −10 dB at 0 m, 0 dB at 10 m;
    3. item 5 (`Land_SWITCH`) with the Material.

  Some states clear `+0xC70` and so silence the next landing.
- **Fixed items:**
  - jump: item 10 `PC_Sfx_Male_Jump`;
  - crouch enter: item 74 `PC_Fol_Crouch` plus voice 14 `ONO_EFF_CROUCH`;
  - crouch exit: item 74;
  - fall: voice 24 `ONO_FALL`;
  - U-turn: item 77.
- **Running into a wall:** voice 1 `ONO_RUN_COLLISION`, once per contact. It needs a DYN wall report with the wall normal · facing < −0.95 and a height difference > 0.3.
- **Vault and climb** sounds come from animation signals (`ACT_CurSignalSound*`), not fixed calls [I].

### Stamina and breathing [V]

**Stamina** (`FUN_100E09F0`), st in 0..1 (`+0xC34`):
- **Rates:** running drains 0.125/s; it refills 0.2/s after 2 s (`.reflx`).
- **The low flag:** set at st ≤ 0 and cleared at st ≥ 0.15.
- **The Stamina switch (10):** 0 at st ≥ 0.5, 1 at ≥ 0.2, 2 at ≥ 0.1, else 3. No player set uses it.

**Breathing** (`FUN_100E0D60`, voice kit, every frame):

```
if low:          play item 2 (ONO_RUN_BREATREC_SRVM2)
elif running:    play item 0 (ONO_RUN_BREATH_M2)
elif st < 1 and item 0 or 2 is still playing: let it finish
else: stop
then instance parameter 5 = stamina    // Vol_Stamina.crv: 0 dB at st ≤ 0.16 … −15 dB at 0.9, −100 at 1
```

**Normal or panic.** Every voice ("ONO") multi-player switches on **MC_State** (variable 7): 0 Normal, 1 Stress (the panic sets). The enemy manager (`FUN_10292D70`) sets Stress when a zombie in state 1 or 2 (aware or attacking) is within its radius. The same function sets:
- global 1: the distance to that zombie; 100 when none, easing back after 3 s. The Safe House buzz's `VolZmbDist` insert reads it.
- globals 2 and 3: how many enemies are registered, and how many are threatening.

While `PA+0xCC4` is set, voice item 4 (`ONO_ISANXIOUS`) plays.

### Heartbeat [V]

While 0 < health < 0.2 × max and the list is idle, item 34 (`MC_Fol_HeartBeat_NoMoreLife`) plays. Its multi-player plays the set and the scene mix `Smx_NoMoreLife_HeartBeat.smx`, a mix snapshot. The set's time insert fades it: 0 dB until 4.9 s, −5.9 dB at 10 s.

### Safe House resources

**Torch sounds** (`PC_Gen_Sfx.snk` items 40–43, −6 dB, bus 11 GPE, 2D):
- 40 `Gpe_Flashlight_On.set` (`91D0141E`), 41 `…_Off.set` (`91D01420`): played by `SetOn`;
- 42 `…_Buzz_Lp.set` (`91D0141F`; its user insert reads global 18): never started by the player code;
- 43 `…_Glitch.set` (`91D01421`): dead, as above.

**Footstep switch multi-players:**

| Item | Multi-player | Key |
|---|---|---|
| 0 | `Walk_L` | `8B00FE40` |
| 1 | `Walk_R` | `8B00FE3D` |
| 2 | `Run_L` | `8B00FE41` |
| 3 | `Run_R` | `8B00FE3E` |
| 4 | `Scuff` | `8B010602` |
| 5 | `Land` | `94D01645` |

MODEL parents: `8B0101DB` (−13 dB, bus 20 PC_Foleys) and `B0D02A9F` (landing; spherical 2 / 11 / 30 m).

**Floor materials** (the `.mta` sound ids of the Safe House worlds):

| Sound id | Materials |
|---|---|
| Concrete 4 | the hub floor, lino and granite tiles, broken floor, basic ground, manhole |
| Carpet 30 | `CarpetFloor` |
| Metal_Hollow 7 | `LT_Stairs` |
| Wood_Hard 10 | wood boards, plywood |
| Porcelain 16 | `Floor modern tube` |
| Plastic_Boomy 34 | `Pl_LoU_WetFloor` |
| Dirt 1 | ground dirts, `CrackDirt_floor` |
| NONE 50 | `LA_Grd_LoU_DirtBandsTile01_DA` |

**Their sets:**
- Concrete: Walk `8700747D` / `8B00FE8A`, Run `8B010099` / `8B00FF6C`, Land `94D0119B`.
- Carpet: `8700747A` for walk and run, Land `94D0119F`.
- Metal hollow: Walk `8B01027D` / `7E`, Run `8B01027B` / `7C`, Land `91D005BD`.
- Wood: Walk `8B0115FE` / `FF`, Run `8B011602` / `03`, Land `94D0119D`.
- Porcelain: Walk `DDD03169`, Run `DDD03176`, Land `DDD0317D`.
- Plastic: Walk `DDD0316C`, Run `DDD03178`.
- Scuff: always `8B010603`.

**Foley:**
- 69 first move;
- 70–73 walk/run left/right (for example `PC_Fol_Walk_L.set` `8B00FF08`, −23 dB);
- 74 crouch, 75 jump, 76 land, 77 U-turn;
- 10 `PC_Sfx_Male_Jump` (`94D0119A`);
- 14 wet add (`8B00F505`).

**Voice** (`PC_Male_Gen_02.snk`, parent `DIAL_ONO_Mod.set`: bus 25 PC_Ono, one at a time):

| Item | Sound | Normal / panic sets | Notes |
|---|---|---|---|
| 0 | run breath | `8B00F24F` / `4ED00900` | instance parameter 5 → `Vol_Stamina.crv` |
| 1 | run collision | | |
| 2 | recovery breath | `8B00F255` / `4ED008FC` | |
| 4 | anxious | | |
| 14 | crouch effort | | |
| 15 | crouch breath | `4ED00902` / `8B0107CA` | source 2 → `Ono_CrouchBreath_VolSpeed.crv` |
| 24 | fall | | |

**Heartbeat:** item 34, set `91D0059E` plus the scene mix `91D005A0`.

## Engine calls used

| API | ABI | For |
|---|---|---|
| `OBJ_Duplicate` | 1080 | spawning the torch |
| `OBJ_MDFGet` | 1105 | the torch's lights (`obj, 9, 0, k, 0`) |
| `MDF_Getf` / `MDF_Setf` / `MDF_Seti` | 656 / 668 / 669 | light intensity (param 1), enable (int param 2) |
| `TIME_Get` / `TIME_GetDT` | 1616 / 1617 | hold timer, frame dt |
| `MTH_FloatCurve` / `MTH_FloatCurveMaxXGet` | 746 / 748 | every curve |
| `SKL_GlobalGet` | 1891 | the head joint's matrix |
| `OBJ_MdfCountGetByType` / `OBJ_MDFGetByID` / `MDF_OwnerGet` | 2478 / 1106 / 665 | the puppet's sound kits (type `0x16`) |
| `SND_Play` | 1538 | every sound |
| `SND_InstanceIsPlaying` / `SND_InstanceStop` | 1517 / 1528 | instance lists |
| `SND_InstanceParamSet` | 1522 | globals: `0xA0` fall height, `0xA1` speed |
| `DYN_HasWallReport` / `DYN_ReportGetV` | 416 / 426 | the wall-bump breath |
| `slib::ai` vt+0x4C / +0x88 / +0x90 | interface | switch variable; instance or global parameter; (unknown, per play) |
| `physics::Interface` vt+0x1C / +0x84 / +0xBC / +0xF4 | interface | the ground ray |

**Our `snd` module still lacks:**
- playing a bank item by index;
- switch variables (global and per owner) for switch multi-players;
- instance parameters;
- the pitch target (the footstep sets use it);
- scene-mix snapshots (the heartbeat).

User-insert source 2 is fixed: the instance's velocity length, 0 while nothing moves.

## Open questions

1. **The head joint's axes.** Is +Y the view direction, and does X put the torch left or right? Resolve bone `0x9FD413BF` in the arms skeleton, or compare with a retail torch screenshot.
2. **The `.reflx`-over-`.rflxi` merge.** It's inferred from missing fields; the loader isn't traced.
3. **Mesh-collision materials** (`0x645540`): which `.mat` (the collision object's or the visual's) and how `0x6457C0` maps a triangle to an element. The walking player's surface comes from DYN reports instead: field 202, the layer-1 sound material of the COB triangle ([formats/physics.md](formats/physics.md), 2.7); how that relates to the footstep ray's `physics::Interface` hit is open.
4. **A switch value without a child:** what a switch multi-player does then (Material 50 NONE is used by one Safe House floor).
5. **Unknowns:** instance parameter 10 set on every puppet sound; `slib::ai` vt+0x90; flag `0x10000` on the spots; the wet-add counter.
6. **Buzz and Glitch:** whether scripts start them, since they're dead in the player code.
7. **Update order:** the torch update against the puppet's `SKL_GlobalGet`, which decides whether there's one frame of lag.
8. **Torch shadow casters:** whether the arms and weapon cast into the 1024² torch map.

## Implementation order (suggested)

1. **Torch as data.** Load `PC_SpotLight.obj` and its seven lights, placed with the exact offset and slerp rule (from a camera stand-in until the arms exist). Add an intensity hook per beam, start on the low beam, and keep the specular light always on. Turn on the regular spot shadow (level 2) for the torch, then remove `setTorch`.
2. **Torch logic** mirroring `0x100E36F0`: the battery, the blink curve, the input timing (0.25 s), SetOn / SetBeam, and the curve modes behind a script-style API.
3. **The `snd` additions** above, then the torch's on/off sounds.
4. **Footsteps:** the speed-driven timer, alternation and foley. The material comes from a down-ray against the collision (the render `.mta`'s `+0x20` until COB lands), with global 11 = speed.
5. **Landing, jump and crouch sounds** (global 10 = fall height), plus the first-move foley.
6. **Stamina and breathing** (MC_State stays Normal until there are zombies), then the heartbeat and its mix snapshot once there's health.
7. **With zombies:** the enemy manager's globals, Stress, and the torch stimulus.
