# The player

Research for engine milestone 1: walk the Safe House in first person. Sections:

- the objects the player is made of, and the spawn;
- movement, the camera, crouch, vault and ladders, and the PC controls;
- the flashlight (the "accurate flashlight");
- the player's sounds.

Physics and collision are in [formats/physics.md](formats/physics.md) (COB, DYN, zones, queries) and [formats/motion.md](formats/motion.md) (rigid bodies, ragdolls); animation (the action kit, the puppet's actions, the Edge animations) in [formats/animation.md](formats/animation.md).

**Conventions**
- Addresses `0x10xxxxxx` are in the gamecode (`AInative/bin/dll/Rabbids.win32.f.dll`); the others are in `ZOMBI.exe`.
- [V] means read in code or data; [I] means inferred.
- `PA+0x…` is a field of `rabbids::PlayableActor`, the player: class hash `0x6AFBA810`, size `0x1038`.
- The tuning values come from reflection data, [formats/reflection.md](formats/reflection.md):
  - class defaults in `rabbids_PlayableActor.rflxi` (`46D02608`);
  - the player's own values in `PC_Actor.reflx` (`A8D00068`, in the player kit world `_kit_PC_character`, `Wor_F6000AA9`);
  - the first-person puppet's (speeds, DYN values, IK) in `Puppet_HM_First($38D)_1.reflx` (`38D02008`), **not** `Puppet_HM_First.reflx` (see Objects);
  - the camera's in `CineCAM_mesh.reflx` (`A8D000EB`), the key bindings in `Mng_Player.reflx` (`F6000B6D`).
- Curves (`.crv`) are `k3d::Curve`, evaluated like the exe's `0xB61450`.

## Objects and frame order

All in `_kit_PC_character.wor` (`F6000AA9`) unless noted [V]:

| Object | What it is |
|---|---|
| `PC_Actor.obj` (`A8D00067`) | The controlled object: AI `rabbids::PlayableActor` (size `0x1038`, registration `0x100E88A0`), no DYN, no visual. |
| survivor visual + `Player_Fixed_Part_First.obj` (`38D01FF5`) | The body ("puppet"). `0x102BC930` duplicates the survivor template (Casual: `Casual_First_H_M_Reg_Test.obj`) and copies in the fixed part's modifiers: ZDE 11/4/13/14, MTN 0/1, DYN 0, ACI 0 and AI 0 = `Puppet_HM_First($38D)_1.reflx`, class `rabbids::HumanPuppetFPS` (size `0x838`). |
| `Puppet_HM_First.obj` (`A8D00496`) | Named in `PC_Actor`'s puppets, but `SetupPuppets` (`0x100E47B0`) uses it only if it's already a duplicate, so the story mode doesn't use it. Its values (3.1 / 5.5 m/s) don't apply [V code, I runtime]. |
| `CineCAM_mesh.obj` (`A8D000E9`) | The camera: AI `CAM_PlayableActorCamera`, duplicated per player (`0x102DC1D0`). |
| `PC_SpotLight.obj` | The torch (Flashlight below). |

The actor holds the puppet at `+0xBC` and the puppet the actor at its `+0xBC`; the camera is at actor `+0xBC4`. There's no parent hierarchy: the puppet's apply and render ranks are the actor's + 1.

**Per frame** [V]. The exe's object pass (`0x601010`) runs the objects by apply rank (`mu8_ApplyPrio`), and `0x63D530` applies each object's components in list order: none of these has modifier flag `0x800`, which would defer it to the later apply pass (`0x601280`; component flags are the file's `0x25` | `0xA`, `0x6ECC80`). The ranks: `PC_Actor.obj` 10; the puppet the actor's + 1 = 11 (`0x10274B00`); the camera 50 (`0x10190E80`). The puppet's list comes from `0x102BC930`, which inserts the fixed part's components by index into the survivor's (skeleton, table, `Shape_Manager` AI): ZDE 11/4/13/14 at 2..5, MTN 0/1 at 6/7, **DYN at 2**, the action kit at 9, **the AI at 3** (`0x631F60` → `0x633F70`, an insert). So the puppet's order is skeleton, table, DYN, AI, ZDEs, MTNs, action kit, `Shape_Manager`, sound kits, the same as `Puppet_HM_First.obj`'s file order.

1. **The actor** (rank 10, `PC_Actor.ai`, vt+`0x1C` → +`0x48` / +`0x4C` / +`0x50`):
   - the controller's explore state (`0x100ED280`) reads the move input (`0x100EEBC0`, desired velocity → actor `+0x864`) and the look input (`0x100EFA70`, yaw → `+0x880`, pitch → `+0x894`);
   - the walk (`0x100F5A50`) or run (`0x100F6020`) behaviour builds a move command (the new sight, the look, a velocity relative to the actor);
   - the post update (`0x102531D0` → `0x1025B300`) resolves it into a target block and copies it to the puppet's `+0x68` (vt+`0x110`, `0x10072770`).
   The move input builds the direction in the **actor's** axes (its object's vt+`0x24` / +`0x2C`) and the strafe factor against the **puppet's** sight; the behaviours turn the actor's axes by the yaw.
2. **The puppet** (rank 11):
   - its **DYN** applies (`0x74DA20` → `0x7BEC80`) with the speed and traction the steering set **last frame**;
   - its **AI** update (vt+`0x1C` → `0x10271390`): the ground timer (`0x10272690`, `+0x234` = 0.1 s while the DYN has a ground report), then `0x1007AEC0`: the sight steering turns the body to the target's sight (`0x1027F1E0` → `0x1027E6E0`, at once for the player, Camera), `+0x268` = its yaw rate, the view's pitch from the target's look, `+0x26C` = the pitch rate; then the animation's action (`0x1007A8A0`);
   - its **action kit**, and right after it `Callback_Action_AfterApply` = `0x10074AE0` (registered for the class in `0x1007BC20` as `0x10073C00`; the puppet's init `0x1007B560` hooks it onto the action kit, `+0xE4`, with id `0x2FFFF`, and `0x63D530` runs a component's `0x2FFFF` callbacks right after its apply, `0x63E7F0`): the steering (`0x1027F580` → `0x10280FE0`) measures what the DYN just did and accelerates toward the target, `0x1027FAF0` → `0x1027FB50` pushes the values and speed into the DYN for its next apply; the footsteps (`0x10075D60`); the first-person IK (`0x10079530`); `SKL_GlobalGet` caches the `CamProp1` matrix (`+0x6D8`) [V: `0x10074AE0` calls them in this order].
3. **The camera** (rank 50): `0x10195AC0` → `0x10190C40` reads the head frame through the actor's camera target (actor `+0x30`, vt+0 `0x10051070`) → puppet vt+`0x15C` (`0x10074C50`), which calls `SKL_GlobalGet` again: the object's matrix after this frame's DYN move and turn, with the bones the IK set. Then the viewport (`0x102E0A60` field of view, `0x102E0C10` view matrix).
4. **The end of the object pass** (`0x601010` → `0x4632E0`, after every object applied): the user manager (`LyNUserManagerInterface`, the DLL's `0x1039A0CC`) calls its listeners of event `0x2000` (their vt+`0x40`), in the order they registered. The actor's (`+0x378`, registered by its vt+`0x18` `0x100E7280` on its first apply) runs the torch (`0x100E7C30` → `0x100E36F0` with TIME's dt; Flashlight), so the torch reads this frame's head joint. The puppet's (`+0x300`, `0x1007B520`) casts its water ray (`0x1007B6D0`, not implemented).
5. After the passes (the object pass, the later apply pass `0x601280` and the world's events 6 and 3), the world's `0x610BE0` sets every object's old transform to its current one, which the next DYN apply sweeps from. It includes the turn, which came after the DYN. (A DYN ground contact puts the old transform's rotation back, [formats/physics.md](formats/physics.md) 2.4: had the turn come before the DYN, it would be undone every frame.) Then MOTION steps (`0x647E00`).
6. The world's callbacks of **event 1** run (`0x603290` → `0x6056B0(1)`), among them the actor's `rabbids::Entity::AfterPhysics_CB`, which the Entity's start (`0x10256290` → `0x1025CA20`) hooks there through `ai::EngineInterface` vt+`0x4C` (list 0, event 1; `0x6DA230` → `0x60C860`) [V]. It (`0x1025AD50` → `0x1025B8B0` → vt+`0xC0` = `0x1025B140`, with TIME's dt):
   - moves the actor's object by what the puppet moved since the last call (`+0x188`, set at the placement `0x10255A20`), less the steering's correction (puppet `+0xC0`, zero without a target error), and gives it the puppet's sight and banking (object vt+`0x30`), so the next frame's actor axes are the puppet's after this frame's turn;
   - calls the puppet's vt+`0x80` (`0x10275160`): its animation's signals (vt+`0x54` → `0x10071D10` → `0x10271420`: the sounds of list 2000, the footsteps of list 1002; [formats/animation.md](formats/animation.md) 3.6; then `0x10074860`'s own part, the outfit's lower body shown or hidden, [formats/visual.md](formats/visual.md#the-first-person-body)), then `0x10275000` (the stop-on-out sounds' lists that ended dropped).
7. Event 4; SLib's update; then before the frame renders (`0x63BC00`): the visible objects' modifiers get their vt+`0x3C` (`0x63B910` → `0x63B9C0`: the action kits drop the signals that ended and zero the others' weights; the puppet's table puts the outfit's objects at their bones, `0x69E7C0`), and the objects' changes are handed to their modifiers (`0x610AE0`): the torch's lights take its new matrix ([formats/lighting.md](formats/lighting.md), Lights of run-time objects), the puppet's skeleton hands its object's matrix to the skinned arms (`0x6382C0`, [formats/visual.md](formats/visual.md#skinned-meshes)).

So the input reaches the DYN one frame after the move input reads it, and the steering's target is one second ahead of the puppet's position **before** this frame's DYN move (`0x1025B300` resolves the relative move at the actor's position, `0x10280FE0` measures from the puppet's current one).

## Movement

### Keys to stick (`0x10004860`) [V]

W (action 26) sets y = +1, else S (27) sets y = −1; D (29) sets x = +1, else A (28) sets x = −1. W beats S and D beats A. On PC the input is controller type 1, so tweak index 0 of `m_MoveTweaks`, `m_RotationTweaks` and `m_ViewTweaks` applies.

### Move input (`0x100EEBC0`) [V; axis signs I]

```
v *= Calib (null: 1); if !canMove: v = 0; else a per-axis deadzone of 0.2
a  = |MTH_VecAngle((|v|, 0, 0), v, Z)|, from the X axis, folded to 0..90°;  a' = AxeConvertionFromPadAngle(a)
v  = MTH_VecRotate((|v|, 0, 0), ±a')          (unfolded; the stick keeps its quadrant)
s  = per-axis blend toward v: s += (v − s)·min(1, BlendOnJoyForMove (15)·dt)   (s == 0 snaps)
mag = |s|; ang = angle(s, fwd)
run = mag >= 0.8 and s.y > 0.001 and Run (action 2) held and stamina not low and not crouched and CanDo(0x2D)
if run: mag = 1; strafe = RunStrafeAngleFromPadAngle(|ang|)     (applied if mag > 0.001)
else:   strafe = StrafeAngleFromPadAngle(|ang|)
k   = SpeedFactorFromPad(mag) · puppet max speed (this frame's gait) · (per-frame speed modifiers, ctrl+0x78)
dir = normalize(world(rotate(fwd, ±strafe) · mag))
timer (ctrl+0x44) += dt, capped at 1; reset in the air, when not moving, or when dot(vel, dir) < 0
k  *= SpeedFactorFromStrafe(acos(sight · dir))
k  *= in water ? SpeedFactorInWater(depth) : in the air ? 0.95 : SpeedCoefFromTimerSinceMoved(timer)
accel scale (puppet+0x514) slews at 4/s toward 0.3 in the air, else 1
actor+0x864 = dir · k
```

- **Conventions** [V]: `MTH_VecAngle(a, b, axis)` (exe `0xB6BCD0`, and the DLL's `0x10300540`) is the signed angle from a to b, positive counter-clockwise about the axis, π/2 for a zero vector. `MTH_VecRotate` (`0xB6C9A0`, and the DLL's `0x10301500`) turns clockwise: its sine term is (perp × axis). The per-axis blend snaps when the stored value is 0, so a key press reaches the full stick on its first frame; on release it decays by min(1, 15·dt) per frame and the pad curve gives exactly 0 below 0.1, after about 8 frames at 60 fps.
- **"In the air"** [V] is the actor's vt+`0xCC` → the puppet's vt+`0x164` (`0x10274000`): the ground timer `+0x234` is 0. The puppet's AI update sets it to 0.1 whenever the DYN has a ground report and counts it down by dt otherwise (`0x10272690`, which also keeps the report's normal and speed at `+0x238` / `+0x244`). So a contact lost for less than 0.1 s changes nothing here: no 0.95, no timer reset, no slew toward the air's 0.3. (The footsteps read the same timer; the landing IK doesn't, see Camera.)
- **The speed modifiers** (ctrl `+0x78`, open question 7) [V]: the hand-to-hand bash behaviour (`0x101001D0`) pushes `hthCoefFromTime_Move(t)` into it, and `hthCoefFromTime_Rotate(t)` into the rotation's list at `+0x68`; the explore state clears both counts at the end of every frame.
- **Crouched:** the walk behaviour multiplies by `m_Crouch_SpeedFactor` (0.5) while crouched (behaviour `0x46`); crouched always walks, never runs.
- **Max speed** (`0x1027E370`), by mode: climbing → WALL_CLIMBING, crawling → CRAWLING, aiming → AIMING × the weapon's factor, running → RUN, otherwise NORMAL; × SpeedVariation (1) × scale (1).
- **Steering** (`0x10280FE0`, in the puppet's AfterApply, after its DYN applied): the target is one second ahead of the puppet's position before this frame's DYN move, at speed |v| [V]: the walk and run behaviours give a relative move (`0x1025A360`, type 2) and its speed (`0x1025A590`); `0x1025B300` resolves it at the actor's position (`0x1025A840`: T.pos = position + v, arrival radius `+0x20` = 0) and takes T.speed = T.cruise = |v|. The velocity change per frame is clamped to `ACCEL·dt`, or `DECEL·dt` when it opposes the DYN's measured velocity, snapping to 0 instead of overshooting. Without a command the speed decays by `DECEL·dt`. In detail [V]:

  ```
  0x10280C60: v0 = the DYN's speed after this frame's apply (DYN_SpeedGet), z dropped (STEERING_ON_Z
              off); it's also what the puppet reports as its velocity (vt+0xB0: +0x1D4 · +0x1FC), which
              the next frame's move input reads
  GoTo:  dv = T.speed − s0;  distAccel = dv²/2A (dv > 0) or distBrake = dv²/2D, with A, D = ACCEL, DECEL × accel scale (+0x210)
         d = T.pos − pos; need = |d|/dt; dir = d/|d| (or the current direction)
         if distBrake <= |d| or dir · curDir < −1e-4:
             s = |d| > distAccel ? (T.speed >= SPEED_ZERO ? T.cruise : min(T.cruise, need)) : T.speed
             s = min(s, max speed); want = dir·s
             step = want − v0 limited to A·dt (D·dt when (want − v0)·v0 < 0 and s0 > 0)
             if the result reverses v0 and the step is shorter than a component of v0: v = 0
         else (braking): s = max(0, s0 − DECEL·dt) (unscaled), exact speeds in the last frames
  no command (0x102808F0): s = max(0, s − DECEL·dt);  then 0x10280A50: s = min(s, max speed)
  ```

  Since d = v − (this frame's DYN move), a tiny command can put the target within one frame's travel: on a reversal the blended stick passes near 0 for a frame, and the braking branch then sets the speed that just reaches the target (D then A: 2.548, 2.239, **1.738**, 1.429, … m/s, a 0.50 drop where the decel alone gives 0.31).

  Max speed (`0x1027E370`) is the mode's `STEERING_SPEED_MAX_*` × its `SpeedVariation_*` coefficient (`CruisingSpeedVariation`, `CoeffMin`..`CoeffMax`: 1..1 for every player block) × the scale `+0x214`; the running flag `+0x20E` follows the gait (`+0x2B0`).
- **Into the DYN** (`0x1027FB50`, every frame, for the DYN's next apply): friction (10, 10, 1), friction model 0.1 / 0.1 / 1.0, flags `0x40`, max step 0.3, wall cosine cos 47° (0.681998, overwriting the `.dyn` file's cos 35°), traction = friction × v, speed = (v.x, v.y, the DYN's own z speed), gravity (0, 0, −9.81), ZDM 0 enabled. Near-still on the ground, the z speed is clamped to 0 and MinSpeed set to dt·19.62. Details in [formats/physics.md](formats/physics.md), The player's parameters.
- **The ground snap** (`0x10282250`, first thing in `0x1027FB50`) [V]: the first-person puppet's init (`0x1007B560`) sets the steering's `+0x23C`. Then, when STEERING_ON_Z is off, the state isn't special and the ground timer has run out (`+0x234` ≤ 0: no ground report for 0.1 s), a ray goes 0.5 m straight down from the feet (`physics::Interface` vt+`0x84`: world 0 "Physics Main World", default query params, the puppet's own bodies ignored, one hit), and the hit's normal is **subtracted from the steering's direction** (`+0x1C8`), which isn't normalised again. The wanted velocity (direction × speed) so gets |v| of speed into the surface below, and 0x1027FB50 adds it to the DYN's own z speed. On a ramp's convex top edge (walking down the Safe House subway stairs, a 34.8° ramp in collision) the body leaves the slope, stays "on the ground" for the 0.1 s grace, then is pulled back down within a couple of frames, so the 0.3 s the landing needs never passes. The ray finds nothing when the surface is more than 0.5 m below, so a real drop is a fall.
- **Walking is code-driven** (`DYN_SpeedSet`), not root motion. Root motion (`0x10280320`) runs only when the puppet's flags have `0xE000`, scripted moves such as the vault [I].
- **Stamina** (`0x100E0870` / `0x100E09F0`): st in 0..1; running drains 0.125/s (Easy 0.12). A drain restarts the refill delay: 2 s, or 0.01 s when low (the low flag as it was before the drain). The refill is 0.2/s. Low at st ≤ 0, cleared at st ≥ 0.15. So about 8 s of sprint, then 2 s and 5 s to refill. The run key is held, not toggled. The refill is behaviour `0x3C` (vtable `0x1031ACEC`, update `0x101040D0`: `0x100E0870` case 3), which the explore state starts alongside whichever main behaviour it picked (idle 8, walk 6, run 7, crouch interaction 9) whenever `CanDo(0x3C)` (`0x100ED53F`–`0x100ED5A8`); the delay counts down there. So stamina refills while walking as well as standing, 2 s after the last running frame [V]. (The walk behaviour `0x10100CC0` itself neither drains nor refills.)
- **Behaviours** (`0x100ED280`) [V]: 9 when in a crouch area's interaction; otherwise, when anything moves (`+0x864`, the yaw `+0x880` or the pitch `+0x894` non-zero), 7 (run) if running (not low, the run flag, `CanDo(0x2D)`) and not crouched, else 6 (walk); otherwise 8 (idle). The run behaviour (`0x101027A0`) ends when stamina is low. The gait switch (`0x100E0780`) sets the running zoom's curve and the puppet's gait.
- **Other:** U-turn is V (action 32, `Uturn.crv`). Jump (`0x100DD520`, z velocity `m_Jump_ImpulsePowa` 4) has no PC key. Fall damage (`0x100E77D0`): `Collision_GroundPaf.crv` gives 0 below 3.75 m, then 15 → 100 up to 6 m; 6 m and more kills (`m_Fall_ToDeathMinHeight`).

**Constants** (F = `Puppet_HM_First($38D)_1.reflx`, P = `PC_Actor.reflx`, C = the class default `.rflxi`):

| Item | Value | Source |
|---|---|---|
| Speed NORMAL / RUN | **3.0 / 4.9** m/s | F |
| CRAWLING / WALL_CLIMBING / AIMING | 2 / 3 / 2 m/s | C (`rabbids_HumanPuppetFPS.rflxi`, `46D02605`) |
| ACCEL_MAX / DECEL_MAX | 12 / 18.5 m/s² | F |
| Friction ground, MinSpeed, MinTraction | (10, 10, 1), 0.1, 0.1 | C, F |
| MaxStep / MaxFloorAngleDegree | 0.3 / 47 | C / F |
| Gravity | (0, 0, −9.81) | C |
| BlendOnJoyForMove, deadzone, accel-scale slew | 15, 0.2, 4/s | P, code |
| Friction coefficient in air / stopping on ground, speed factor in air | 0.3 / 1 / 0.95 | P |
| Crouch speed factor | 0.5 | C |
| Stamina drain running / bash / push-back | 0.125 / 0.13 / 0.1 per s | P / P / C |
| Stamina refill (idle, idle and low), delays | 0.2 / 0.2 per s, 2 / 0.01 s | P |
| Stamina low / normal thresholds | 0 / 0.15 | C / P |

**Curves** (`m_MoveTweaks[0]`) [V]:

| Curve | Samples |
|---|---|
| `SpeedFactorFromPad` (`A8D0023C`) | 0 → 0, 0.1 → 0.02, 0.5 → 0.21, 0.75 → 0.50, 1 → 1 |
| `SpeedFactorFromStrafe` (`A8D0023D`, rad) | 0 → 1, π/4 → 0.942, π/2 → 0.8495, π → 0.775 |
| `SpeedCoefFromTimerSinceMoved` (`A8D00278`, s) | 0 → 0.6, 0.1 → 0.77, 0.2 → 0.89, 0.3 → 0.97, ≥ 0.4 → 1 |
| `PadValueFromAngle` (`0E00D1AF`, deg) | 22.5 → 4.6, 45 → 30.9, 67.5 → 76.4, 90 → 90 |
| `StrafeAngleFromPadAngle` (`A8D0152C`, rad) | 0 → 0, π/4 → 0.655, 1.032 → 0.927, π/2 → 1.575, π → 3.136 (one Hermite segment; the file carries a spare sample after its sections) |
| `RunStrafeAngleFromPadAngle` (`A8D004F0`) | 0.39 → 0.26, 0.79 → 0.43, 1.575 → 0.55 rad |
| `SpeedFactorInWater` (`6D002C81`) | 0 m → 1, 0.75 → 0.7, 1.5 → 0.55 |

So on the keyboard: forward 3.0, pure strafe 2.55, back 2.33, sprint 4.9 m/s. **W+D walks 53° off forward at 2.77 m/s** (S+D 2.42), not 45° [V code and engine run]: the axis conversion measures the stick's angle from the X (strafe) axis, so 45° becomes 30.9° from X, 59.1° from forward, and `StrafeAngleFromPadAngle`(1.032 rad) gives 0.927 rad. (An earlier reading measured it from forward and got 23°.) A quirk to keep.

## Camera

**Set-up** [V]: at spawn `0x102DC1D0` duplicates `CineCAM_mesh.obj`, targets the actor (`0x10190970`) and makes it the player camera (`0x1019A7C0`). Its reset (`0x10195860`) sets first person and would link `m_EmptyObject` to the bone "CineCAM_Bone", but the instance sets `m_EmptyObject` to null, so the view object is the camera object itself [V data, I effect].

**Per frame** [V]:

```
M = the puppet's head frame: SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex 0x9FD413BF = "CamProp1")   (0x10074C50)
first person: no offset, no collision (the third-person sphere cast 0x101945F0 is skipped)
orthonormalise; camera.SetMatrix(M)
viewport: CAM_ViewFocalSet(0, focal); CAM_ViewMatrixSet(viewport, camera)   (exe 0x4B5B40: rows X, Y, −Z, T)
```

- **The eye** is the `CamProp1` bone, a child of Head in `H_M_reg_Skelet.skn` (`05D190B2`, the Casual survivor's skeleton). There's no constant offset. Bind pose: (0.002, 0.054, **1.660**) above the feet, axes X right, Y forward (sight), Z up; the hips are at z 0.999. **In play the animations pose it** [V: decoded, [formats/animation.md](formats/animation.md) 5.5]: standing (the idle, `FPS_WAIT_W00`) it's at (−0.0001, **−0.2001, 1.6000**), 1.60 m up and 0.20 m *behind* the feet, still. The engine plays the animations ([formats/animation.md](formats/animation.md) 7), so its eye is the animated `CamProp1`.
- **Pitch** (`0x1007AEC0`, IK `0x10079530`) is procedural, about the camera point, and moves the neck:

  ```
  pitch = clamp(asin(look.z), m_View_VerticalLookAtMax_Down (−1.35, F), _Up (+1.0, C))    // rad: −77.3° / +57.3°
  H = rotate(owner(CamProp1), pitch, X)
  Spine2 = Spine2 · inverse(H_old) · H;  Spine2.T.y −= 0.2·pitch;  Spine2.T.z −= 0.2·(1 − cos pitch)
  ```

  So looking fully down moves the eye 0.27 m forward and 0.16 m down. Yaw turns the body at once, the same frame [V]:
  - the walk and run behaviours turn the **actor's** axes by the yaw into the command's sight block (command `+0x58`) and set its byte `+0x28` (command `+0x80`; the look block's too, `+0xB4`);
  - `0x1025B300` copies that byte to the target's `+0x50`;
  - the puppet's sight steering (`0x1007AEC0` → `0x1027F1E0` → `0x1027E6E0`, on the object's matrix through vt+`0x3C` / +`0x40`) takes the limited branch (angular speeds `+0x168` / accels `+0x16C` × `+0x218`, per axis) only when both `+0x1AA` and the target's `+0x50` are 0; otherwise it faces the target's sight exactly, with the rate = angle / dt (yaw = atan2(−x, y) of the target in the body's frame, counter-clockwise positive). The up vector slerps toward the target's at 0.5 rad/s (`0x103006B0`); the player's stays Z.
  - The camera's yaw is the body's: the head frame is the puppet's `CamProp1` (below).

  In detail [V]: the look input's yaw and pitch are per-frame deltas. The walk and run behaviours turn the body's X and Y axes by the yaw (X' = X cos + Y sin, Y' = Y cos − X sin: counter-clockwise for positive yaw), and build the look target from the current look (vt+`0xFC`, `0x1007A630`: Z turned about X by the clamped pitch, crossed with X), taken into the body's frame, turned about X by the pitch delta, and back to the world with the new axes. `0x1007AEC0` then clamps asin(look.z) into the limits, so the pitch accumulates on the clamped value. The IK's `FUN_103000A0` turns `CamProp1` about the **owner-space** X axis (it expresses the axis in the matrix's frame first) through the camera point; Spine2 follows so that the chain above it is rigid.
- **Mouse numbers** (checked in the engine): one count turns 0.0034065 rad (0.1952°) at sensitivity 50; moving the mouse right (+x) turns right, moving it away from you (DirectInput −y) looks up.
- **Mouse look** [V]: `m = IO_MouseMove()` (ABI 591); if not inverted, m.y = −m.y; m *= mouseMul, with `mouseMul = 1.5 · 1.235^((S + 50) / 5)` (integer division; S = sensitivity 5..100 in steps of 5, default 50 → 102.195; `0x1018E8F0`). Then yaw = (padYaw − m.x / 30000)·padS and pitch = (padPitch + m.y / 30000)·padS, with padS = (pad sensitivity − 50)·0.012 + 1 (default 1). That's radians per frame, with **no smoothing, no acceleration and no dt**: 0.0034065 rad (0.195°) per count at the defaults. The rotation tweaks' curves, blends and `rotationRunningCoef` (0.85) act only on the pad part.
- **Field of view** [V]: `focal = cam+0x34 · m_Focale_Current (1.0) · FOV option (degrees) · π/180` (`0x102E0A60`), clamped to 0.05..2.8 rad (`0x64A190`). The option defaults to **60** (menu 40..60 in steps of 5). The projection (D3DX PerspectiveFovLH) takes it as the **vertical** field of view (`K3D_VerticalCentering` 1): 60° vertical, 91.5° horizontal at 16:9. The engine's default `Camera::fovY` is 1.05 rad (60.16°); the game's is exactly π/3.
- **Running zoom** (`0x100DCE10`): `cam+0x34` = 1/z, with z moving toward `RunningZoomIn` (1.0 → 1.1 over 0.6 s) at most π per second while running, and back with `RunningZoomOut` (1.1 → 1.0 over 0.3 s). Running FOV ≈ 60 / 1.1 = 54.5°. Aiming doesn't change the FOV.
- **Near / far:** the settings' camera block, 0.03 / 1500 (as the renderer does already).
- **Head bob:** none procedural; it comes from the first-person animations (`HumanFPSActionKit.ack`, `A8D000D5`) moving `CamProp1` [V: [formats/animation.md](formats/animation.md) 5]. Walking plays action 38 `Weapon_Move`, a blend of a slow and a fast walk by p = (speed − 0.5) / (max speed − 0.5) and of a breathless walk by the stamina (`0x1007A8A0`); standing plays 39 `Weapon_Wait_WithBreathless`, 0.2 s crossfades between them. At 3 m/s and full stamina the eye bobs between 1.5933 and 1.6400 m (4.7 cm) every 0.536 s and sways ±1.5 cm sideways over the 1.072 s cycle; at 1 m/s 2.2 cm and ±0.95 cm over 1.49 s. The normal walks don't turn the view. (What requests 38 and 39 isn't traced: animation.md 5.4; the engine stands in, deviations.md T15.)
- **Procedural IK on the camera** [V]:
  - Run roll (`0x10078E90`): while running, the roll moves toward −sign(yaw speed)·`RunRollEffect_AngleFromRotationSpeed`(|yaw speed|) (0 → 0.043 rad at 3.5 rad/s) at curveMaxY·dt/1.75, about Spine2's forward axis (its owner rotation's X' = X cos r − Z sin r, Z' = Z cos r + X sin r). It turns Spine2 before `CamProp1` is read, so the camera rolls with it; the yaw speed is puppet `+0x268`.
  - Landing (`0x10077E10`): after more than 0.3 s in the air, coef = `Landing_Coef`(max(0, −vz)) (0..7 m/s → 0.1..1), and the hips' z gets `Arms_Landing_Hips(t)·coef` (0 → −0.40 at 0.125 s → +0.04 at 0.375 s → 0 at 0.5 s). The Hips bone is a root, so Spine2 and the camera move with it. `0x10076760` advances t by dt and ends it (t = coef = −1) past the hips curve's length [V]. Here "in the air" is vt+`0x180` (`0x1007A570`): no ground report in the DYN's last apply (`DYN_ReportGetI(dyn, 0, ground, field 206)` is 0), with no grace time; the air time `+0x734` adds dt while in the air and is cleared on the ground; the landing also needs the actor's `+0xC70` and the puppet's state flags (vt+`0x118`) without `0x20`.
  - **What reaches the camera and what doesn't** [V]. The IK (`0x10079530`) runs, in order: the hand IK (`0x10077BB0`, `SKL_LocalSet` on the arms); the crouch and landing hips (`0x10077E10`, `SKL_OwnerTranslationSet(Hips)`); the run roll and the strafe tilt (`0x10078E90`); the arm offsets (`0x10076760`); the pitch (and the shot recoil) on `CamProp1` with Spine2 following; the deep-water shoulders; the forearms' look-at (`0x10077610`, `LeftForeArm` `89B93A80` and `RightForeArm` `7257A1AA`, bones at `0x10322AD0`). `SKL_OwnerSet` stores a bone's local matrix against its parent's owner matrix (exe `0x71A050`), so a child follows its parent's later changes.
    - `0x10078E90` rolls Spine2 (the run roll), then reads `CamProp1`'s owner matrix, then applies the **strafe tilt** to Spine2 only: `+0x720` blends toward the body's local lateral speed (the measured velocity through `OBJ_VecGlobalToLocal`, x) at min(1, `m_IK_Straff_Blend` (6.5)·dt), and Spine2 turns about Y (forward) by clamp(`+0x720` / `m_IK_Straff_MaxSpeed` (2), ±1) · `m_IK_Straff_MaxAngle` (0.02 rad, × the weapon's factor `+0x2D0` / `+0x2D4`), when that exceeds 0.001.
    - `0x10076760` sums world offsets: the strafe offset (X · the same ratio · `m_IK_Straff_MaxOffset`, 0); the rotation lag (`+0x718` blends toward the yaw rate `+0x268` at min(1, `m_IK_Rotation_Blend` (10)·dt); X · clamp(`+0x718` / `m_IK_Rotation_MaxSpeed` (4.5), ±1) · `m_IK_Rotation_MaxOffset` (0.03, × the weapon's `+0x2C8` / `+0x2CC`)); the pitch-rate lag (`+0x71C` toward −`+0x26C`, along Z, same scale); the crouch curves `m_IK_CrouchingUp_CameraCurve` / `_Down_` (`+0x5A8` / `+0x5C0`, X Y Z, at the crouch clock `+0x72C`); `m_IK_Landing_CameraCurve` (`+0x5A0`, × the landing coef `+0x730`, at `+0x728`, which it advances and ends past `m_IK_Landing_HipsCurve`'s length); `m_IK_Jumping_CameraCurve` (`+0x588`, at `+0x724`). If there's any offset, or `+0x720` isn't 0, it moves Spine2 by the offset (in the object's frame) and **sets `CamProp1` back** to the matrix `0x10078E90` read. So the strafe tilt and every one of these "camera" curves move the arms, not the view.
    - What does reach the camera: the animation's pose of `CamProp1` (the action kit's, [formats/animation.md](formats/animation.md)); the hips (crouch, landing); the run roll; the view's pitch (`+0x6A0` × the crouch blend `+0x6CC`) with its neck shift; and the shot recoil while a weapon (`+0x27C`) fires (`+0x75C`): the vertical kick adds to the pitch, the horizontal one (`m_IK_ShootRecoil_HorizontalOffsetCurve_Default` × the weapon's `+0x360` × `+0x754`) turns `CamProp1` about Z. `+0x754` follows `+0x74C` at min(1, 20·dt); `+0x74C` is a random −1..1 (the table at `0x10397CA0`, one draw per shot in three, `DAT_1035C010`'s LCG, jumps capped at 1), else 0. In the free-look state (`+0x6C4` = 1, [I]) `CamProp1` also turns by `+0x73C` / `+0x740`.
    - So strafing moves the view only through the animation (and the run roll when turning while running), and the animation is the walk's own: there are no strafe animations; the walk's tree only knows the speed, so strafing sways the view exactly as walking forward does [V: animation.md 5.5].
- **Shakes:** `0x100E31B0` / `0x100E34D0` play `Cam_Shk.ack` (`1B00167F`) actions on the camera: landing uses id 12 (`Pj_Fall`), channel 2, after more than 0.25 s in the air; hits 1–4 and 6, explosions 9 / 10. Which object carries the shake animation is open (`m_EmptyObject` is null).

## Crouch

**There's no crouch key.** Designers place crouch areas, and the player crouches through them with E [V]:

- **Data:** `PFB_GPE_CrouchArea*.obj` = `.ai` → `rabbids::CrouchArea` (registration `0x10179DC0`, size `0x148`, base `InteractiveTemplate`) + a `.zde` box (id 0 the crouch volume; id `0xF` for `m_InteractionOnlyInZDE`) + a `.mtn`. All 87 but one (in the Nursery: 70° / 10°) have range 1.75, angle 180, allowed angle 55, allowed vertical angle 90, prompt text rank 27 "CROUCH IN". Init (`0x10179BB0`): anchor = T + 0.9·Z − 0.03·Y, approached along −Y.
- **Selection** (`InteractiveManager`, `0x102B5630`): for each template that's enabled (`+0xA1`) and without object custom bit `0x10`: the player can interact, is within range, within half the angle in 2D, within the allowed yaw and pitch of the sight, and in line of sight; the manager's scoring curves pick the best. The player point is the eye projected onto the player's vertical axis [I].
- **Input:** E (INTERACTPRIMARY, action 10), a single press (`0x101614C0`). `0x100E0190` starts behaviour `0x34` (walk in), and `CrouchArea::Use` (`0x10179B50`) sets actor `+0xC90`.
- **Behaviours:** CrouchIn (`0x45`, `0x100F70D0` / `0x100FDB70`) requests the crouch (puppet `+0x6D0` = 1), lowers the weapon (1.5), moves the player to T + 0.07·Y facing +Y with the view pitched toward a point 3 m ahead at anchor height (π rad/s), and gives up after 1.0 s. Then Crouched (`0x46`, `0x100F7070` / `0x100FDAA0`): when the headroom test is clear it stands up and ends; on exit it clears `+0xC90` and raises the weapon.
- **Mechanics** (`0x10077E10`):

  ```
  t (+0x72C): on a switch, the remaining fraction mapped into the other curve's length
  going down: ZDM 1 and 2 centres lerp to (0, 0, 0.40); when 2t > 1 they're disabled (flag 2)
              hips offset += CrouchingDown_Hips_{X,Y,Z}(t)
  going up:   only with headroom: a sphere sweep r 0.35 from local (0,0,0.4) to (0,0,1.4) not hit within 0.9
              flags cleared, centres lerp back; hips offset += CrouchingUp_Hips(t)
  hips offset -> SKL_OwnerTranslationSet(Hips 0xDED10611)       // the camera bone follows
  arm wobble: CrouchingDown/Up_Camera_{X,Y,Z} (0x10076760 moves Spine2 and sets CamProp1 back: Camera)
  ```

  Down_Hips_Z: 0 → −0.35 (0.175 s) → −0.71 (0.35 s) → **−0.80** (≥ 0.5 s); Up_Hips_Z: −0.80 → 0 by about 0.375 s. The `_Camera` curves' wobble (2.4 cm going down) moves the arms, not the view. Crouched eye ≈ 1.66 − 0.80 = 0.86 m [I]; collider = the feet sphere only (0.80 m); speed × 0.5, no running.
- **Safe House:** no crouch area in the room (`MSafeHouseRo_Topo_LD`); two in the subway form a 2.6 m crawl.

## Vault and ladders

- **Data** [V]: `rabbids::ObstacleLow` (registration `0x1016B360`, size `0x160`), 280 in the game. Fields: `m_InteractionLength` (setback), `m_InteractionWidth` (half-width), `m_Range` (1.75), `m_Interaction2Sides`, `m_InteractionAngleFromSight`, `m_InteractionOnlyInZDE`, `m_InteractionAnimation`: `0x1000004` (default) → action `0xE8` `Interaction_JumpOver` (`FPS_CLMB_W00_Over`), prompt "CROSS OVER"; `0x1000005` / `0x100001D` → `0xE9` `Interaction_ClimbOver` (`FPS_CLMB_W01_1m`), "CLIMB ON" (161 of them). **No heights, depths or runtime probes**; the only limits are that ClimbOver is refused more than 0.5 m above the object's origin and the lateral offset must be within W + 0.1 (`0x1016A9D0`).
- **Frame** (`0x1016AD30` → `0x1016AD60`):

  ```
  Y = the horizontal sight rotated by AngleFromSight; X = the side axis
  if 2Sides and the player is behind: flip X and Y
  halfW = max(W − 0.6, 0); lat = clamp(dot(X, P − T), ±halfW)
  target = T + Y·Len + X·lat; target.z += 0.8·(eyeZ − feetZ)
  cone = 60° if halfW > 0 else 160°; allowed angle 60, vertical 80
  ```

- **Behaviour `0x4B`** (`0x100F6EF0` / `0x100FC960` / `0x100F9100`): E; lower the weapon (1.5); walk to target + 0.5·Y facing −Y (tolerance 0.2) and wait for the weapon; play the action, ignore `m_CollisionExclusionObject` (`DYN_UnColAdd`), disable ZDM 1, rumble 0.25 / 0.3 s; wait for the end (yaw control returns after 20%); exit restores collision and raises the weapon. There's no position lerp in code: the motion is the animation's root motion (`ACT_CurMBMoveGet`, `0x10271FE0`) [I], so it waits for the animation decoder.
- **Ladders** (`rabbids::Ladder`, "USE LADDER", behaviour `0x44`): one action per rung (310–327), rungs 0.3 m apart; snaps to the nearest rung after each action; forward input picks up or down; exits at rung ≥ count − 7 (top) or < 2 (bottom). None in the Safe House room.
- **Safe House:** 20 ObstacleLow in the room (all JumpOver, lengths 0.05–0.3, widths 0.4–2.4), 7 more in `SafeHouse_Common` (3 ClimbOver, mostly on the subway side).

## Collision shape

The live DYN is `Puppet_HM_First($38D)_0.dyn` (`38D01FFF`), the fixed part's DYN 0; origin at the feet, Z up [V]:

| ZDM | Centre | Radius | Flag | Role |
|---|---|---|---|---|
| 0 | (0, 0, 0.40) | 0.40 | 0 | feet: the only sphere that can make a ground contact |
| 1 | (0, 0, 1.40) | 0.35 | `0x4` | head: walls only |
| 2 | (0, 0, 0.90) | 0.35 | `0x4` | torso: walls only |

So the player is 1.75 m tall, 0.80 m crouched. Doors push the player with this DYN's ordinary contacts, not the moving-COB carry ([gpe/doors.md](gpe/doors.md) 8). `0x1007B780` re-sets the three spheres and `DYN_MaxRecSet(10)`; the steering zeroes the gravity until its first apply (`0x102827D0`). The `.zde` files are detection zones (the soft-collision zone is ZDE 11: a sphere r 0.5 at z 0.5), and the `.mtn` capsules are rigid-body bodies that push props, not needed to walk. The collision itself is [formats/physics.md](formats/physics.md), DYN.

## Doors

Every door is a `rabbids::Door` whose own AI turns (or slides) its object; the player opens it with E through the door's embedded `rabbids::InteractiveCallback` (an `InteractiveTemplate`): 30° of view, 2.5 m, at a point 0.6 m along the leaf and 1.4 m up, forced by `m_ForceInteractionParams` [V]. The use runs from behaviour `0x35` (the door's callback has `+0x160` set, so the behaviour ends at the use: **no animation, no camera change**), and the door swings **away from the player** (90° in 55 frames at 60 fps; E again closes it in 41). While it moves the callback is disabled. Locked doors refuse with the handle's rattle, or show "Locked Door" when the lock is on the other side; a lock on the player's side offers its own prompt (lockpick, remove bar, key card…). Details, kinds and the implementation plan: [gpe/doors.md](gpe/doors.md).

## PC controls

The default table is `Mng_Player.reflx` `m_PadMapping_KeyboardMouse` (128 slots → action ids, `0x102DDC30`); the slot → key table (Windows virtual keys) is at DLL `0x10355000`, mouse buttons as negative masks [V].

| Action (id) | Key | Action (id) | Key |
|---|---|---|---|
| Forward / back / left / right (26–29) | W / S / A / D | Reload (20) | R |
| Run (2) | hold Left Shift | Scan (18) | T |
| Use, crouch-in, vault, ladder (10) | E | Scanner (24) | C |
| Secondary interact (8) | Q | Torch (31) | F |
| Inventory (25) | Tab | U-turn (32) | V |
| Holsters 1–4 (11–14) | 1–4 | Scope (5) | Space |
| Cycle weapon (23 / 30) | wheel up / down | Attack (6, 9, 22, 4) | left mouse (fixed) |
| Aim (7) | right mouse (fixed) | Look (17) | mouse (fixed) |

No crouch or jump binding. Esc is hard-coded; Tab is ignored while Shift is held (the Steam overlay). The remap menu (`0x101A8600`, 20 actions) saves bindings in the global save (`Options.keyBindings`). Option defaults (`0x1018E490`): mouse sensitivity 50, pad sensitivity 50, FOV 60, invert off.

## Spawn

- **Chain** [V]: the game flow's state `0x10` → `0x102D93A0` spawns the player: `OBJ_Duplicate(PC_Actor.obj)`, then the camera (`0x102DC1D0`), then `PlayableActor::Init` (`0x100E2BD0`): the puppets (survivor + fixed part), then the transform (`0x1025C850`).
- **Where** is open: `MapOverwriter_PlayerStart` → `0x10286AB0` is used by `0x100E13A0` only when the session's RTS bit is set, which no shipped map overwriter does.
- **Stand-in for milestone 1** [V data, I that single player uses it]: level state `M01M02_SafeHouseRoomSASS` (`ADD190F0`, 21 worlds, the room: the bed trigger and the M01a map overwriter both point to it), player at `Player_Start_LD` (`ADD1060A`, object in `SafeHouse_Common`): feet at **(−83.720, −5.064, 57.913)**, sight (−0.0288, 0.9996, 0), up Z. The floor under it is at 57.913.
- **The arms:** the survivor template `Casual_First_H_M_Reg_Test.obj`: skeleton `H_M_reg_Skelet.skn`, outfit table `Casual_First_H_M_Reg_Test.tbl` with its group `Casual_First_H_M_Reg.grp` (arms 00–05, lower bodies 00–03) and shapes `Casual_First_H_M_Reg_Test.shp` (24); the M01a save gives arms 01 + lower body 00, shape 18. Its `rabbids::Shape_Manager` sets the shape and hides the lower body in first person ([formats/visual.md](formats/visual.md#the-first-person-body)). Animations: `HumanFPSActionKit.ack`.

## Flashlight

### Object and lights [V]

The torch is one object, `PC_SpotLight.obj` (`44D0529D`, the template `m_flashLightTemplate`), duplicated by the actor's init (vt+`0x14`, `0x100E72C0`, `OBJ_Duplicate`) and set not to render (vt+`0x74(0)`) until its first update. Its lights (components 0–2 and 4–6, role 9) are fetched by index with `OBJ_MDFGet(obj, 9, 0, k, 0)`, and each one's base intensity is read with `MDF_Getf(light, 1, 0)`, the multiplier (`+0xE0`). `MDF_Getf` / `MDF_Setf` / `MDF_Seti` call the modifier's vt+`0x8C` / +`0x80` / +`0x7C` with the key `param | index << 16`; a light's `MDF_Setf(light, 1, 0, v)` queues its new multiplier to the render side (`0x7E8750` → `0x505220`, field `0x8B`).

The torch is **on at the start**, on the low beam: `m_displayFlashLight` is 1 in `PC_Actor.reflx`, and no spawn code switches it. (Whether the save or the game flow sets it when a survivor starts isn't traced; `0x101D8640` / `0x101D88C0` save it, switch it off and restore it around another mode.)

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

**Lights at zero cost nothing.** A light at multiplier 0 fails the luminance × |multiplier| ≥ 1/255 test of the view's collection ([formats/lighting.md](formats/lighting.md), `0x506EB0`), so the inactive beam costs nothing, not even a shadow map [I: that the shadow map pool only serves the collected lights].

**The specular light** (k 3) is never touched, and the object is set visible every frame. So a 1 m specular-only glint follows the player **even with the torch off** [V code; the visual effect is I].

### Placement (`0x100E36F0`, every frame at the end of the object pass, dt from `TIME_GetDT`) [V]

The actor's listener runs it after every object applied (Objects and frame order, 4), so it reads the head joint the puppet's after-apply callback cached this frame (`0x10074AE0` ends with `SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex)` into `+0x6D8`, after the IK): no lag.

```
if game flags have bit 3, 4 or 8: return                  // pause / cinematic [I]
torch.setVisible(true)
if !PA+0xECE:                                             // no one-shot override
    off = OffsetPos, rot = OffsetRotations, k = BlendCoef (third person: the *_Third values)
    R = the first-person puppet's head joint, world matrix (puppet vt+0x94(0), then vt+0xF4:
        its +0x6D8, SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex) as 0x10074AE0 / 0x1007A850 left it)
        (fallbacks: the camera object, FUN_100DF330(4), then the actor's own object)
    pos = R.T + R.X·off.x + R.Y·off.y + R.Z·off.z      // each axis ((Y·off.y + X·off.x) + Z·off.z)
    R rotated about its local Z, X, Y by rot            // 0x10024BE0, 0x10024A40, 0x10024B10
    M = slerp(torch.matrix, R, clamp(k·dt, 0, 1)); M.T = pos
        // 0x102FEFB0: both rotations to quaternions (0x10301A50), the shortest arc (0x10301CE0: the
        // old one kept when they're within 1e-7), back to a matrix (0x10301F40)
else: PA+0xECE = 0; M = the saved matrix (PA+0xED0; set with the flag by 0x10263490, callers not traced)
torch.setMatrix(M)                                        // all seven lights share it; spots shine along +Y
```

- **Values:**
  - `OffsetPos` (−0.15, 0.2, −0.1) (`.reflx`);
  - `OffsetRotations` (0, 0, 0) (`.rflxi`);
  - `BlendCoef` 100 (`.reflx`; the `.rflxi` default is 30).
  - Third person: (−0.2, 0.5, 0), (0, 0, −0.1), 20.
- **Lag:** the position doesn't lag. The rotation lags only above 100 fps (at 144 fps it moves 0.69 of the way per frame).
- **The joint** is `m_HeadFrame_JointIndex` = `0x9FD413BF`, the bone `CamProp1`: the same bone the camera uses (Camera), X right, Y forward, Z up. So the torch sits 0.15 m left, 0.2 m ahead and 0.1 m below the eye, and follows the head animation like the view.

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

The input comes after the intensity in the same function, so a switch shows from the next frame's update: a tap released on frame N leaves the lights lit on frame N and dark from N + 1. "Just pressed" is the action's own edge test (its history at `+0x250`, vt+`0x20`).

### Shadow [V]

Both spots take the regular spot shadow path ([formats/lighting.md](formats/lighting.md), Spot shadow maps).
- **Flags:** `0x40` (shadow), `0x10` (distance blur), `0x400` (projected mask) and `0x800000` (the forward 4-tap filter). Flag `0x10000` is untraced.
- **Map:** level 2, a 1024² map; the pool has exactly one of that size. The camera is at the light, so the map is always at full level.
- **Not VSM:** flag `0x400000` isn't set.
- **Casters:** not the first-person arms: their draw mask (`0x000E4335`) lacks `0x400000`. The lower body's (`0x004E4235`) has it, but it's hidden in first person unless an animation shows it ([formats/visual.md](formats/visual.md#the-first-person-body)). The weapons' aren't checked.

### Zombie stimulus (for later) [V]

`rabbids::ActorDetector` has `m_detectFlashLight` = 1 and `m_detectFlashLight_Radius` = 50. The test is `0x10257F20`, called from `0x10258C60`. A zombie detects the torch when all of these hold:
- it's within the radius;
- the torch is lit (`0x10180670` reads the high spot's multiplier, so only the high beam counts);
- the direction to it is within 0.2618 rad (15°) of the torch's axis;
- a ray from the torch to the zombie, ignoring the player's puppets, is clear.

Spawner templates also carry `m_Stimulus_FlashLight`.

### In the engine

All of the above but the HUD and the zombie stimulus (the Glitch sound is dead code, kept as such). The gamecode (`rabbids/playable_actor_flash_light.cpp`) does what `0x100E72C0`, `0x100E36F0`, `0x100E2470`, `0x100E2550` and `0x10022F90` do, through the table (`OBJ_Duplicate`, `OBJ_MDFGet`, `MDF_Getf`, `MDF_Setf`, `MDF_Seti`, `MTH_FloatCurve`, `MTH_FloatCurveMaxXGet`, `TIME_Get`, `TIME_GetDT`) and the torch object's vt+`0x3C` / +`0x40` / +`0x74`; its placement uses the DLL's matrix and quaternion helpers in their operation order (`rabbids/matrix.h`). The engine's side:
- **The listener:** the user manager (`lyn::UserManager`) calls the actor's at the end of the object pass (`wor::Objects::pass`). The actor registers it in its vt+`0x18` (`ai::Model::zd_Start`), which the AI modifier calls on its first apply (`0x702FA0`).
- **The lights:** the torch's seven components are light modifiers (`k3d::LightModifier`, class 9) with their own copies of the `.lig`; `MDF_*` set their multiplier and enabled bit. The object's render bit (vt+`0x74`) registers their items (`0x63DB30` → `0x759340` → `0x63F550`), and its matrix (vt+`0x40`) reaches them when the object's changes are flushed before the frame renders (`0x610AE0`). The renderer collects the registered items every frame like the level's lights, with the same luminance test, shadow maps (level 2, 1024², the cookie through the shadow mask), forward list and sectors ([formats/lighting.md](formats/lighting.md), Lights of run-time objects).
- **Checks** (`zd_player --torch`, 60 fps, from the spawn): on and low beam at the start (the items appear after the first frame: low spot 0.9, first-person fill 0.32, specular 0.5, the rest 0); the battery drains 0.15/s. F held from frame 31 switches to the high beam on frame 47, the first whose clock is past the press + 0.25 s; that frame every beam is dark (SetBeam zeroes the old beam after the update lit it; the new one is lit by the next update), then spot 1.2, first-person fill 0.42 (the third-person fill's base, known-bugs.md #21), 0.275/s. A tap released on frame 131 switches it off: lit that frame, dark from 132 but the specular light (0.5). The battery refills from frame 192 at 1.333/s up to 99, and a press on frame 221 switches it on at once (lit from 222). On the high beam from 99 it reaches MinToBlink (10) after 324 s, flickers with `c_flashlight_blinking_batterie.crv` (f 0.52–1), switches itself off at 0 after 360 s, and refills from 1 s later. `tools/regress.sh` keeps both runs (`player_torch`, `player_torch_battery`) and a render of the high beam on a pillar (`safehouse_torch`).

- **The sounds:** `SetOn` plays item 41 (Off) or 40 (On) through the actor's vt+`0x98` (`PlayableActor::playSound`) into a list of its own, and the puppet plays it with its sound helper (`rabbids::zd_SoundKitPlayer`, How the player plays a sound) on the kits it got from the survivor's sound bank object. The engine's `slib::ai`, `snk::Interface` and `SND_*` natives play them in the sound system (`snd::SlibAi`, `snd::SnkInterface`, `snd/natives.cpp`). `zd_player --torch --sound` prints them: the Off on frame 131 (the tap's release) and the On on frame 221 (the press), both `Gpe_Flashlight_*.set` at −6 dB on bus 11; in the viewer they play live.

Still missing: the HUD's battery gauge and events, the game flags (pause, cinematics, the sounds' bit 6: read as 0), scripts (`switchFlashLightMode` is there for them), the jammer zombies' curves, the third-person values (the player has no third-person puppet), and the weapons as shadow casters (no weapons yet; the arms don't cast). The untraced parts are in [deviations.md](deviations.md) T12.

## Sounds

### How the player plays a sound [V]

`actor->vt+0x98(item, instanceList, switchVar, switchValue, kitRank)` goes to the first-person puppet (`PA+0xBC`, `HumanPuppetFPS`) via `0x1025C000`, `0x10274DE0`, `0x10039F00` and `0x1003A1C0`.

- **The kit** is the puppet object's sound kit (type `0x16`) of that rank: the puppet's init (`0x10275DC0`, from `0x1007B560`) runs the helper's init (`FUN_10039B30`), which takes the object's kits with the IDs 0 to count − 1 (`OBJ_MdfCountGetByType`, `OBJ_MDFGetByID`) in that order. The puppet gets them from the survivor's **sound bank object** when it's made (`0x102BC930` copies its object's kits 0 and 1 to places 13 and 14): a `rabbids::SoundBankObject` (hash `0xA4C2A841`) whose init (`0x102BDD50`) makes itself the characters manager's `+0xF4`. The sound bank objects are `PC_SoundBank_Male_01..03.obj` and `Pc_SoundBank_Female_01..03.obj`, each alone in its kit world (`_kit_PC_SoundBank_*`, listed per voice in the manager's `m_CharacterMaleSoundBankWogs` / `m_CharacterFemaleSoundBankWogs`).
  - Rank 0 is `Pc_SoundBank_Commun.skm` (ID 0), with the banks `PC_Gen_Sfx.snk` (`8B00FDA5`: effects) and `PC_Weapon.snk`.
  - Rank 1 is the voice's, e.g. `PC_SoundBank_Male_01.skm` (ID 1) with `PC_Male_Gen_01.snk` (`_02`: `PC_Male_Gen_02.snk`, `8B00F46D`).
  - All are play mode 0 (bank only), so **no condition graphs are needed** for the player. (`Puppet_HM_First.obj`'s own kits, `Puppet_HM_First.skm` and `_Voice.skm` with the same banks, aren't the story's: the story's puppet is the survivor's copy, Objects.)
- **The switch.** If `switchVar ≥ 0` and `switchValue ≥ 0`, it first sets the switch variable (`slib::ai` vt+0x4C → `0x5CAD00`) with the **kit** as the owner; the play makes the kit the instance's owner, so the switch multi-player reads that value. Global variables (MC_State, Stamina) ignore the owner ([formats/sound.md](formats/sound.md), Switch variables).
- **The play** (`FUN_10039F00` → `FUN_1003A1C0`). It's not restarted while the same item is still playing in that instance list (`FUN_10039C30`, `SND_InstanceIsPlaying`). Otherwise, for a list whose first slot and item are −1 (untracked, `0x10039B10`), `SND_Play(kit, item, owner, flags)` (ABI 1538) plays it and nothing is kept; for any other list, the list is reset first when the helper's flag is set (its still-playing instances stopped with `SND_InstanceStop`, `FUN_1003A440`), then `FUN_1003A4C0` plays it through the interfaces: the kit's bank (`snk::Interface` vt+0x10), its item (`slib::ai` vt+0xEC), the play (`slib::ai` vt+0x64, the kit as the switch owner) and `slib::ai` vt+0x90(instance, object, 1, 1, `0xFF`) so it follows the puppet object; the list keeps the instance. `FUN_10039F00` plays once for the active viewports whose listener is within the item's audible distance, or once without a viewport, and sets the helper's flag after. Details: [formats/sound.md](formats/sound.md), The gamecode's interface.
- **After each play**, instance parameter 10 (id `0x78`) is set on the list's instances to 1 or 0 from the byte `puppet+0x270` (0 from the constructor, `0x102708B0`). Its meaning is unknown, and ragdolls clear it. When `puppet+0x1CC` is set (0 from the constructor), `slib::ai` vt+0x90 (`0xC32AF0`, `SND_InstanceOwnerSet`) makes the instance follow the puppet object with that mode. A play into the puppet's own list (`+0x1B4`) happens only while `+0x1C8` is set (1 from the constructor).
- **Parameter ids** (`slib::ai` vt+0x88, `SND_InstanceParamSet`, exe `0xC32B90`):
  - `0x6E..0x7D` are instance parameters 0–15 (user-insert sources 3–18: source = id − `0x6B`);
  - `0x96..0xB5` are global parameters 0–31 (sources `0x13..0x32`: source = id − `0x83`; the table at `0xD9C794 + source × 4`).

### Footsteps [V]

**Cadence.** Steps are timed by speed, not by animation events (`HumanPuppetFPS` `FUN_10075D60`, from the after-apply callback `0x10074AE0`, right after the speed `+0x264` takes the steering's measure of this frame's DYN move). The puppet's init (`0x1007B560`) starts it with tStep = tSpin = 0, foleyDone = 1 (so the first step has no foley), side 0 (left) and the scuff counter at ScuffFrequency:

```
if not on the ground (vt+0x164: puppet+0x234 is 0, Movement) or state & 0x400: tStep = tSpin = 0; return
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

**Surface** (`FUN_10274760`; the item plays into the untracked list `+0x1A0`, so through `SND_Play`, following the object):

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
- **Which bodies and which `.mat`** (open question 9, answered as far as it goes; [formats/motion.md](formats/motion.md) 3.1) [V code, data; I the mask test]: the ray sees MOTION's bodies, not the COBs. On a mesh the surface is the hit **body's MOTION component's own `.mat`** (the `.mtn`'s, `+0x48`), the material the hit triangle's `.geo` element names (the triangle's element found by `0x6456A0`, its u16 at +4 read by `0x6457C0`). The default mask 0x52801 shares a bit with the level art's render meshes (group 7, query flags 0x55) and none with the LD collision surfaces (group 0, 0xAA), so a footstep reads the render materials: at the spawn `LT_Floor01SafeHouse.mtn` → `LT_Floor.mat` → `Co_Co_LoU_LinoTiles.mta`, 4 Concrete, 1 mm above `DEC_MAP_SafeHouse_MC_Home_Inside` (`LD_Surface.mat` → `LD_Trottoir.mta`, 1, which a group-0 hit would give). Floor debris with mesh bodies (the `PFB_Pr_Gen_Sta_Drt_*` junk and cardboard, Dirt 1) and plastic sheaths (Plastic_Boomy 34) lie on the floors in places and are hit first. The COB triangle's sound material (field 202) isn't what footsteps read.

**Speed.** `HumanPuppetFPS` vt+0x6C (`FUN_1007AEC0`) sets **global 11** every frame: the speed, or −|turn speed| while standing. The footstep MODEL sets map it through:
- `PC_Fs_Male_Walk_Vol.crv`: −7.9 dB when still, −4.0 at 3 m/s, 0 dB from 4.9 m/s;
- `PC_Fs_Male_Walk_Pitch.crv`: pitch ×1.053 when still, ×1.085 at 3 m/s, ×1.126 at 5, ×1.2 at 10 (x −10..10; standing turns read the negative side). The pitch insert smooths its input by 0.75 per update from 0 at each play, so a step starts about 3 frames flat (known-bugs.md #22).

### Other movement sounds [V]

- **First move** (the walk behaviour: its start `0x100F7DF0` arms the timer, −1; its update `FUN_10100CC0`, after the move): when the move input's velocity (`+0x864`) has |v|² > `m_FoleyWalkFirstMoveSpeed` (0.7, compared squared) and the timer is armed:
  - it plays item 69 (`PC_Fol_Walk_FirstMove`, a local tracked list through vt+`0x98`) and sets the first-person puppet's tStep to 10000 and foleyDone to 1, to force a footstep without foley on its next after-apply; the timer goes to 0 and counts;
  - it re-arms once the timer is past `m_FoleyWalkFirstMoveTime` (2 s) at or below that speed.
  From rest the forced step is lost: the puppet's after-apply of that same frame measures no move yet (its DYN applied last frame's zero speed), so the turning-in-place branch resets tStep (known-bugs.md #30); the first step comes one full delay after the body starts moving.
- **Crouched breathing:** when moving starts while crouched, voice item 15 (`ONO_CROUCH_BREATH_SRVM2`). It stops when not crouched or when the speed drops to ≤ 1e-4.
- **Landing** (`FUN_100DB340`, the actor's vt+`0x48`, before the controller):
  - On the ground is the first-person puppet's (its ground timer, vt+`0x164`): a change from the last frame's (`+0xC68`) starts the air time (`+0xC6C`) on leaving the ground, else it counts (at most 3600 s).
  - On touchdown it casts `GroundRay(pos, down)` from the **actor's** object (pos + 0.5 → pos − 1.0, the puppet ignored); the actor's object follows the puppet after every frame (Objects and frame order, 6), so it's the puppet's position after last frame's move.
  - If the air time is over 0.25 s and `+0xC70` is set:
    1. a rumble/shake (`FUN_100E31B0(0xC, 2, −2, 0)`) [I];
    2. **global 10** = the fall height (`+0x304` − z, at least 0), which drives `PC_Fs_Male_Land_VolFStrengh.crv`: −10 dB at 0 m, 0 dB at 10 m. `+0x304` is the actor's height while the puppet is on the ground or not going down (the Entity's update `0x10253210`, after the landing), and at the placement (`0x10255A20`);
    3. item 5 (`Land_SWITCH`) with the Material, into a local tracked list.

  Some states clear `+0xC70` and so silence the next landing.
- **Fixed items:**
  - jump: item 10 `PC_Sfx_Male_Jump`;
  - crouch enter: item 74 `PC_Fol_Crouch` plus voice 14 `ONO_EFF_CROUCH`;
  - crouch exit: item 74;
  - fall: voice 24 `ONO_FALL`;
  - U-turn: item 77.
- **Running into a wall:** voice 1 `ONO_RUN_COLLISION`, once per contact, from the breath's running branch (Stamina and breathing). It needs a DYN wall report with the wall normal · facing < −0.95 and a height difference > 0.3.
- **Animation signals** ([formats/animation.md](formats/animation.md) 3.6) [V]: the puppet plays the sound signals (list 2000) its animations cross, after the object pass (`AfterPhysics_CB` → `0x10271420`). The walk's `PC_Fol_Walk_L` / `_R` (items 70/71) are in `FPS_MOV_W00_N_vr01` (0.733 / 1.467 s) and `_vr02` (0.467 / 0.933 s), one frame (1/30 s) long, played to their end: they play on the frame they begin, whatever their anim's weight, so **both** walks' signals play (vr02's about 20 ms before vr01's at 3 m/s), besides the speed-timed foley. The rush (`FPS_MOV_W00_Rush`) has none; the melee rush and walk (`M01`) have theirs. Vault and climb sounds are signals too (list 2000 and the footsteps of list 1002, `FPS_CLMB_W00_Over`), not fixed calls.

### Stamina and breathing [V]

**Stamina** (`0x100E0870` / `0x100E09F0`; Movement), st in 0..1 (`+0xC34`):
- **Rates:** running drains 0.125/s; it refills 0.2/s once 2 s have passed since the last drain (`.reflx`).
- **The low flag** (`+0xC30`): set at st ≤ 0 and cleared at st ≥ 0.15. A drain restarts the refill's delay with the low flag as it was before the drain (`0x100E0C40`), so the drain that empties the stamina sets the normal 2 s; the 0.01 s one applies to drains while low (a bash or a push-back: running stops at low).
- **The Stamina switch (10, global):** set by every call (every frame) through `slib::ai` vt+0x4C with no owner: 0 at st ≥ 0.5, 1 at ≥ 0.2, 2 at ≥ 0.1, else 3. No player sound reads it.
- **Not sounds:** at stamina 0 during the delay, once until the actor's reset (`0x100E7C70` clears `+0xC51`), the pad's rumble `m_Rumble_Stamina` (`0x100E22F0` → `0x102BE6B0` on the managers' `+0x90`); a game flag (`[DAT_10379E8C]+0x1074`) holds the stamina at 1, and with bit 6 of the game flags (`[DAT_10379E8C+0x10CC]+0x84`) a running drain is cancelled while `0x102DB5C0`'s object has `+0x4CC` > 0.

**Breathing** (`0x100E0D60`, the voice kit, rank 1). Every frame from the actor's vt+0x48 (`0x100DB340`), right after the Entity's update (`0x10253210`), so before this frame's controller: it reads last frame's gait, low flag and stamina. Its list is the actor's `+0xC38` (empty, item −1, from the constructor `0x100D92A0`):

```
if low:                          item 2 (ONO_RUN_BREATREC)
elif the puppet's gait is 1:     item 0 (ONO_RUN_BREATH), and the wall bump below
elif st < 1:                     the list's item, 2 then 0, if it still plays (0x10039C30); the wall latch +0xC50 = 0
if no item: stop the list (0x1025C080 -> 0x10274FF0 -> 0x1003A440: what plays stopped, the item forgotten)
else:       vt+0x98(item, +0xC38, no switch, kit 1)          // not restarted while it plays; a new item stops the other
            instance parameter 5 (id 0x73) = st on the list (0x10039E00)
```

- **Running** is the puppet's gait (its vt+0x90 `0x100DF6B0` returns the puppet itself, vt+0x1A4 reads `+0x2B0`): the run behaviour sets 1 on entry, the others 0 (Movement). The first frame of a sprint has no breath; the next one starts it.
- **The run breath** (`ONO_RUN_BREATH_M*.smp` → `ONO_RUN_BREATH_NORM_M1.set` for `PC_Male_Gen_01`): play mode 6 (random sequence) over 6 files, loop region 0..5, forever, so one instance breathes on until the list is stopped. Its user insert reads instance parameter 5 through `Vol_Stamina.crv` (`7F0010D5`): −100 dB at st = 1 (silent as a sprint starts), −18.8 dB at 0.94, −13.6 at 0.88, −8.3 at 0.75, −2.6 at 0.50, −0.7 at 0.25, −0.2 at 0.19, 0 at 0.13 and below (as the engine evaluates it). After a sprint the refill branch keeps it (it still plays), fading as the stamina refills, until the stamina is full and the list is stopped.
- **The recovery breath** (`ONO_RUN_BREATREC_SRVM*.smp` → `ONO_RUN_BREATREC_NORM_SRVM1.set`): mode 6 over 4 files (STOP and LOOP takes), loop region 0..0 once; no user insert on parameter 5. It replaces the run breath on the frame after the stamina empties, restarts whenever it ends while low, and once the low flag clears plays on while it plays.
- **Running into a wall** (the running branch): once per contact, when the first-person puppet's DYN (vt+0x94(0), `+0x1F8`) had a wall report in its last apply (`DYN_HasWallReport`), the newest wall report's normal (`DYN_ReportGetV`(dyn, 0, 1, 0)) · its object's sight (vt+0x2C) is below −0.95 and its point (field 3) is more than 0.3 m above its object's position (vt+0x18): voice item 1 (`ONO_RUN_COLLISION_SRVM*.smp`) into a local tracked list (`0x1000D3F0(0, 0)`), and the latch `+0xC50` is set. A running frame without a wall report clears it, and so does the refill branch.

**Normal or panic.** Every voice ("ONO") multi-player switches on **MC_State** (variable 7, global): 0 Normal, 1 Stress (the panic sets). The enemy manager (`FUN_10292D70`) sets it on every update: Stress while a zombie in state 1 or 2 (aware or attacking) is within its radius, else Normal. The same function sets:
- global 1: the distance to that zombie; 100 when none, easing back after 3 s. The Safe House buzz's `VolZmbDist` insert reads it.
- globals 2 and 3: how many enemies are registered, and how many are threatening;
- switch 9 (Weapon_Level) from the player's weapon.

While `PA+0xCC4` is set, voice item 4 (`ONO_ISANXIOUS`) plays into `+0xCB0` (`0x100DB340`, which then clears the flag; otherwise it stops that list). An enemy sets it when it attacks within `m_Stimuli_EnemyAttackFeedbackDistance` of the player (`0x100B2DA0`, from `0x100B3160`).

**In the engine** (`rabbids/playable_actor_breath.cpp`, `playable_actor.cpp`): the breath, the wall bump and the Stamina switch as above. Nothing sets MC_State yet (no enemy manager), so it reads its first value, 0 Normal, which is also what the manager sets with no enemies (deviations.md T18); the anxious voice, the rumble and the game flags aren't mirrored (T18).

### Heartbeat [V]

At the start of `0x100DB340` (the actor's vt+0x48), every frame, on the list `+0xD2C` (its item at `+0xD3C`):
- health (the Entity's `+0x1B4`, `0x10255200`) ≤ 0, or health / max (`+0x2C0`, `0x10255240`) ≥ 0.2: the list is stopped when it holds an item;
- otherwise, when the list's item is < 0 (never played, or stopped since): item 34 (`MC_Fol_HeartBeat_NoMoreLife`, the effects kit) into it. The list keeps the item after the sound ends, so it starts once per stretch below 20 %.

Its multi-player plays the set and the scene mix `Smx_NoMoreLife_HeartBeat.smx`, a mix snapshot. The set's time insert fades it: 0 dB until 4.9 s, −5.9 dB at 10 s.

**Not implemented:** it needs the Entity's health (`+0x1B4`, its maximum `+0x2C0`; where they're set isn't traced) and what lowers it. Without zombies that's the fall damage (`0x100E77D0`: `Collision_GroundPaf.crv` of the fall's height, 0 below 3.75 m; applied through `0x10010780` by `0x100DB340` on each frame on the ground, between the landing and the Entity's update, which then resets the fall's reference) and scripts. The sound side (item 34 and its snapshot) plays in `zd_sound --kit` ([formats/sound.md](formats/sound.md), The engine's implementation).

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
| `SND_Play` | 1538 | the plays into untracked lists (the others go through `slib::ai` vt+0x64 / +0xEC and `snk::Interface` vt+0x10) |
| `SND_InstanceIsPlaying` / `SND_InstanceStop` | 1517 / 1528 | instance lists |
| `SND_InstanceParamSet` | 1522 | globals: `0xA0` fall height, `0xA1` speed |
| `DYN_HasWallReport` / `DYN_ReportGetV` | 416 / 426 | the wall-bump breath |
| `ACT_TreeClear` / `ACT_NodeAdd` | 157 / 128 | the puppet's tree: one action node (`0x10271DE0`) |
| `ACT_NodeActionGet` / `NextGet` / `IsTransition` / `IsFinished` / `ACT_ActionExists` / `ACT_NodeActionSet` / `ACT_NodeActionSpeedSet` / `ACT_NodeRatioSet` | 123 / 2696 / 2695 / 2476 / 1957 / 126 / 127 / 153 | the per-frame action request (`0x10273880`) |
| `ACT_TreeGet` / `ACT_TreeVarExists` / `ACT_TreeVarFloatSet` | 158 / 2711 / 2272 | the walk and idle blend weights (`0x1007A8A0`) |
| `ACT_ActionCustomBitGet` / `ACT_KitMerge` | 1954 / 95 | action variations; the weapon's kit |
| `ACT_CurNumSignalsGet` and the `ACT_CurSignal*` getters | 2328, … | animation sound signals (`0x10271420`) |
| `slib::ai` vt+0x4C / +0x88 / +0x90 | interface | switch variable; instance or global parameter; the object an instance follows |
| `physics::Interface` vt+0x1C / +0x84 / +0xBC / +0xF4 | interface | the ground ray |

**In our `snd` module** ([formats/sound.md](formats/sound.md), The gamecode's interface): the gamecode's helper is the gamecode's (`rabbids/sound_kit_player.h`) and plays through `slib::ai` (`snd::SlibAi`), `snk::Interface` (`snd::SnkInterface`) and the `SND_*` natives; `snd::ItemPlayer::play(list, kit, item, params, switchVar, switchValue)` does the same engine-side for `zd_sound --kit` (`params.owner` is the kit's switch owner, `params.position` the puppet's); `System::playKitItem` is `SND_Play`; `System::playing` / `stop`; `System::setParam(id, 0x6E + n or 0x96 + n, value)`; `System::setSwitch(owner, variable, value)`. The footsteps' volume and pitch (global 11), the landing volume (global 10), the breath (instance parameter 5) and the heartbeat's snapshot all work; `zd_sound --kit` plays them.

User-insert source 2 is the instance's own speed (its position's change per second, `0x5D5CE0`), so the caller must move the instances with the puppet (`System::setPosition` each frame, the engine's stand-in for `slib::ai` vt+0x90). **Which footsteps read what** (both through the same `PC_Fs_Male_Walk_Vol` / `_Pitch` curves): the walks whose parent is `PC_Fs_Male_Walk_{L,R}_MODEL` read global 11, the speed the puppet sets (in the Safe House: Concrete and Dirt, Metal_Hollow, Wood_Hard; also Metal_Sheet, Grass, Leaf, Wood_Creaky, Water_Deep, Mud, Flesh); the walks whose parent is `PC_Fs_Male_Walk_MODEL` (Carpet, Porcelain, Plastic; also Gravel, Sand, Metal_Hard, the fences and grids, Matress, Wood_Boomy, glass, junk, water, fabric, cardboard), every run (`PC_Fs_Male_Run_*_MODEL`), the walk / run foley and the crouch breath read the instance's own speed. Landings read global 10.

## Open questions

**Movement and camera**
1. **The single-player start.** How the game places the player in the Safe House at start or on respawn. Leads: the bed / REBIRTH cinematics, the save restore, callers of PlayableActor vt+0x58. `Player_Start_LD` stands in.
2. ~~Eye heights in play.~~ Answered: standing, 1.600 m and 0.200 m behind the feet (the idle `FPS_WAIT_W00`); `Crouch_Wait` plays the same animation, so the crouched eye is that plus the IK's crouch hips curves ([formats/animation.md](formats/animation.md) 5.5).
3. **Field of view check.** A retail capture in docs/engine.md matched 48.8°, but the default is 60° vertical: that capture probably used another FOV setting. Needs a capture at a known setting.
4. **The camera-shake object** (`m_EmptyObject` is null in the instance).
5. **The vault's timing and motion** are the root motion (the `MagicBox` bone) of `FPS_CLMB_W00_Over` (1.71 m forward, 1.30 m up at the middle, 1.333 s) / `FPS_CLMB_W01_1m` (1.62 m forward, 1.03 m up, 1.0 s), now decoded ([formats/animation.md](formats/animation.md) 3.7); how the puppet applies it (`0x10280320`) isn't traced.
6. **Runtime checks:** the mouse delta's units (DirectInput counts, probably). The vertical sign follows the code (away from you looks up). (The frame order is traced: Objects and frame order.)
7. DYN flags `0x40` / `0x200`; whether the headroom cast's result is a distance or a fraction. (The speed-modifier list is the melee bash's: Movement. The move command's target and the immediate turn are answered: Movement, Steering, and Camera, Pitch.)

**Flashlight and sounds**
8. **The `.reflx`-over-`.rflxi` merge.** Inferred from missing fields; the loader isn't traced.
9. ~~**Mesh-collision materials** (`0x645540`): which `.mat` (the collision object's or the visual's) and how `0x6457C0` maps a triangle to an element.~~ Answered (Footsteps, [formats/motion.md](formats/motion.md) 3.1): the hit body's MOTION component's own `.mat`, by the `.geo` element of the hit triangle (the triangles numbered across the elements, `0x6456A0`; the element's u16 at +4, `0x6457C0`); with the default mask the level art's render meshes (group 7), not the LD surfaces (group 0) [I: the library's mask test]. Left: the library's filter test itself and its hit order.
10. ~~A switch value without a child.~~ Answered: the switch multi-player starts no child (`0x5DB050`: `0x5EB9F0` returns −1), so a walk or run step on Material 50 NONE (one Safe House floor, `LA_Grd_LoU_DirtBandsTile01_DA`) is silent; the land switch maps 50 to `HOLE_For_SmpSwitch.set`, which has no playable file, so landing is silent too ([formats/sound.md](formats/sound.md), Multi-players).
11. **Unknowns:** instance parameter 10 set on every puppet sound; flag `0x10000` on the spots; the wet-add counter.
12. **Buzz and Glitch:** whether scripts start them; they're dead in the player code.
13. **The torch's shadow casters:** whether the weapons cast into its map. (The arms don't and the lower body does when shown: Flashlight, Shadow. Its update order is answered: the end of the object pass, no lag; Objects and frame order, 4.)

**Frame order**
14. ~~**`AfterPhysics_CB`'s trigger**~~ Answered: the world's event 1 (`0x6056B0(1)` in `0x603290`, after the old-transform pass and MOTION's step), hooked by `0x1025CA20` through `ai::EngineInterface` vt+`0x4C` (Objects and frame order, 6).

**Breathing**
15. **The recovery breath's length.** `ONO_RUN_BREATREC_NORM_SRVM1.set` is a random sequence (mode 6) over 4 files with the loop region 0..0 once; SLib's sequence (`0x5E3FE0`) isn't traced ([formats/sound.md](formats/sound.md), Not exact yet). The engine plays 8 files (20.7 s in `zd_sound --kit`), longer than the low stretch and the refill after it, so the breath plays until the stamina is full and the list is stopped. If SLib ends it sooner, it restarts while low and stops sooner after.

## What the engine implements

Engine milestone 1, steps 1–6 and 8–12 below (September 2026; of 11, all but the jump and crouch sounds; of 12, all but the heartbeat). The gamecode is its own library, `librabbids.dylib` (`engine/src/rabbids/`, one file per gamecode class), which reaches the engine only through the AI function table and the interfaces in `engine/src/abi/` ([engine.md](engine.md), The gamecode library); the objects, their DYN, skeleton and AI modifiers and the frame are the engine's. Every number comes from the reflection data; the code constants are the gamecode's (the ZDM centres of `0x1007B780`, the key table, the IK's 0.2 factors).

- **Data and objects** (`PlayerManager`, `0x102D93A0`'s chain): the engine loads `Mng_Player.obj` and `MNG_CharactersCycling.obj` into the world (their AIs, `rabbids::PlayerManager` and `rabbids::CharactersCyclingManager`, take their values: the key table, the model objects, the fixed part). The player manager copies `PC_Actor.obj` and `CineCAM_mesh.obj` into the world (`OBJ_Duplicate`: `rabbids::PlayableActor` from `PC_Actor.reflx`, `rabbids::CAM_PlayableActorCamera` from `CineCAM_mesh.reflx`), the camera following the actor, and makes the puppet as `0x102BC930` does: a copy of the survivor template (the Casual one, `Casual_First_H_M_Reg_Test.obj`: its skeleton `H_M_reg_Skelet.skn`) with `Player_Fixed_Part_First.obj`'s modifiers copied in by class and ID (its DYN `Puppet_HM_First($38D)_0.dyn` at 2, its AI `rabbids::HumanPuppetFPS` with `Puppet_HM_First($38D)_1.reflx` at 3, its action kit at 9, the ZDEs and MTNs, which do nothing yet). The puppet's init takes its skeleton and DYN (`OBJ_MDFGet`), hooks `Callback_Action_AfterApply` onto the action kit and sets the DYN's spheres; its apply rank is the actor's + 1, the camera's 50.
- **Input:** through `IO_KeyboardKeyPressed`, `IO_MouseButtonPressed` and `IO_MouseMove`, which read what the platform (or a scripted input) gave the engine's IO for the frame: the keyboard table (`m_PadMapping_KeyboardMouse`, 128 slots) through the DLL's slot → virtual-key table (`0x10355000`); the platform maps macOS key codes to Windows virtual keys. Keys to stick, W > S and D > A. The mouse: `IO_MouseMove` counts (macOS mouse deltas while captured), y negated unless inverted, × mouseMul (102.195 at 50), × 3.3333334e-05, × padS. Option defaults 50 / 50 / 60, invert off.
- **Controller** (`PlayableActor`): the explore state's move input as above (tweak 0, every curve), the look input's mouse part, the behaviour choice (walk / run / idle), the gait switch with the running zoom's curves, the stamina.
- **Puppet and steering** (`HumanPuppetFPS`, `Steering`): the turn (at once) and pitch, the ground timer (`+0x234`, which the move input's "in the air" reads), `GoTo` / no command / the max-speed clamp, `ApplyToDyn` every frame with the ground snap (its ray hits the COB meshes: deviations.md T8), the ZDM centres and 10 iterations at spawn; the IK's camera part (landing hips, run roll, pitch with the neck shift) on the animated pose, set into the skeleton as the game does, on Spine2 (`SKL_OwnerSet(Spine2)`, `0x10079530`), so the arms and `CamProp1` under it follow the view. Not yet: the parts that move only the arms (strafe tilt, rotation lag, the `_Camera` curves, the hand IK, which needs a weapon, the forearms' look-at, the deep-water shoulders).
- **Animation** ([formats/animation.md](formats/animation.md) 7, stage 1): the puppet's action kit (`HumanFPSActionKit.ack`) plays its action tree into the skeleton every frame through the Edge job (`act`, `edge`, `anim`); the puppet's actions (`rabbids/puppet_actions.cpp`): the tree (one action node), `PlayAction`, the per-frame request (`0x10273880`) and the weights of 38, 39, 44 / 53 (`0x1007A8A0`: the speed, the gait's maximum, the stamina through the Rest and Run curves); the IK works on the animated pose. What asks for 38 and 39 stands in (deviations.md T15); the run behaviour's start asks for the rush.
- **The first-person body** ([formats/visual.md](formats/visual.md#the-first-person-body)): the puppet's table (`tbl::Modifier`) wears the shape the survivor's `rabbids::Shape_Manager` sets (`TBL_NumShapesGet`, `TBL_SetShape`; shape 18 stands in for the save's, deviations.md T19), which copies the arms and lower body into the world, binds them to the skeleton and keeps them at Spine2 and Hips; the manager hides the lower body (`TBL_ObjGetById`, `OBJ_ControlRenderSet`, `OBJ_ControlApplySet`) and the puppet's vt+`0x54` shows it again for signal list 6000 or the custom flag `0x10` (`human_puppet_fps_lower_body.cpp`). The arms draw skinned on the animated skeleton (their palette from its matrices every frame), in the G-buffer with their depth range, lit like the level's dynamic objects (SH at the Hips, the deferred lights and the torch), and cast no shadow. In the idle, walk and rush they stay below the screen (the pitch carries them, The pose in visual.md); `zd_dump --skin` checks the skinning in the bind pose. The untraced parts are deviations.md T20 and T21.
- **Camera** (`CAM_PlayableActorCamera`): the head frame, orthonormalised; the focal zoom · `m_Focale_Current` · 60 · 0.017453292, clamped to 0.05..2.8.
- **Torch** (`PlayableActor`, `playable_actor_flash_light.cpp`): all of Flashlight but the HUD and the stimulus, its On / Off sounds included (Flashlight, In the engine).
- **Sounds:** the puppet's sound helper (`rabbids::zd_SoundKitPlayer`, `0x10039B30` / `0x10039F00` / `0x1003A1C0` / `0x1003A4C0`) on the kits the puppet copies from the survivor's sound bank object (`rabbids::SoundBankObject`; the tools load `PC_SoundBank_Male_01.obj`, deviations.md T10), and the actor's vt+`0x98`. Through them: the torch's On / Off; the footsteps (`human_puppet_fps_footsteps.cpp`: `0x10075D60`, `0x102745D0`, `0x10274760`), their surface through `rabbids::GMatManager`'s ground ray (`0x102A9050`; `Mng_GMat.obj`, loaded by the tools, T10) and the MOTION stand-in's surfaces (T16), sound global 11 (`0x1007AEC0`'s end); the animation's sound signals (`puppet_signals.cpp`, `0x10271420`, from the actor's `AfterPhysics_CB`, which the world's event 1 runs and which also makes the actor's object follow the puppet); the walk behaviour's first-move foley (`playable_actor_foley.cpp`); the landing with global 10 (`playable_actor_landing.cpp`); the breath (`playable_actor_breath.cpp`, `0x100E0D60`: the run and recovery breaths with the stamina as instance parameter 5, the wall bump's voice) and the Stamina switch (`0x100E09F0`), MC_State reading Normal (deviations.md T18). Not yet: the heartbeat (it needs health: Heartbeat), the anxious voice (enemies), the jump, crouch, fall and U-turn sounds (their triggers aren't implemented), water, the rain's wet add (deviations.md T17).
- **Frame** (the engine's object pass, `wor::Objects::pass`), in the game's order (Objects and frame order): the actor (rank 10: the controller reads the input and commands the puppet); the puppet (11: its DYN applies with the level's collision objects and last frame's speed; its AI: the ground timer, the turn and pitch; its action kit, which plays its action tree into the skeleton's bones, then the AfterApply callback: steering, DYN values, IK, with TIME's dt, then the head joint cached for the torch); the kit's managers (32, nothing yet); the camera (50: the head frame through `SKL_GlobalGet`, set as the camera object's matrix, then viewport 0's focal and view); the user manager's listeners at the pass's end (the torch); then the old-transform pass, which gives each DYN its owner's transform for the next apply; the world's event 1 (the actor's `AfterPhysics_CB`: its object follows the puppet, the puppet's animation signals play); the render pass over the objects' modifiers (vt+`0x3C`: the action kits drop the signals that ended); and the flush of the objects' changes (the torch's lights take its matrix). The controller still reads the puppet's axes, which are what the actor's are after the follow. `zd_viewer --play` spawns at `Player_Start_LD` and renders viewport 0; dt is TIME's (1/60 on the first frame, at most 0.1666661 s).

Checked with `zd_player` (60 fps, from the spawn; docs/engine.md):

| Check | Result |
|---|---|
| W, 2 s | the steering's speed: 0.187 m/s on the first frame (the DYN has no ground report yet, so the move input slews the accel scale toward the air's 0.3), then +0.2 per frame (12 m/s²) to 2.585 at 0.217 s, then the start ramp (`SpeedCoefFromTimerSinceMoved` 0.6 → 1): 2.73 at 0.233 s, 2.94 at 0.333 s, **3.000** from 0.417 s. The body moves at each speed a frame later (the DYN applies last frame's) |
| D / A, S, W+D, S+D, W+Shift | **2.548**, **2.325**, 2.770 (53° off forward), 2.419, **4.900** m/s |
| Letting go | Shift: 4.9 → 3.0 in one frame (the walk gait's maximum clamps the speed, `0x10280A50`); W: −0.308 per frame (18.5 m/s²), stopped in 10 frames, idle once the blended stick is under 0.1 |
| Stairs | The Safe House subway stairs are a 34.8° ramp in collision (`DEC_TOPO_Subway_Stairs`). Walking down from the top: 8 frames at most without a ground report (the snap pulls the body back after the 0.1 s grace), no landing (was 24 frames and the landing's 0.20 m eye dip); running down: at most 9 (was 50, a 0.36 m dip). Walking and running up: no frame off the ground, as before |
| Strafing | D, then A: 2.548, 2.239, 1.738 (the braking branch, Movement), 1.429, … 0.195, then −0.114, −0.314, … (+0.2 per frame); D turning right at 5 counts a frame (1.02 rad/s): 2.548 m/s, 88.3° right of the view (90.2° without turning: the animated `CamProp1` is turned about 0.2°, the bind pose's 0.24°), the move lagging two frames of turn |
| Stamina | 1 → 0 in 8.0 s of sprint; the refill starts 2 s after the last running frame, walking or standing, full 5 s later |
| Mouse | +1 count x: yaw −0.1952°; −1 count y: pitch +0.0034 rad; pitch stops at +1.0 and −1.35 |
| Eye | feet (−83.720, −5.064, 57.913) + the idle's `CamProp1` (−0.0001, −0.2001, 1.6000) turned by the sight: eye (−83.714, −5.264, 59.513), 1.6000 m up and 0.200 m behind the feet (the spawn's frame, before the first apply, still has the bind pose's 1.6596 m); walking at 3 m/s it bobs 1.5933–1.6400 m and sways ±1.5 cm over 1.072 s, at 2.325 m/s (S) 1.5959–1.6340 and ±1.3 cm over 1.209 s, running (the rush) 1.5662–1.6742 and ±7 cm; standing and looking fully down (−1.35) it settles at 1.4438 m (0.156 m down) |
| Animation | every frame of standing, walking at 3 and 2.325 m/s and running puts `CamProp1` within 1e-6 m of `tools/zombi/animation.py` (its job and its tree; [formats/animation.md](formats/animation.md) 7) |
| Field of view | 60.000° (π/3 in float); 54.545° after 0.6 s of sprint (zoom 1.1), 56.1° at 0.5 s |
| Footsteps | step delays at the keyboard's speeds, against `FPS_FootstepsDelays.crv`: S 2.325 m/s every 35 frames (0.5788 s), D 2.548 every 32 (0.5322), W+D 2.770 every 30 (0.4928), W 3.000 every 28 (0.4600), running 4.900 every 19 (0.3090); left and right alternate; the speed-timed foley 3 frames (0.05 s) before each step but the first after the spawn; turning in place at 4.088 rad/s (20 counts a frame) a step every 13 frames (0.2042 s), every second one a scuff. From rest (W at frame 31): the first-move foley at frame 31, the first step at frame 60 (its forced step lost, known-bugs.md #30). Sound global 11: 2.9998 walking, 4.8997 running, 3.6354 climbing the stairs (the speed has the vertical part), −4.0878 turning in place |
| Surfaces | `zd_player --sound` prints the Material each step read: 4 Concrete on the lino and HUB floors (`LT_Floor*`, the spawn), 1 Dirt on the floor debris and cardboard props (`PFB_Pr_Gen_Sta_Drt_*`), 30 Carpet in the travel agency (`LT_Floor01TravelAgency`), 7 Metal_Hollow on the treads of the stairs to the hall (`StairsToHall`, `LT_Stairs.mta`); the walk switch plays the concrete set for Dirt and Concrete, `Heavy_Walk_Carpet` on carpet, `Walk_L_MtlHollow` on the stairs |
| Animation foley | two `PC_Fol_Walk` per step while walking (vr02's then vr01's, 2 frames apart at 3 m/s, e.g. L at frames 62 and 64 after the step at 60), none while running (the rush has no signals) |
| Landing | dropped from 1.46 m above the spawn's floor: 36 frames in the air, the landing on the next frame (the actor reads the puppet's ground timer of the frame before): `PC_Fs_Male_Land_Concrete`, global 10 = 1.4586 m |
| Breathing | `zd_player --breath` (regress.sh's `player_breath`), W+Shift from the spawn: the run starts at frame 1, the run breath (`ONO_RUN_BREATH_NORM_M1.set`) at frame 2 with parameter 5 = 0.9979 (1 − 0.125/60), −88.1 dB of user insert, then −18.8 dB at 0.5 s (st 0.940), −8.3 at 2 s (0.752), −2.6 at 4 s (0.502), 0 from 7 s; the Stamina switch 1 from 4 s, 2 from 6.5 s, 3 from 7.5 s. The wall across the room at frame 102: the bump's voice (`ONO_RUN_COLLISION_SRVM1_NORM.set`) at frame 103, once. Stamina 0 at frame 480 (8.0 s), the low flag with it; frame 481: the recovery breath (`ONO_RUN_BREATREC_NORM_SRVM1.set`) replaces the run breath. The refill from frame 601 (2 s), the low flag cleared at frame 646 (st 0.153), the latch cleared at 647; the recovery breath plays on to full stamina (0.99999917 after frame 900, 1 after 901: 301 refills of 0.2 · 1/60 in float) and is stopped at frame 902, its fade-out over 3 s (ended at 1082). A 115-frame sprint back from full stamina (st 0.7604): the run breath from frame 977, a bump at 1087; walking, it plays on while the stamina refills (from frame 1211) and is stopped at frame 1283 (full), ended at 1300. MC_State 0 throughout |

Not implemented yet: the interactions (E: crouch areas, obstacles, ladders), the U-turn (V), jump, water, the pad, health and the heartbeat, the rest of the animation's stage 2 (weapon kits, idle variations, the signal lists other than the sounds, footsteps and the lower body's; [formats/animation.md](formats/animation.md) 7), the IK's arm parts, weapons, the option menu and saved bindings. Temporary differences are in [deviations.md](deviations.md).

## Implementation order (milestone 1)

Physics has its own order in [formats/physics.md](formats/physics.md) (COB data → DYN core → broadphase → player glue → max-step reaper → moving COBs → zones → MOTION). Around it:

1. **Data readers.** A reflection reader with the class-default merge, keyed by the name hash ([formats/reflection.md](formats/reflection.md)): `PC_Actor.reflx`, `Puppet_HM_First($38D)_1.reflx` (reached through the fixed part, as the game does), `CineCAM_mesh.reflx`, `Mng_Player.reflx`. The `.crv` curves through `k3d::Curve`; the `.dyn`; the `.skn` for `CamProp1`'s bind matrix.
2. **Input** (platform): the virtual-key table and the slot → action lists from `Mng_Player`; action states (held / pressed); keys to stick (W > S, D > A); the mouse delta × mouseMul / 30000 × padS with the invert flag; option defaults 50 / 50 / 60.
3. **Controller** (the explore state): the move input exactly as above (tweak index 0, every curve), running on held Shift with stamina, the look input (yaw on the actor, pitch clamped to +1.0 / −1.35).
4. **Puppet and steering** into the DYN (accel 12 / decel 18.5, max speed by mode, the DYN values every frame).
5. **Camera:** eye = puppet × the animated `CamProp1`, with the procedural pitch and neck shift; the crouch hips offset and landing curves; run roll; 60° vertical (π/3 exactly) × `m_Focale_Current` × the running zoom. The animations are [formats/animation.md](formats/animation.md) 7's stage 1 (done; T1 retired).
6. **Spawn:** `--wog M01M02_SafeHouseRoomSASS`, feet at `Player_Start_LD`.
7. **Interactions:** the `InteractiveManager` candidate test and E; crouch areas (CrouchIn / Crouched, the hips curves, the collider shrink, × 0.5 speed, automatic stand-up); obstacles' selection, frame and prompt. The vault's motion waits for the animation decoder (or a stand-in logged as a deviation). No ladders in the room.
8. ~~**Torch as data:** `PC_SpotLight.obj` and its seven lights at `CamProp1` with the offset and slerp rule; an intensity hook per beam, low beam at start, the specular light always on; the regular spot shadow (level 2). Then remove the viewer's `setTorch`.~~ Done (Flashlight, In the engine).
9. ~~**Torch logic** mirroring `0x100E36F0`: battery, blink curve, input timing (0.25 s), SetOn / SetBeam, the curve modes behind a script-style API.~~ Done.
10. ~~**The `snd` additions** (bank items, switch variables, instance parameters, pitch, mix snapshots), then the torch's on/off sounds.~~ Done: the gamecode's sound helper, the puppet's kits and the torch's On / Off (Flashlight, In the engine).
11. ~~**Footsteps** (speed-timed, alternation, foley; the surface from a down-ray, global 11 = speed), then landing, jump and crouch sounds (global 10 = fall height) and the first-move foley.~~ Done but the jump and crouch sounds, whose triggers wait for step 7 (jump: item 10 in `0x100DD520`, item 5 without a Material in `0x100DD480`; crouch enter `0x100F70D0`: item 74 and voice 14; exit `0x100F92D0`: item 74) and the fall's voice (24, `0x100F79D0`) and U-turn (77, `0x100F8410`); plus the animation's sound signals (Sounds).
12. ~~**Stamina and breathing** (MC_State Normal until there are zombies)~~ Done, with the wall bump's voice (Stamina and breathing; MC_State: deviations.md T18). The heartbeat and its mix snapshot wait for health (Heartbeat: the Entity's health and the fall damage).
13. **With zombies (later):** the enemy manager's globals, Stress (MC_State), the anxious voice (`+0xCC4`), and the torch stimulus.
