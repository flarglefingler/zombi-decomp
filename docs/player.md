# The player

Research for engine milestone 1: walk the Safe House in first person. Sections:

- the objects the player is made of, and the spawn;
- movement, the camera, the actor's behaviours, the interactions (crouch, vault, slide and ladders), and the PC controls;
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

**Per frame** [V]. The exe's object pass (`0x601010`) runs the objects by apply rank (`mu8_ApplyPrio`; each rank's list `world+0x423C + rank × 0xC` with its count read at every step, and a copy made during the pass joins its rank's list at once, `0x633320` → `0x610030` → `0x6108D0`, so it applies in the same pass when its rank isn't below its maker's), and `0x63D530` applies each object's components in list order: none of these has modifier flag `0x800`, which would defer it to the later apply pass (`0x601280`; component flags are the file's `0x25` | `0xA`, `0x6ECC80`). The ranks: `PC_Actor.obj` 10; the puppet the actor's + 1 = 11 (`0x10274B00`); the camera 50 (`0x10190E80`). The puppet's list comes from `0x102BC930`, which inserts the fixed part's components by index into the survivor's (skeleton, table, `Shape_Manager` AI): ZDE 11/4/13/14 at 2..5, MTN 0/1 at 6/7, **DYN at 2**, the action kit at 9, **the AI at 3** (`0x631F60` → `0x633F70`, an insert). So the puppet's order is skeleton, table, DYN, AI, ZDEs, MTNs, action kit, `Shape_Manager`, sound kits, the same as `Puppet_HM_First.obj`'s file order.

1. **The actor** (rank 10, `PC_Actor.ai`, vt+`0x1C` = `0x10251910` → vt+`0x48` / +`0x4C` / +`0x50`, The actor's behaviours):
   - vt+`0x48` (`0x100DB340`): the landing; the Entity's update (`0x10253210`), which first **resets the move command** (actor `+0xC0`, `0x1025B790` → `0x10259F00`) and keeps the fall's reference; the breath; the running zoom (vt+`0x204`); then the arms' behaviour `0x12` started when it may;
   - vt+`0x4C` (`0x10253CB0`): the **controller** (`0x100F4380`, its machine: the explore state reads the move input, `0x100EEBC0`, desired velocity → actor `+0x864`, and the look input, `0x100EFA70`, yaw → `+0x880`, pitch → `+0x894`, and picks walk, run, idle or the crouch-in), then the **behaviours** (`0x1025DE30`): the walk (`0x100F5A50`) or run (`0x100F6020`) submits the command (the new sight, the look, a velocity relative to the actor), the interactions theirs;
   - vt+`0x50` (`0x100DB2E0` → `0x102531D0` → `0x1025B300`): the command is resolved into a target block and copied to the puppet's `+0x68` (vt+`0x110`, `0x10072770`).
   The move input builds the direction in the **actor's** axes (its object's vt+`0x24` / +`0x2C`) and the strafe factor against the **puppet's** sight; the behaviours turn the actor's axes by the yaw.
2. **The puppet** (rank 11):
   - its **DYN** applies (`0x74DA20` → `0x7BEC80`) with the speed and traction the steering set **last frame**;
   - its **AI** update (vt+`0x1C` → `0x10271390`): the ground timer (`0x10272690`, `+0x234` = 0.1 s while the DYN has a ground report), then `0x1007AEC0`: the sight steering turns the body to the target's sight (`0x1027F1E0` → `0x1027E6E0`, at once for the player, Camera), `+0x268` = its yaw rate, the view's pitch from the target's look, `+0x26C` = the pitch rate; then the animation's action (`0x1007A8A0`);
   - its **action kit**, and right after it `Callback_Action_AfterApply` = `0x10074AE0` (registered for the class in `0x1007BC20` as `0x10073C00`; the puppet's init `0x1007B560` hooks it onto the action kit, `+0xE4`, with id `0x2FFFF`, and `0x63D530` runs a component's `0x2FFFF` callbacks right after its apply, `0x63E7F0`): the steering (`0x1027F580` → `0x10280FE0`) measures what the DYN just did and accelerates toward the target, `0x1027FAF0` → `0x1027FB50` pushes the values and speed into the DYN for its next apply; the footsteps (`0x10075D60`); the first-person IK (`0x10079530`); `SKL_GlobalGet` caches the `CamProp1` matrix (`+0x6D8`); the puppet's repulsive zone (its MOTION 0, `Puppet_HM_First_Repulsive_zone.mtn`) switched on with `m_bAuthorizeForcefield` (1) unless fully ragdolled (`0x10276F90`; [formats/motion.md](formats/motion.md) 4.8: the zone pushes the dead bodies and props the player walks into, and nothing pushes back) [V: `0x10074AE0` calls them in this order].
3. **The camera** (rank 50): `0x10195AC0` → `0x10190C40` reads the head frame through the actor's camera target (actor `+0x30`, vt+0 `0x10051070`) → puppet vt+`0x15C` (`0x10074C50`), which calls `SKL_GlobalGet` again: the object's matrix after this frame's DYN move and turn, with the bones the IK set, and sets it on the camera object. The views manager (`Mng_Viewport.obj`, rank 32, after the actor) gives its view the field of view from the camera's zoom and focal (`0x102E0A60`); the view takes the camera's matrix at the frame's preparation end (step 7; Camera, The views).
4. **The end of the object pass** (`0x601010` → `0x4632E0`, after every object applied): the user manager (`LyNUserManagerInterface`, the DLL's `0x1039A0CC`) calls its listeners of event `0x2000` (their vt+`0x40`), in the order they registered. The actor's (`+0x378`, registered by its vt+`0x18` `0x100E7280` on its first apply) runs the torch (`0x100E7C30` → `0x100E36F0` with TIME's dt; Flashlight), so the torch reads this frame's head joint. The puppet's (`+0x300`, `0x1007B520`) casts its water ray (`0x1007B6D0`, not implemented).
5. After the passes (the object pass, the later apply pass `0x601280` and the world's events 6 and 3), the world's `0x610BE0` sets every object's old transform to its current one, which the next DYN apply sweeps from. It includes the turn, which came after the DYN. (A DYN ground contact puts the old transform's rotation back, [formats/physics.md](formats/physics.md) 2.4: had the turn come before the DYN, it would be undone every frame.) Then MOTION steps (`0x647E00`).
6. The world's callbacks of **event 1** run (`0x603290` → `0x6056B0(1)`), among them the actor's `rabbids::Entity::AfterPhysics_CB`, which the Entity's start (`0x10256290` → `0x1025CA20`) hooks there through `ai::EngineInterface` vt+`0x4C` (list 0, event 1; `0x6DA230` → `0x60C860`) [V]. It (`0x1025AD50` → `0x1025B8B0` → vt+`0xC0` = `0x1025B140`, with TIME's dt):
   - moves the actor's object by what the puppet moved since the last call (`+0x188`, set at the placement `0x10255A20`), less the steering's correction (puppet `+0xC0`, zero without a target error), and gives it the puppet's sight and banking (object vt+`0x30`), so the next frame's actor axes are the puppet's after this frame's turn;
   - calls the puppet's vt+`0x80` (`0x10275160`): its animation's signals (vt+`0x54` → `0x10071D10` → `0x10271420`: the sounds of list 2000, the footsteps of list 1002; [formats/animation.md](formats/animation.md) 3.6; then `0x10074860`'s own part, the outfit's lower body shown or hidden, [formats/visual.md](formats/visual.md#the-first-person-body)), then `0x10275000` (the stop-on-out sounds' lists that ended dropped).
7. Event 4; SLib's update; then before the frame renders (`0x63BC00`): the visible objects' modifiers get their vt+`0x3C` (`0x63B910` → `0x63B9C0`: the action kits drop the signals that ended and zero the others' weights; the puppet's table puts the outfit's objects at their bones, `0x69E7C0`), and, at the end of that preparation, the user manager's listeners of event `0x1000000` (`0x463950`, their vt+`0x6C`): the views manager's (`0x102E0C10`) gives each view its camera's matrix and the sound its listeners (Camera, The views); then the objects' changes are handed to their modifiers (`0x610AE0`): the torch's lights take its new matrix ([formats/lighting.md](formats/lighting.md), Lights of run-time objects), the puppet's skeleton hands its object's matrix to the skinned arms (`0x6382C0`, [formats/visual.md](formats/visual.md#skinned-meshes)).

### The survivor's puppets [V]

Both survivor puppets derive from `rabbids::HumanPuppet` (hash `0xFF9082F9`, size `0x300`, registration `0x10072FF0`, constructor `0x10071860`, vtable `0x10322870`; base `rabbids::Puppet`): the first-person one (`rabbids::HumanPuppetFPS`, `Player_Fixed_Part_First.obj`'s AI `Puppet_HM_First($38D)_1.reflx`) and the third-person one (`rabbids::HumanPuppetThird`, hash `0x8DD9F12E`, size `0xB50`, registration `0x10084230`, vtable `0x103233F8`; `Player_Fixed_Part_third.obj` (`38D02009`), AI `Puppet_Daren_Third($38D)_1.reflx` (`38D02015`), the characters manager's `m_PlayerPuppetFixedPartThird`). The base reads four templates (`m_SlavePuppetTemplate` `+0x2B8`, `m_BackpackTemplate` `+0x2C0`, `m_SyringeTemplate` `+0x2C8`, `m_HammerTemplate` `+0x2D0`) and its init (`0x10072C50`, after the base's `0x10263C20`) sets the object's control flag `0x40000` (active whatever the sectors) and, for a copy, copies them:

| Template | First person | Third person | Its copy |
|---|---|---|---|
| `m_SlavePuppetTemplate` | 0 | 0 | at the object's position, applied and rendered right after it; its puppet (`0x10049530`) becomes the other puppet (`+0x2DC`), of kind 2. None in the survivors' data. |
| `m_BackpackTemplate` | `GPE_BackPack.obj` (`5BD01479`) | the same | `+0x2E0` (vt+`0x1B8`); its file doesn't render it. The backpack screen's kneel shows the third-person puppet's on its bone ([gameplay/inventory.md](gameplay/inventory.md) 9.3). |
| `m_SyringeTemplate` | `GPE_Syringe.obj` (`5BD02403`) | the same | `+0x2E4` (vt+`0x1BC`), not rendered (its object's vt+`0x74(0)`); shown by the animation's signal lists `0x1774` / `0x177B` (`0x10072040`: linked to bone `0x9820BF06`, its own action played), which aren't mirrored yet. |
| `m_HammerTemplate` | 0 | `GPE_Hammer.obj` (`86D0DD44`) | `+0x2E8` (vt+`0x1C0`), not rendered. The roadmap's **hammer** (ripping boards off doors, barricading with planks) starts from this copy: only the third-person puppet has one, so the hammer's actions are the third person's. |

(In the versus modes, the game flags' bit 6, each is copied only once.) The base also keeps the other puppet (`+0x2DC`) and hands it what it gets: the actions (vt+`0x128` `0x10072320`, vt+`0x12C` `0x10072350`), the target (vt+`0x110` `0x10072770`, moved by the other's offset), the placement (vt+`0xD8` `0x10072BF0`), the weapon (vt+`0x188` `0x10072C20`), the activation (vt+`0x84` `0x10071BF0`: the object applied and rendered, the syringe's copy rendered while shown, `+0x2EC`, and the puppet renders, the outfit's head and accessory with it, the Shape_Manager's `0x10278EB0`), and answers for it by kind (vt+`0x94` `0x10072400`). SetupPuppets links one (vt+`0x9C` `0x100725C0`) only when views of both kinds show the player at once (the split screen); in the campaign there's never one. Its animation signals (`0x10071D10`) add to the base's the weapon's re-fire (list 6013) and the camera's death flag (4001); lists `0x1772` and `0x3F5` (the actor's `+0xE4F`, `+0xE58`), `0x3F4` (the weapon lowered) and the syringe's aren't mirrored yet.

**The third-person puppet** (`rabbids::HumanPuppetThird`, `rabbids/player/human_puppet_third/`) [V]. Its init (`0x1007F890`) is HumanPuppet's (with the base's: the action kit, its generic-action map, global map 10 with 98 entries of `HumanThirdActionKit`, `0x1007DCC0`; the table; the sound helper), then the skeleton and the DYN, the steering's init (`0x102827D0`: the "player only" crossable bits through vt+`0xB8`), the soft collision, the head's (`0x07C159A2`) and the camera box's (CamBox, `0x9AB57F8A`) world matrices into `+0x668` / `+0x6A8`, the look and its up from the object, the aiming blend (`+0x5DC`) 0, the ceiling (`+0xAE0`) `FLT_MAX`, then the FX items' reset (vt+`0x1C4`). Its start (`0x1007F840`) hooks `AfterAction_CB` on the action kit (`0x1007D9D0`: CamBox's matrix into `+0x6A8` right after the kit applies) and its user-manager listener (`+0x300`) on event `0x2000`. Each frame:
- **its AI update** (vt+`0x1C` → `0x10271390`): the kit merge when asked (`0x1007DBD0`), the ground timer, then vt+`0x6C` (`0x1007F490`): its own **body frame** (`+0xAE4`: X, sight, up, position) turned toward the target's sight by the steering's sight (`0x1027E6E0`, with its own turn rates at `+0xB24`) and put at the object's position, `+0x268` its yaw rate; the pitch the target's look's (asin), within ±60°, `+0x26C` its rate; the soft collision's push (not scaled, where the first-person one multiplies it by the maximum speed); the target's sight kept on the object's while within 0.8 rad of it, then slerped to it at 1 / s for a frame and 40 / s until within 0.3 rad; the frame's look (`+0xB2C`) toward the target's at 15 / s; the object turned by the steering (`0x1027F1E0`); the steering's update (`0x1027F580`), `+0x264` its measured speed, the repulsive zones; then vt+`0x78` (`0x1007F2B0`): the action request, and **the hammer** (`GPE_Hammer.obj`'s copy) shown and linked to RightProp1 (`0x9820BF06`, turned −π/2) while the action has signal list `0x177A`, hidden and unlinked after;
- **at the end of the object pass** (`0x1007FBA0`, while its object applies): the steering's root motion and push into the DYN (`0x1027FAF0`), its per-frame states cleared, `+0x264` again; the **aiming IK** while the action's custom flags have `0x20` (its blend `+0x5DC` up at 20 / s; a sphere cast for the ceiling; the spine's, shoulders', arms', Neck's and Head's bones turned toward the aim and kept, then blended back with the falling blend once it stops), else the blend down at 20 / s; then the head's and CamBox's matrices cached. The camera reads CamBox's (vt+`0x15C`, `0x1007DC30`) where the first-person puppet gives CamProp1's.
- its **effects** (list 4000, vt+`0x58`, `0x1007DA00`): 100 the SFX manager's template at Neck, `0x6D` at `0x8F39FA4E`, each in a frame whose Z is the bone's Y axis (`0x102FFCF0`), linked to the bone.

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
- **The speed modifiers** (ctrl `+0x78`) [V]: the push (the shove, behaviour `0x2B`, update `0x101001D0`; not the bat's swing, `0x3F`: [gameplay/melee.md](gameplay/melee.md) 3) pushes `hthCoefFromTime_Move(t)` into it, and `hthCoefFromTime_Rotate(t)` into the rotation's list at `+0x68`; the explore state clears both counts at the end of every frame.
- **Crouched:** the walk behaviour multiplies by `m_Crouch_SpeedFactor` (0.5) while crouched (behaviour `0x46`); crouched always walks, never runs.
- **Max speed** (`0x1027E370`), by the puppet's category (`0x102720B0` on the steering's `+0x1B0`): 3 (climbing) → WALL_CLIMBING, 4 (crawling) → CRAWLING, 5 (aiming) → AIMING × the weapon in use's `m_AimMoveCoef` (the playable actor's `+0xDE0` → `+0x2EC`), else running → RUN, otherwise NORMAL; × the same block's SpeedVariation (1) × scale (1). (The engine took the mode from a field nothing set, so the aimed walk ran at the walk's 3 m/s instead of 2 until the zombie crawl's fix: [gameplay/zombies.md](gameplay/zombies.md) 6.6.)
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

  Max speed (`0x1027E370`) is the mode's `STEERING_SPEED_MAX_*` × its `SpeedVariation_*` coefficient (`CruisingSpeedVariation`, `CoeffMin`..`CoeffMax`: 1..1 for every player block; each block's timer ticks, `0x102824B0` from `0x1027F580`, and when it runs out the timer, the coefficient and the period are drawn again, three steps of the gamecode's generator: every 1 to 3 s for the player's blocks, after a first timer of up to 10 s from the init's table draws) × the scale `+0x214`; the running flag `+0x20E` follows the gait (`+0x2B0`).
- **Into the DYN** (`0x1027FB50`, every frame, for the DYN's next apply): friction (10, 10, 1), friction model 0.1 / 0.1 / 1.0, flags `0x40`, max step 0.3, wall cosine cos 47° (0.681998, overwriting the `.dyn` file's cos 35°), traction = friction × v, speed = (v.x, v.y, the DYN's own z speed), gravity (0, 0, −9.81), ZDM 0 enabled. Near-still on the ground, the z speed is clamped to 0 and MinSpeed set to dt·19.62. Details in [formats/physics.md](formats/physics.md), The player's parameters.
- **The ground snap** (`0x10282250`, first thing in `0x1027FB50`) [V]: the first-person puppet's init (`0x1007B560`) sets the steering's `+0x23C`. Then, when STEERING_ON_Z is off, the state isn't special and the ground timer has run out (`+0x234` ≤ 0: no ground report for 0.1 s), a ray goes 0.5 m straight down from the feet (`physics::Interface` vt+`0x84`: world 0 "Physics Main World", default query params, the puppet's own bodies ignored, one hit), and the hit's normal is **subtracted from the steering's direction** (`+0x1C8`), which isn't normalised again. The wanted velocity (direction × speed) so gets |v| of speed into the surface below, and 0x1027FB50 adds it to the DYN's own z speed. On a ramp's convex top edge (walking down the Safe House subway stairs, a 34.8° ramp in collision) the body leaves the slope, stays "on the ground" for the 0.1 s grace, then is pulled back down within a couple of frames, so the 0.3 s the landing needs never passes. The ray finds nothing when the surface is more than 0.5 m below, so a real drop is a fall.
- **Who has a command** (`0x10272BF0`) [V]: the steering follows the target only while the puppet is in category 0, 4, 5 or 3 and, with an actor, its action was asked for with b1 (`+0xF5`: the arms' 38 / 39 / 210 / 211, the rush, the weapon's lowering and raising are), or isn't playing yet and isn't kept (`+0xF6`), or the action's signal list 6005 is live; otherwise the speed decays (`0x102808F0`). A walk that stands still commands "stay" (`0x1025A5D0`: speed and target type 0), which `0x1025A840` resolves into a go-to the actor's own position at speed 0: the GoTo brakes at DECEL × the accel scale (which the move input slews to `frictionCoef_StoppingOnGround`, 1) toward a point one frame's move behind.
- **Walking is code-driven** (`DYN_SpeedSet`). Root motion (`0x10280320`) adds the magic box's move when the action's custom flags have `0xE000`: the vault and the slide (Vault and ladders, Root motion; Slide under); on a ladder the steering moves the object by the magic box's velocity with the DYN off (Vault and ladders, Behaviour `0x44`).
- **Stamina** (`0x100E0870` / `0x100E09F0`): st in 0..1; running drains 0.125/s (Easy 0.12). A drain restarts the refill delay: 2 s, or 0.01 s when low (the low flag as it was before the drain). The refill is 0.2/s. Low at st ≤ 0, cleared at st ≥ 0.15. So about 8 s of sprint, then 2 s and 5 s to refill. The run key is held, not toggled. The refill is behaviour `0x3C` (vtable `0x1031ACEC`, update `0x101040D0`: `0x100E0870` case 3; prio 0, channels `0x81`, blocked `0x80`), which the explore state starts (resumable) every tick it may (`0x100ED53F`–`0x100ED5A8`); the delay counts down there. The run blocks channel `0x80`, so the refill doesn't run while the run behaviour exists: it starts on the first explore tick after the run ends, and the interactions leave it running. So stamina refills while walking as well as standing, 2 s after the last running frame [V]. (The walk behaviour `0x10100CC0` itself neither drains nor refills.)
- **Behaviours** (`0x100ED280`) [V]: the explore state dispatches 9 when in a crouch area's interaction (and Crouched isn't running); otherwise, when anything moves (`+0x864`, the yaw `+0x880` or the pitch `+0x894` non-zero), 7 (run) if running (not low, the run flag, `CanDo(0x2D)` forced) and not crouched, and no reload (`0x22`) runs unless the run action changed (pressed or released: its condition's vt+`0x20`) since the run last started (the controller's `+0x1F0`, read before the frame sets it; the run's start clears it), else 6 (walk); otherwise 8 (idle). So a reload goes on when the run key was held already, and the run key pressed during it starts the run, which displaces the reload (equal priorities, forced): it's cancelled ([gameplay/firearms.md](gameplay/firearms.md) 6.8). The run behaviour (`0x101027A0`) ends when stamina is low, and its exit puts the walking gait back. The gait switch (`0x100E0780`) sets the running zoom's curve and the puppet's gait. The machine, the behaviours' lifetimes and the scheduler: The actor's behaviours.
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

**Set-up** [V]: at spawn `0x102DC1D0` duplicates `CineCAM_mesh.obj`, targets the actor (`0x10190970`) and makes it the game player's camera, its slot 0 (`0x1019A7C0`: the object's apply and render on, then the views manager's layout; The views, below). Its reset (vt+`0x10`, `0x10192170` → `0x10190E80`: apply rank 50, no blend, no zoom; its action kit; not dead) and init (vt+`0x14`, `0x10195860`) set first person and would link `m_EmptyObject` to the bone "CineCAM_Bone", but the instance sets `m_EmptyObject` to null, so the view object is the camera object itself [V data, I effect].

**Per frame** [V]:

```
M = the puppet's head frame: SKL_GlobalGet(skeleton, m_HeadFrame_JointIndex 0x9FD413BF = "CamProp1")   (0x10074C50)
the view (vt+0x44, 0x10194DE0): the requests, the view in the puppet's frame, the modes' changes (The modes, below)
the blend (0x10190AD0)
first person: no offset, no collision (the third-person sphere cast 0x101945F0 is skipped)
orthonormalise keeping X: Y = Z × X, Z = X × Y, each normalised; camera.SetMatrix(M)   (0x10190C40)
the views manager: CAM_ViewFocalSet(view, focal) (0x102E0A60); at the preparation's end
  CAM_ViewMatrixSet(view, camera's view object) (0x102E0C10; exe 0x4B5B40: rows X, −Z, Y, T: x right, y down, z the sight)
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
- **Field of view** [V]: `focal = cam+0x34 · m_Focale_Current (1.0) · FOV option (degrees) · π/180` for view 0 (`0x102E0A60`, `0x102DFEE0`; another view's is `cam+0x34 · m_Focale_Current`), clamped to 0.05..2.8 rad (`0x64A190`). The option defaults to **60** (menu 40..60 in steps of 5). The projection (D3DX PerspectiveFovLH) takes it as the **vertical** field of view (`K3D_VerticalCentering` 1): 60° vertical, 91.5° horizontal at 16:9. The engine's default `Camera::fovY` is 1.05 rad (60.16°); the game's is exactly π/3.
- **Running zoom** (`0x100DCE10`): `cam+0x34` = 1/z, with z moving toward `RunningZoomIn` (1.0 → 1.1 over 0.6 s) at most π per second while running, and back with `RunningZoomOut` (1.1 → 1.0 over 0.3 s). Running FOV ≈ 60 / 1.1 = 54.5°. **The aim shares this slot** (`PA+0xBB4` curve, `+0xBB8` time, `+0xBBC` speed): `0x100DC1F0` puts the weapon's `m_AimInCurve` there on the aim's start and `m_AimOutCurve` on its end, at the handling level's speed ratio; a melee weapon has none (aiming empties the slot, so the FOV doesn't change), the Browning zooms to 1.1503: 60° to 52.2° over 0.375 s ([gameplay/firearms.md](gameplay/firearms.md) 7.2).
- **Near / far:** the settings' camera block, 0.03 / 1500 (as the renderer does already).
- **Head bob:** none procedural; it comes from the first-person animations (`HumanFPSActionKit.ack`, `A8D000D5`) moving `CamProp1` [V: [formats/animation.md](formats/animation.md) 5]. Walking plays action 38 `Weapon_Move`, a blend of a slow and a fast walk by p = (speed − 0.5) / (max speed − 0.5) and of a breathless walk by the stamina (`0x1007A8A0`); standing plays 39 `Weapon_Wait_WithBreathless`, 0.2 s crossfades between them. At 3 m/s and full stamina the eye bobs between 1.5933 and 1.6400 m (4.7 cm) every 0.536 s and sways ±1.5 cm sideways over the 1.072 s cycle; at 1 m/s 2.2 cm and ±0.95 cm over 1.49 s. The normal walks don't turn the view. 38 and 39 are asked for by behaviour `0x12` (The actor's behaviours): 38 above 0.05 m/s on the ground, else 39.
- **Procedural IK on the camera** [V]:
  - Run roll (`0x10078E90`): while running, the roll moves toward −sign(yaw speed)·`RunRollEffect_AngleFromRotationSpeed`(|yaw speed|) (0 → 0.043 rad at 3.5 rad/s) at curveMaxY·dt/1.75, about Spine2's forward axis (its owner rotation's X' = X cos r − Z sin r, Z' = Z cos r + X sin r). It turns Spine2 before `CamProp1` is read, so the camera rolls with it; the yaw speed is puppet `+0x268`.
  - Landing (`0x10077E10`): after more than 0.3 s in the air, coef = `Landing_Coef`(max(0, −vz)) (0..7 m/s → 0.1..1), and the hips' z gets `Arms_Landing_Hips(t)·coef` (0 → −0.40 at 0.125 s → +0.04 at 0.375 s → 0 at 0.5 s). The Hips bone is a root, so Spine2 and the camera move with it. `0x10076760` advances t by dt and ends it (t = coef = −1) past the hips curve's length [V]. Here "in the air" is vt+`0x180` (`0x1007A570`): no ground report in the DYN's last apply (`DYN_ReportGetI(dyn, 0, ground, field 206)` is 0), with no grace time; the air time `+0x734` adds dt while in the air and is cleared on the ground; the landing also needs the actor's `+0xC70` and the puppet's state flags (vt+`0x118`) without `0x20`.
  - **What reaches the camera and what doesn't** [V]. The IK (`0x10079530`) runs, in order: the hand IK (`0x10077BB0`, `SKL_LocalSet` on the arms); the crouch and landing hips (`0x10077E10`, `SKL_OwnerTranslationSet(Hips)`); the run roll and the strafe tilt (`0x10078E90`); the arm offsets (`0x10076760`); the pitch (and the shot recoil) on `CamProp1` with Spine2 following; the deep-water shoulders; the forearms' look-at (`0x10077610`, `LeftForeArm` `89B93A80` and `RightForeArm` `7257A1AA`, bones at `0x10322AD0`). `SKL_OwnerSet` stores a bone's local matrix against its parent's owner matrix (exe `0x71A050`), so a child follows its parent's later changes.
    - `0x10078E90` rolls Spine2 (the run roll), then reads `CamProp1`'s owner matrix, then applies the **strafe tilt** to Spine2 only: `+0x720` blends toward the body's local lateral speed (the measured velocity through `OBJ_VecGlobalToLocal`, x) at min(1, `m_IK_Straff_Blend` (6.5)·dt), and Spine2 turns about Y (forward) by clamp(`+0x720` / `m_IK_Straff_MaxSpeed` (2), ±1) · `m_IK_Straff_MaxAngle` (0.02 rad, × the weapon's factor `+0x2D0` / `+0x2D4`), when that exceeds 0.001.
    - `0x10076760` sums world offsets: the strafe offset (X · the same ratio · `m_IK_Straff_MaxOffset`, 0); the rotation lag (`+0x718` blends toward the yaw rate `+0x268` at min(1, `m_IK_Rotation_Blend` (10)·dt); X · clamp(`+0x718` / `m_IK_Rotation_MaxSpeed` (4.5), ±1) · `m_IK_Rotation_MaxOffset` (0.03, × the weapon's `+0x2C8` / `+0x2CC`)); the pitch-rate lag (`+0x71C` toward −`+0x26C`, along Z, same scale); the crouch curves `m_IK_CrouchingUp_CameraCurve` / `_Down_` (`+0x5A8` / `+0x5C0`, X Y Z, at the crouch clock `+0x72C`); `m_IK_Landing_CameraCurve` (`+0x5A0`, × the landing coef `+0x730`, at `+0x728`, which it advances and ends past `m_IK_Landing_HipsCurve`'s length); `m_IK_Jumping_CameraCurve` (`+0x588`, at `+0x724`). If there's any offset, or `+0x720` isn't 0, it moves Spine2 by the offset (in the object's frame) and **sets `CamProp1` back** to the matrix `0x10078E90` read. So the strafe tilt and every one of these "camera" curves move the arms, not the view.
    - What does reach the camera: the animation's pose of `CamProp1` (the action kit's, [formats/animation.md](formats/animation.md)); the hips (crouch, landing); the run roll; the view's pitch (`+0x6A0` × the view mode's blend `+0x6CC`: `0x1007A5C0` restarts it over 0.2 s when behaviour `0x34` sets mode 2 for an action with signal list 1009, and back; not a crouch blend) with its neck shift; and the shot recoil while a weapon (`+0x27C`) fires (`+0x75C`): the vertical kick adds to the pitch, the horizontal one (`m_IK_ShootRecoil_HorizontalOffsetCurve_Default` × the weapon's `+0x360` × `+0x754`) turns `CamProp1` about Z. `+0x754` follows `+0x74C` at min(1, 20·dt); `+0x74C` is a random −1..1 (the table at `0x10397CA0`, one draw per shot in three, `DAT_1035C010`'s LCG, jumps capped at 1), else 0. In the free-look state (`+0x6C4` = 1, [I]) `CamProp1` also turns by `+0x73C` / `+0x740`.
    - So strafing moves the view only through the animation (and the run roll when turning while running), and the animation is the walk's own: there are no strafe animations; the walk's tree only knows the speed, so strafing sways the view exactly as walking forward does [V: animation.md 5.5].
- **Shakes:** `0x100E31B0` / `0x100E34D0` play `Cam_Shk.ack` (`1B00167F`) actions on the camera: landing uses id 12 (`Pj_Fall`), channel 2, after more than 0.25 s in the air; hits 1–4 and 6, explosions 9 / 10. `0x100E31B0`(shake, channel, duration, unique) queues {shake, channel, `TIME_Get`, duration} on the actor's list `+0xC0C` (none when `unique` and one is on that channel; a duration of −2 is the action's own, `ACT_ActionDurationGet` through the camera, `0x10191ED0`); `0x100E34D0` drops the entries past their duration (`TIME_Elapsed`) and sets the first one's action on the camera's kit (`+0xB0`, CineCAM_mesh's MDF `0xF`: `ACT_CurSet` through `0x10191F80`, `0x10191FE0` without one) unless it already plays. **It moves no view** [V code and data]: the kit animates only CineCAM_mesh's own skeleton; the viewport takes the view object's matrix (`CAM_ViewMatrixSet` `0x64A4C0`, the camera's vt+`0x54` `0x10192140`: the `m_EmptyObject` copy linked to a camera bone, `0x10192030`, else the camera object), and `m_EmptyObject` is null; an action kit moves its object by the root motion only with its modifier flags `0x80000` / `0x200000` (`0x805DE0` → `0x7F56F0`), and CineCAM_mesh's `.aci` has `0x20025`. So nothing of a shake reaches the first-person view on PC; not mirrored (retail check: an explosion within 20 m shouldn't shake the view).

### The modes

The camera (`rabbids::CAM_PlayableActorCamera`, vtable `0x10335B18`; `rabbids/camera/cam_playable_actor_camera*.cpp`) has two modes, `+0x1E8` (the previous one `+0x1E4`): **1**, the first person, from the init, and **2**, the others, which `m_CamMode` (`+0xD4`) picks: 0 attached to the bone, 1 look-to-aim, 2 a local offset and angle, 3 a global one, 4 attached to an object, 5 the custom camera (`GPE_Camera.obj`). [V]

- **Requests**, one slot (`+0x278`, the last asked wins), taken by the view's next update: `0x101935F0(noBlend)` mode 1 (`+0x2A8` = noBlend); `0x10193630(m)` mode 2 with `m_CamMode` m (`+0x27C`); `0x10193610(params)` mode 2 with a parameter block (`0x100F46A0`: the mode, the two blend times, the focal, offset, angle, three flags, an object, actions, a matrix; copied to `+0x27C` by `0x10192EA0`). The current action's signals override them: list **9000** asks for a block with mode 0 (times 0 and −1, no focal), list **9001** for mode 1, without blend when `m_ThirdToFirstBlendTime` < 1e-7.
- **Who asks** [V]: the grab-bite's phase 4 (`0x100A20A0`), mode 2 attached to the bone for the kills (`0x20000C`, the jammer's `0x20001B`, a crawler's and the crouch area's) and for a crawler's grab whether it kills or not; the player's death (`0x100DD790`), mode 2 for the crunches and the deaths in a crouch, a fall and water (the puppet's action `0xEE`, `0xEF`, `0xF2`–`0xF8`, `0x13B`, `0x1AC`, 10; not for the plain deaths 2, 7, 9, 11, 12), before its death action; the player's paired actions' end (`0x100F9B20`), mode 1 for the generics `0x200003`, 4, 7, 8, `0x20000C`, `0x20001B`, `0x20000E`, `0x200049`, `0x20000D`; the multiplayer's dead update (`0x100DDCC0`, game flag bit 6) mode 1; and other behaviours not mirrored yet (`0x100D39D0`, `0x100F7460`, `0x100F8520`, `0x100FADD0`, `0x100FD740`, `0x101005B0`, `0x10103BB0`, `0x101614C0`, `0x101D6CF0`, `0x101E4BF0`, `0x10262D80`).
- **The switches.** To mode 2 (`0x101934B0`, or `0x10193060` with the block): the focal kept for the way back (`+0x23C` = `m_Focale_Current`), the mode's focal (`m_Attached_To_Bone_Focale`, `_Look_To_Aim_`, `_Local_Offset_`, `_Global_Offset_`, `_Attached_To_Object_`, `_CustomCam_`: all 0.8), a blend from the identity over `m_FirstToThirdBlendTime` by `m_FirstToThirdBlendFactor` (`0x10190A30`: `+0x3C` the time, `+0x38` = 1, `+0x40` the start matrix, `+0x80` the current focal, `+0x84` the target focal, `+0x88` the curve), `+0x2C` set (`0x10190A00`, whose change makes the views' manager `DAT_10395FE4` lay its viewports out again, `0x102DF440`), and the pads' rumble `m_Rumble_Decorpo` (`PA+0xB28`, `0x10194510`). Back to mode 1 (`0x10192FE0`): a blend toward the kept focal over `m_ThirdToFirstBlendTime` by `m_ThirdToFirstBlendFactor`.
- **The view** (`0x10194DE0`), after the requests: the view in the puppet's frame, `+0x164` = M · P⁻¹ for a first-person puppet (kind `+0x288` = 1; `0x1005F560`, `0x10012790`), or for a third-person one (kind 2) the mode's own view (offsets, the control's lag `+0x1F0` / `+0x1F4`, the object, the custom camera's skeleton) kept in `+0x1A4`. Then the change: with no blend left it completes (back in the first person, M = `+0x164` · P, `m_CamMode` 0, `+0x2C` cleared); while blending, `+0x40` is the first person's view (`+0x164` · P) toward mode 2, and `+0x1A4` · P back, and with a way-back time below 1e-7 `+0x40` and M swap.
- **The blend** (`0x10190AD0`): `+0x38` falls by dt / time (at once below 1e-7); the factor is the curve at 1 − `+0x38`; the rotation is the slerp from `+0x40` to M by the factor (`0x102FEFB0`, through quaternions), the position the lerp by the factor clamped to 0..1, the focal (`+0x28`) the lerp from `+0x80` to `+0x84` when both are positive.
- **What it does with the data** [V data, engine run]: `CineCAM_mesh.reflx` has both blend times **0** and both factor curves (`FirstToThirdBlendFactor.crv` `6D002411`, `ThirdToFirstBlendFactor.crv` `6D002412`) falling from 1 at 0 to **0 at 1** (1 − 3x² + 2x³). So a switch blends once, with the factor 0: the view is `+0x40` (the first person's own view, rebuilt from its quaternion; on the way back the swap puts the view there) and the focal stays where it started. **In the first person the modes change neither the view nor the field of view**: the grab's kill and the death keep the head frame and 60°. (With a blend time above 0 the blend would run backwards: from the mode's view to `+0x40`, then jump back; the data never does it.)
- **The death's flag** (`0x10191E10`, `+0xB4`, cleared by the reset): set by the death (`0x100DD790`) and by the first-person puppet's action signals of list 4001 (`0x10071D10`, each one that begins: set when its id isn't 0; none crosses in the grab's and the deaths' runs), cleared by `0x100E13A0` (an actor slot that also clears the killer and sets the HUD flags 6: the revival, [I] not traced). When it becomes set, unless game flag bit 6: the player manager's sound helper (`+0x11A4`, on `m_LoadingSoundBank` = `SND_Menu_Music_Loading.obj`, set by its init `0x102DD2B0`) plays item 10 of `Menu_KitFix.snk`, `Menu_Butt_Start_Campain.set`, and the music 0x29 starts (`0x102BBA80`, priority 4000; the game flow's `+0xA8` at 0x68 plays only the music 0x41).
- **The death's view**: the camera stays in the head frame, so the view is `CamProp1` as the death's action poses it. The plain death (`Die`, action 2, `FPS_DTH_W00_Hit`) falls: the eye goes from 1.60 m to 0.10 m in 1.5 s. A crunch (`CRUNCH_FINISH` 238, `FPS_GRBD_STD_Crunch`) holds the eye at about 1.54 m, 0.4 m forward over its 2.5 s, and its death action (`Die_Crunch`, 3) has one item without an animation, so the pose holds where the crunch left it. The zombie's side of the kill (`CRUNCH_FINISH` 432, `ZMB_GRB_STD_Death`) is authored round its `SnapBox1`, which moves 1.25 m behind its root while its body kneels at the root: the alignment puts `SnapBox1` on the player's feet, so the zombie dives past the standing view and feeds on the floor 1.2–1.6 m behind it (the authored scene of a player knocked onto its back; the first-person animation stays upright) [V data, engine run]. The camera's target interface (the actor's `+0x30`, vtable `0x103294F8`: vt+0 the puppet's head frame `vt+0x15C`, or the object's matrix without a puppet; vt+`0xC` the puppet of kind 0, the first-person one) never hands the camera the first-person puppet's third-person slave (`+0x2DC`, kind 2, made by its init `0x10072C50`), so no third-person death view follows. A second after the death (`PA+0xCAC`, `+0xCA8` = 1.0, counted down by the dead update `0x100DDCC0`), unless the game flow's `+0xA8` is 0x68, the AI manager's `+0x64` plays a random line by chance (`0x102A8290` → `0x10298830`; not mirrored). What follows is the game flow's (the Entity's `+0x18` gate, `0x10254C90`; the rebirth, `REBIRTH_Cine.wor`): not traced.
- Not mirrored [I] (deviations.md T45): the third person (kind 2: the modes' views, `0x101945F0`'s sphere cast, the custom camera), the music, the screen's water effect of the update (`0x10195AC0`: the camera below the puppet's water level `+0x294` or the actor's `+0x310`, `0x100E5130` / `0x100E5270`). The transition's decorpo rumble is queued.

### The views

**The cameras' classes** [V]. `rabbids::CAM_BaseCamera` (hash `0x53CAB952`, size `0x8C`, registration `0x10190EF0`, vtable `0x10335828`; `rabbids/camera/cam_base_camera.*`) holds `m_DisplayTarget` (`+0x24`: the screen whose views take it), `m_Focale_Current` (`+0x28`), `m_cameraContext` (`+0x2C`, the kind of camera: 0 the player's first person, 1 its third person, 2 a GamePad camera, 4, 5, 6 an application's on the TV), the target (`+0x30`, an entity's camera part), the zoom (`+0x34`) and the blend (`+0x38`..`+0x88`). Its update (`0x10190C40`, above) also serves the player's camera, whose class (`rabbids::CAM_PlayableActorCamera`) derives from it through `rabbids::CAM_CinematicCamera` (`m_TargetBone`, the CCTV mode, `m_EmptyObject`; [I] not mirrored). vt+`0x50` runs at the views' frame end (`0x10190910`: the target's vt+8, nothing for the playable actor's; the player's camera then the game manager's scanned objects, `0x10193660` → `0x10289BA0`, [I] not mirrored), vt+`0x54` gives the view object (`0x10190E60` its own; the player's `0x10192140`, `m_EmptyObject`'s copy when there's one) and vt+`0x58` sets the context (`0x10190A00`: a change lays the views out again; the player's `0x101944A0` then sets its modes). The level's cinematic cameras (`CineCam_Rebirth.obj`, `CineCAM_RTC_SafeHouse_M01_BOB.obj`) and the sniper application's (`DRC_AppSniper_Camera`, `m_DisplayTarget` 1) are plain `CAM_BaseCamera`s.

**The game player's camera slots** [V] (`+0x38`, `+0x3C`; `0x1019A7C0`): slot 0 the player's camera, slot 1 an application's (the sniper's `0x101D6CF0`, the nails' `0x10201E70`, others). Setting a slot turns the old camera's object's apply and render off (object vt+`0x6C`, vt+`0x74`) and the new one's on, then lays the views out. (The camera's own mesh doesn't draw for it: CineCAM_mesh's visual's header has no render bit, `0x63EBC0`.)

**The views manager** [V] (`rabbids::ViewportManager`, `Mng_Viewport.obj` in `_kit_fixe`, hash `0xB23E25B6`, registration `0x102E0D80`, constructor `0x102DF130`, the global `DAT_10395FE4`; `rabbids/managers/viewport_manager*.cpp`) keeps the engine's four views: view 0 the TV's (kind 0), view 2 the GamePad's main (kind 2), view 1 its picture in picture (kind 1), view 3 its second (kind 3); each {index, kind, camera, game player, rank}.
- **The layout** (`0x102DF440`), at each slot or context change, the GamePad screen flag's change (`0x1019A8E0`), an application's readiness (`0x101CF0B0`, which sets the manager's `+0x8C` 2), its init: the scales (main 1, picture in picture 0.28, second 1); unless `+0x8C` has 1, the screens' own cameras (`+0x7C`..`+0x88`, `0x102DF9E0`: [I] what sets them, a cinematic's, isn't mirrored) and the game players' (`0x102DFE30`: the first of state 1, then two of state 0, each `0x102DFD80`); the views left given their default (`0x102DFAE0`: view 0 mode 1, the others mode 0, no camera); the rectangles (`CAM_ViewRectSet`: the TV's and the main view full while the GamePad's pad index, io::Interface vt+`0x18`, is set, else centred at their scale; the picture in picture at 0.96 − 0.28, the second at 0); then the sound of the count of views with a camera (`Mng_Viewport.skm`'s `Mic_ModesDeJeu.smp`, its item count − 1, the microphone modes; the kit is asked for by ID 1 and its header's is 0, so nothing plays).
- **A game player's cameras** (`0x102DFD80`): slot 1's alone, on the TV with its `m_DisplayTarget` forced to 0, when its context is 4, 5 or 6; else slot 0's on its screen and slot 1's on its own when that differs (screen 1 for context 2). With the GamePad screen shown (`+0x26`) the main view's scale is 854 / 1280.
- **A camera on a screen** (`0x102DFBE0`), unless the screen has its own camera or its views are taken: screen 0 view 0; 1 views 2, 1 and 3; 2 view 2 when the player has its GamePad flag (`+0x25`). The display mode by the context: 2 (a GamePad camera) the main view 1 with the screen shown else 0, the picture in picture 5 with `+0x27` and the HUD's gauges else 0, the second 1 with the screen shown and the gauges else 0 (rank 1); 4 mode 6 (rank 2); a player of state 1 mode 3 (rank 3); 1 mode 7 (rank 4); else mode 2 (rank 5). The main view and the picture in picture take the camera (`0x102DFEE0`: a new one gives its focal) and the player (`0x102DFF90`: the player's main view, `+0x40`, is the one of the highest rank).
- **The display modes** (`0x102E0040`): the view's displays through `lynutils::DisplayInterface` (vt+`0x18` on the view's `+0x16C`: 0x100 the TV for kind 0, 0x200 the GamePad for kinds 1 and 2, 0x400 both in mode 6; modes 0 and 1 every display, −1; 2 adds 0x20, 3 0x10, 5 0x100000 (0x10 with the game flags' bit 6), 7 0x40; `1 << index`), its second word (vt+`0x1C`: mode 6 0x200000; 0x10000 / 0x20000 without the game manager's `0x10288CB0` / `0x10288C60`), on (vt+`0x40`), and its flags (`CAM_ViewFlagsSet`: mode 0 sets 0x80 and clears 0x800; the others the same for the TV with `+0x8C & 6` = 4 and the GamePad's without `+0x8C & 6`, the main view 0x800 / 0x80 with it and a GamePad, else clear 0x880).
- **Each frame** (vt+`0x1C`, `0x102E0A60`): each view's focal from its camera (above); with two views with a camera or more, `+0x68`'s apply on and the levels of detail's offset 1 (2 for three), else off and 0. **At the preparation's end** (event `0x1000000`, `0x102E0C10`): each view with a camera takes its view object's matrix (`CAM_ViewMatrixSet`), the camera's vt+`0x50` runs, SLib's listener of that index takes the view object (`slib::ai` vt+`0x118`), view 0's is the environment's (vt+`0x148`), and for a third-person puppet (`+0x288` 2) of the camera's target (view 2: view 0's camera's) the listener's position is its head's (vt+`0xF0`, vt+`0x110`).
- **The queries** the puppets' set-up asks (`0x100E47B0`): `0x102DF700(camera)`, 1 when a view has the camera with context 0, 2 when a view has another camera or this one of context 4 or other than 2 and 3; `0x102DF620(camera)`, the views that have it as `1 << index`.
- **On PC** [V]: the GamePad's pad index is −1 (`0xBA0A00`), so in single player view 0 has the player's camera (mode 2: the TV, `0x121`) and the GamePad's views stay unassigned. The sniper's opening puts its camera in slot 1 with context 6, so view 0 takes it in place of the player's camera and its focal is the TV's (× the FOV option: 0.25 · 0.885 · π/3 = 0.232 rad, 13.3°, at its first zoom); its close takes it out. [I] What the PC window shows of the views is the renderer's trace: the tools show the first view sent to the TV with a camera (`cam::windowView`, docs/deviations.md T82).

## The actor's behaviours

The actor (a `rabbids::Entity`) moves through **behaviours** that a **behaviour manager** schedules, which its **controller**'s machine starts from the input; each behaviour that commands submits a **move command**, resolved once a frame into the puppet's target [V, the addresses below].

**The frame** (`0x10251910`): vt+`0x48` (`0x100DB340`: the landing; the Entity's update, which starts by resetting the command; the breath; the running zoom; then the arms' behaviour `0x12` when `CanDo(0x12)`, `0x13` with channel `0x40`, `0x58` in deep water), vt+`0x4C` (`0x10253CB0`: the controller's tick `0x100F4380`, then the manager's update `0x1025DE30`), vt+`0x50` (`0x100DB2E0`, ending with `0x1025B300`: the command into the puppet's target). So what the controller starts is entered and first updated the same frame; what a template starts (rank 32, after the actor) the next.

**The move command** (actor `+0xC0`, `0x1000CBA0`; `rabbids/entity/entity_command.h`): a speed part (`+0`: −1 none, 0 zero, 1 a value, 2 a factor of the maximum speed, 3 an entity's), a target (`+0x10`: −1 / 0 stay, 1 go to `+0x14` within `+0x20` arriving at the speed part `+0x24`, 2 a relative move `+0x34`, 3 / 4 an object), `+0x50` / `+0x54`, the sight (`+0x58`: a direction or a point, its up `+0x74`, its exact byte `+0x80`), the look (`+0x8C`, exact `+0xB4`), `+0xC0` (the root motion's blend), `+0xC4`. A submit (`0x1025B880` → `0x10259C50`) merges part by part: a part of type −1 leaves the earlier one, the sight's and look's up and exact byte are always copied. The resolution (`0x1025B300`): the speeds become values against the maximum (`0x1025AA20`), a move or no target becomes a go-to from the actor's position (`0x1025A840`: a stay arrives at speed 0), the position is kept unless the puppet is already within the radius, the actor's offset from where the puppet was (`+0x188`) is taken off (for `+0x50` 0 or 2), the sight defaults to the actor's, the up to the actor's Z, the look to the puppet's current one (from the eye, `+0x5C`); the target gets the sight's exact byte (`+0x50`), not the look's.

**The controller's machine** (`0x100EC890`; the controller `0x1F8` bytes, vtable `0x1032AEEC`; `rabbids/player/player_controller.h`, `rabbids/state_machine.h`): a hierarchical machine. Each tick (`0x10014800`) sends event 2 to the active states, root first; a state tries its transitions in the order added; if one fires (a target that's already active does nothing), the states up to the common ancestor exit, the new ones enter down to the target's default leaf (its first child, repeatedly), and no state updates that tick; otherwise each active state updates, root to leaf, until one makes a transition (the explore's dispatch does).

| State | Parent | Enter / exit / update |
|---|---|---|
| 4 root, 6 (the initial leaf) | — / 4 | — |
| 7 ladder | 4 | enter `0x100EDA60`: takes `0x44`'s handle (`0x1025D940`) / releases it / update `0x100EDB40`: the ladder's input (Vault and ladders, Input and view on a ladder) |
| 8 locked | 4 | update `0x100EE2B0`: while the puppet has a command, the move and look input; else only the pad's raw input (the actor's `+0x864`, `+0x880`, `+0x894` keep their values) |
| `0xB` explore | 4 | enter `0x100ED1D0`, exit `0x100ED260` (the accel scale back to 1), update `0x100ED280`: the move input (and the U-turn's behaviour `0x2F`), the look input, the event (6 walk, 7 run, 8 idle, 9 crouch-in: Movement, Behaviours), then the stamina's refill `0x3C` when it may |
| `0xC` idle, `0xD` slowing | `0xB`, `0xC` | — |
| `0xE` stopped | `0xC` | enter `0x100EE540`: stand-still `0x1B` started |
| `0xF` walk | `0xB` | enter and update `0x100EE020`: the walk `0x18` (re)started when there's none or it ended |
| `0x10` run | `0xB` | update `0x100EE100`: the run `0x2D` started the tick after the event, not again after it ran out of stamina (done) |
| `0x11` crouch-in | `0xB` | update `0x100ED620`: CrouchIn `0x45` started the same way |
| 9 (`+0x1010` mode), `0xA` fall | 4 | behaviours `0x19`, `0x29` |

Transitions on the tick: 4 → 6 without a pad, 6 → `0xB` with one, `0xB` / 8 → 7 while `0x44` runs and back, **`0xB` → 8 when neither the walk nor the U-turn may start (`CanDo(0x18, force)`, `CanDo(0x2F, force)`), 8 → `0xB` when one may** (any pending or running behaviour of priority 5 that blocks channel 2: the interactions), `0xD` → `0xE` once stopped (`0x100ED7E0`: the speed, the yaw rate and the pitch rate `+0x26C` at most 1e-4), `0xB` → 9 / `0xA` and back; on the explore's events: `0xB` → `0xC` (8), `0xF` (6), `0x11` (9), `0x10` (7). Leaving a sub-state releases its handle (`0x100EDAE0`); it never stops the behaviour. A fresh controller takes two ticks to explore (6 → `0xB` lands on `0xD`, then `0xD` → `0xE`), so the first input is read on the third frame after the spawn.

**The manager** (actor `+0x320`, `0x1025D480`; `rabbids/behaviours/behaviour_manager.h`): a channel mask (`0xBF`, the actor's vt+`0x104`) and four lists: pending, running, suspended, ended. A record holds the behaviour, its flags (1 pending, 2 running, 4 ended; `0x10` done, `0x20` failed, `0x40` aborted; `0x100` asked to stop, `0x200` killed, `0x400` resumed, `0x800` resumable) and the handles that hold it. Two behaviours conflict when one's channels meet the other's blocked channels. **CanDo** (`0x1025DA60`): the channels are in the mask, every conflicting pending or running behaviour has a lower priority (or the same, forced), every conflicting suspended resumable one a lower one. **Starting** (`0x10253F60` directly, `0x10253DA0` resumably: the table's factory makes the behaviour) schedules a pending record and decides at once (`0x1025D880`) against every pending, running and suspended conflicting record: a resumable newcomer takes the others' resumption away; a lower-priority one is killed, an equal running one asked to stop, a higher one kills the newcomer. **The update** (`0x1025DE30`), four passes: the ended records nothing holds are deleted; a suspended resumable one goes back to pending when it may; each running one updates (killed: reason 3), and a non-zero result ends it (the flags first, then its stop, `vt+0x18`, whose base calls its exit with "aborted" for 3; aborted and resumable: suspended); each pending one waits while a running one conflicts, else **enters and updates once in the same pass**. Its update gets "abort" while asked to stop, and returns 0 running, 1 done, 2 failed, 3 aborted.

**The player's behaviours** (the table `0x1000CF80`, 53 ids; prio / channels / blocked):

| Id | What | Prio, ch, bl | Enter / update / exit |
|---|---|---|---|
| `0x12` | arms: asks for 38 above 0.05 m/s on the ground, else 39; 211 / 210 while Crouched runs in a crouch area; not over 48, nor again while it plays (b1 set) | 1, `0x11`, `0x10` | — / `0x1000E8A0` / `0x1000E720`: its action stopped |
| `0x18` | walk: the move (× `m_Crouch_SpeedFactor` while Crouched runs), the turn, the first move's foley and the crouched breath; until displaced | 3, 3, 2 | `0x100F7DF0` / `0x10100CC0` / `0x100F9930` |
| `0x1B` | stand still: stay; done once there | 3, 1, 2 | — / `0x10104110` / — |
| `0x2D` | run: the running gait and the rush (generic `0x2002E` → 44, then `0x2002F` → 53), the move and the drain; failed when the gait changes, done when the stamina is low | 3, `0x13`, `0x92` | `0x100F7FD0` / `0x101027A0` / `0x100F9F30`: the walking gait back |
| `0x3C` | the stamina's refill | 0, `0x81`, `0x80` | — / `0x101040D0` / — |
| `0x34` | an interaction (Interactions) | 5, `0x13`, `0x32` | `0x100F8520` / `0x101049C0` / `0x100FA480` |
| `0x45` / `0x46` | CrouchIn / Crouched (Crouch) | 5, `0x13`, `0x32` / 3, 1, 0 | `0x100F70D0` / `0x100FDB70` / stop `0x100F93D0`; `0x100F7070` / `0x100FDAA0` / `0x100F92D0` |
| `0x4B` | the vault (Vault and ladders) | 5, `0x13`, `0x32` | `0x100F6EF0` / `0x100FC960` / `0x100F9100` |
| `0x49` | the slide (Slide under) | 5, `0x13`, `0x32` | `0x100F8230` / `0x10103170` / `0x100FA2F0` |
| `0x44` | the ladder (Vault and ladders) | 5, `0x13`, `0x32` | `0x100F6D30` / `0x100FB490` / `0x100F8FA0` |
| `0x4C` | a commode's push (Commodes) | 5, `0x13`, `0x12` | `0x100F7E80` / `0x10101A60` / `0x100F9E30` |
| `0x48` | after RaiseWeapon(true): holds the arms' channel until 30 Weapon_TakeOut ends; ignores abort | 3, `0x11`, `0x10` | `0x100F6D20` / `0x100FB390` / stop `0x100F8F40` |
| `0x3D` | a zombie's grab: a paired action (its first-person generic action played with the zombie's, the player turned to face it; [gameplay/zombies.md](gameplay/zombies.md) 4.4) | 5, `0x12`, `0x12` | `0x100F7E40` / `0x10101880` / `0x100F9B20` |

So the walk outlives the walk state (it stops when `0x1B` displaces it once stopped), the run starts a tick after the run event, an interaction suspends a walk or run (resumed when it ends) and sends the controller to state 8 while it's pending or running, and Crouched runs beside the walk and the arms. Timelines from the press of E (frame N; the template runs after the actor): a crouch area's `0x34` enters and runs at N+1 and ends at N+2 (its second update: no generic action to wait for); the explore is back at N+3 (on `0xD`); standing still, `0xD` → `0xE` at N+4; the explore dispatches 9 at N+5 and `0x11` starts CrouchIn at N+6; when CrouchIn arrives its stop starts Crouched in the same pass. A vault's `0x4B` enters at N+1, the controller stays in 8 until it ends, and the suspended walk or run resumes the frame after.

## Interactions

E (INTERACTPRIMARY, action 10) uses the **interactive template** the manager selected; a template is a gamecode AI on a level object (`rabbids::InteractiveTemplate`, `0x10161ED0`, size `0xD0`: the crouch areas, the low obstacles, doors' callbacks, ladders' callbacks and the others) [V].

- **The manager** (`rabbids::InteractiveObjectsManager`, `Mng_InteractiveObjects.obj` in the kit world `_kit_interne`, registration `0x102B69D0`): the world's own AI modifier `rabbids::AIManager` (`_kit_interne`'s `.mdf`, applied before the objects, `0x601010` → `0x6A21D0`) runs it every frame (its vt+`0x4C`, `0x102B5630`, at the AI manager's `+0x7C`). A template registers itself on its first update (`0x10161300`).
- **Selection** (`0x102B5630`), per player, while the actor may select (`0x100DD070`: no DRC app 7, behaviours `0x3D` / `0x43` not running, `+0xF60` interactions allowed, no current interaction): the player point P is the eye projected onto the actor's vertical axis through its position (`0x10300F50`); for each enabled template (`+0xA1`, the object's ControlApply events turn it on and off) whose object hasn't custom bit `0x10`: its per-player refresh (vt+`0xBC`), CanInteract (vt+`0xC0`: alive, not its own current interaction, not deep in water), `|T − P|` ≤ range (vt+`0x7C`), the 2D angle between its direction (vt+`0x6C`) and P − T within half its cone (vt+`0x80`), the sight within the allowed yaw (vt+`0x84`) then pitch (vt+`0x88`; with none, one 3D angle), a ray from P to T with query mask 1 that ignores the puppet and the template's objects hits nothing (vt+`0xEC`), its last test (vt+`0xF0`). Candidates group the templates of one object at one point (within 0.01 m); each scores `Distance(dist / range) + AllowedAngle(allowed) × Angle(angle / allowed)` (`m_CurveCoef_*` of `Mng_InteractiveObjects.reflx`), and the best above 0 is picked (`0x102B4E10`): the previous selection's templates are deselected and hide their prompt, the new ones selected (vt+`0x54`) and shown (vt+`0x58`). Without a candidate (`0x102B5170`) the selection empties and the prompt hides.
- **The prompt** (vt+`0x58`): the template's `rabbids::StringStruct` (owner `InteractiveText.obj`, text rank 0, line rank: 27 the crouch areas' "CROUCH IN", 16 / 26 the obstacles' JumpOver / ClimbOver texts, 15 the slide areas' "SLIDE UNDER", the ladders' callbacks "USE LADDER") read through `TeXTs::DialogSDK` (`0x10010D10`): the owner's text modifier (class 8, `OBJ_MDFGet(object, 8, 0)`), its `.txd` (line entries by rank) and `.oli` (the line's text per language, English first) [V code; the files' layouts read off the data, [engine.md](engine.md) `src/engine/data/txt`], and its action's icon (`0x1012F200`: the group of the controller's pad table that holds the action, type 1's `m_PadMapping_Xbox360Pad` in the campaign) for the game manager's HUD's active text (`0x1012E530`). A missing line reads "MISSING OASIS ID". The HUD is a FIRe (Flash) movie, HUD.feu: E's prompts (icon 5) are its cross HUD's bottom slot, a key cap with the key's name (E) and the text under it, Q's (a commode's PUSH, icon 4) its right one; a callback's text marked as a message (its `.txd` entry's `mu16_User0`, `0x10010C50`: "Locked Door", "Need Lockpick"…) shows alone, without a button (icon 10, [formats/fire.md](formats/fire.md) 7.4); the HUD's update sends the slots the frame after a change ([formats/fire.md](formats/fire.md) 7), and the engine's FIRe draws them over the frame (8.6).
- **The press** (vt+`0xD0`, `0x101614C0`, from the template's own update, rank 32, after the actor): every frame there's a user: a 2 s lock-out after a use; in press mode 0 (the crouch areas, the obstacles), the frame the action key goes down while held, the use starts (`0x10161CC0` → vt+`0xC4` `0x10161CE0`: the actor's `StartInteraction`, the template in use).
- **`StartInteraction`** (`0x100E0190`), by the template's type (`+0x30`): 4 an `ObstacleLow` → behaviour `0x4B` on its AI; 3 a `SlideArea` → `0x49`; 1 a ladder's callback → `0x44` with the ladder (`0x100D8E20`: the object's AI of class `rabbids::Ladder`) when its top callback is "unfolded" (`0x100E0730`), else `0x34` (a type 3's top, whose use unfolds it); 5 a door lock's callback → `0x4C` with the door's first commode (`0x100DF3C0` on the template's object's `rabbids::Door`; Commodes); 6 a zombie's finishing blow → `0x53` with the template (`0x100D87F0`, `0x100E2770`; [gameplay/melee.md](gameplay/melee.md) 6); 7, 8 others; the default (2, the crouch areas) → `0x34`, or `0x35` with the template's vt+`0xE8` (doors' callbacks); all started directly, the handle kept at `+0xE44` and the template at `+0xE40`. The current interaction (`0x100E00D0`) is the template while that behaviour hasn't ended for good; then the handle is let go.
- **Behaviour `0x34`** (`0x100F8520` / `0x101049C0` / `0x100FA480`; the walk-in, the third-person view and the world modifier, which the crouch areas don't use, aren't described here): enter: the template's objects off the puppet's collision (`0x10272350`), 38 (211 already in a crouch area), `+0xF60` = `m_CanUseInteractiveTemp`; first update: the template used (vt+`0xC8`: a crouch area marks the actor in it, `+0xC90` and `+0xC98`), 210 (39 outside an area), its generic action asked for (vt+`0xB0`; −1 for a crouch area, which maps to nothing); later updates: done when that generic action is no longer asked for or has played (`0x102734D0`: at once for −1), the view mode 2 while signal list 1009 is crossed, the walk's command in signal list 6005; exit: the template's use over (vt+`0xCC`), the collision back, interactions allowed.

## Crouch

**There's no crouch key.** Designers place crouch areas, and the player crouches through them with E [V; research `0x10179BB0` etc.]:

- **Data:** `PFB_GPE_CrouchArea*.obj` = `.ai` → `rabbids::CrouchArea` (registration `0x10179DC0`, size `0x148`) + `.zde` boxes (ID 0 the crouch volume; ID `0xF` for `m_InteractionOnlyInZDE`) + a `.mtn`. All 87 but one (in the Nursery: 70° / 10°) have range 1.75, cone 180, allowed angle 55, allowed vertical angle 90, prompt rank 27 "CROUCH IN". Its init (`0x10179BB0`): type 2, enabled; the frame is its object's turned by π about Z; the anchor = T + 0.9·Z − 0.03·Y' (Y' = −Y): approached from behind its object's Y axis. CanInteract (`0x10179910`) refuses while the actor is already in an area (`+0xC90`) and, with `m_InteractionOnlyInZDE`, outside zone `0xF`; Use (`0x10179B50`) locks the user and sets `+0xC90` = `+0xC98` = the area.
- **The sequence** (The actor's behaviours, timelines): E → `0x34` (two updates; it marks the actor in the area) → the explore's event 9 → **CrouchIn** `0x45` (`0x100F70D0` / `0x100FDB70` / stop `0x100F93D0`): it requests the crouch (puppet vt+`0x168`), lowers the weapon at 1.5 (52 `Weapon_StandToCrouch` in an area), plays `PC_Fol_Crouch` (74) and the voice's `ONO_EFF_CROUCH` (14); each update commands a go-to the point P = anchor − 0.9·Z + 0.1·f (f = the crawl direction, the area's object Y; within 1e-4, cruising at the maximum, 3 m/s, arriving at the current speed's share of it), the body toward f (not at once: the sight steering's rates) with the area's up, the view pitching toward 3 m ahead of the anchor at most π rad/s; it arrives within 0.2 × that share of P (or past it: `0x102564B0`), snaps the actor's sight when more than 1° off, starts the puppet's headroom test (vt+`0x170`) and is done; after 1 s without arriving it fails. Its stop: done → **Crouched** `0x46`; failed or aborted → the stand-up requested, out of the area, and (failed only) the weapon raised (known-bugs.md). Crouched (`0x100F7070` / `0x100FDAA0` / `0x100F92D0`; prio 3, beside the walk and the arms): the weapon disabled (`+0xDE8` bit 4); each update finds the crouch area whose volume holds the actor (`+0xC98`, `0x101060B0`, the nearest); once the puppet's headroom test passes it requests the stand-up and is done; its exit: out of the area, `PC_Fol_Crouch`, the weapon raised (30 `Weapon_TakeOut` with `0x48`).
- **Walking crouched:** the walk's move × `m_Crouch_SpeedFactor` (0.5: 1.5 m/s) while Crouched runs; the explore never runs (no event 7); the maximum speed stays NORMAL (no CRAWLING mode for the player); the arms' behaviour plays 210 `Crouch_Wait` / 211 `Crouch_Move` (weights `ratio(speed, 0.2, max × 0.5)`); the first move plays the crouched breath (voice 15) until the speed drops to 1e-4.
- **The puppet's mechanics** (`0x10077E10` in the IK, before the pitch; `rabbids/player/human_puppet_fps_crouch.cpp`): `+0x6D0` requested, `+0x6D1` applied, `+0x6D2` can stand, `+0x6D3` stand test, `+0x72C` the clock t (advanced in `0x10076760`, after the hips: frozen standing without "can stand"):

  ```
  c = 0.35f + 0.05f = 0.4 (the head sphere's radius + 0.05)
  requested == applied: crouched with the stand test on: can stand = !blocked (0 with the action's custom flag 0x100)
  switch to crouch: t = 0, or (1 − t / MaxX(Up_Z)) · MaxX(Down_Z) from an unfinished stand-up
  switch to stand: only when !blocked: the head and torso spheres (ZDM 1, 2) on; t = 0 or the mirrored point
                   (MaxX(Down_Z) = 0.7); blocked: stays crouched, tested again every frame
  standing, stand test and can stand: hips += Up_Hips(t); the spheres' centres lerp from (0,0,c) to their
               own by f = clamp(2t, 0, 1); the test ends at 2t >= 1
  crouched:    hips += Down_Hips(t); the spheres lerp to (0,0,c) and are off (flag 2) once 2t > 1
  (the hips curves only with FUN_10075D00: no signal list 6009, no custom flag 0x40, not action 267)
  blocked = a sphere of the head's radius swept from 0.4 m over the feet to the head's centre (1.4 m),
            query mask 2, the puppet ignored, world 0, one hit: a hit before 0.9 m
  hips -> SKL_OwnerTranslationGet / Set(Hips 0xDED10611): the upper body and CamProp1 follow
  ```

  Down_Hips_Z: −0.003 → −0.19 (0.1 s) → −0.41 (0.2) → −0.62 (0.3) → −0.76 (0.4) → **−0.80143** (≥ 0.5 s); Up_Hips_Z: −0.79963 → 0 at 0.375 s, +0.010 at 0.4 s. **Crouched eye 1.6000 − 0.80143 = 0.7986 m** (0.2 m behind the feet); collider: the feet sphere only (0.80 m). Standing up needs the ceiling more than 0.4 + 0.9 + 0.35 = 1.65 m above the feet. The `_Camera` curves move the arms (Spine2), never the view (Camera, IK). `+0x6CC` is the view mode's blend, not a crouch blend.
- **Safe House:** no crouch area in the room (`MSafeHouseRo_Topo_LD`); in the subway states two face each other 2.61 m apart (A at (−3.85, 18.268, 55.511), B at (−1.24, …)), a crawl under a 1.21 m ceiling.
- **In the engine** (`zd_player --interact`; regress.sh's `player_crawl`, from (−5.2, 18.268, 55.6) facing +X, 1.35 m before area A): the prompt from frame 2 (the template registers on its first update, the manager selects on the next); E at frame 31: `0x34` pending at 31, running at 32 (the controller in 8), ended at 33; the explore at 34 (`0xD`), `0xE` at 35, the crouch-in state at 36, CrouchIn at 37 (N+6). It walks to P at up to 3 m/s while the hips go down and arrives at frame 70 (Crouched, from its stop), the eye 0.7983 m over the feet (the curves' 0.7986 on `Crouch_Wait`'s pose). Walking crouched: 1.5 m/s, the eye 0.772–0.828 m; the head and torso spheres are off, so it passes under the 1.21 m ceiling. Past the tunnel the headroom test passes at x ≈ −0.87 (frame 394): Crouched ends, the stand-up's hips bring the eye to 1.59 m in 0.33 s, and the walk is back to 3 m/s.

## Slide under

- **Data** [V]: `rabbids::SlideArea` (registration `0x1017C0F0`, hash `0xAE0C2B0A`, size `0x150`, base `InteractiveTemplate`, type 3), `PFB_GPE_SlideArea*.obj`, 31 in the game: `m_AllowedAngle` (`+0xD0`), `m_AllowedVerticalAngle` (`+0xD4`), `m_Range` (`+0xD8`), `m_Angle` (`+0xDC`), `m_InteractionWidth` (`+0xE0`), `m_InteractionOnlyInZDE` (`+0xE4`), `m_Text` (`+0xE8`, text rank 15 "SLIDE UNDER"). In the Safe House room's `MSafeHouseRo_Topo_LD` three: `PFB_GPE_SlideArea($DAD)_0` under the road barrier's grid at (−74.6, 0.361, 57.96) (width 0.47, range 1.75, angles 60 / 60, zone-only set but no zone), `($DAD)` at (−47.878, −4.169, 58.207) and `_M16` (no text); two more in `SafeHouse_Common` and two in the subway's `MSafeHouse_Topo_LD`.
- **The frame** (vt+`0xBC` `0x1017B880` → `0x1017B8B0`, per player): Y the object's horizontal sight, turned by π when the player is behind it (so it points to the player's side), Z up, X = Y × Z; the point T + 0.25·Y + X·lat (lat the player's offset along X, within ±max(W − 0.6, 0)), raised by 0.6 × (the eye − the feet). Within 1 m (2D) the cone (`m_Angle`) and the allowed angle widen by (1 − d²)·100·f and (1 − d²)·30·f degrees, f = π/2 − |the angle from Y to the player's back| (at least 0; the cone at most 180). Without a player: the object's frame turned by π, T + 0.6·Z (the reset `0x1017BF10`, which also enables it and finds the zone `0xF`). CanInteract (`0x1017B590`): the base's; then outside a zone-only area the first-person puppet within W + 0.1 of the object across X. The point's height (vt+`0x60`) is 0.6, the approach ratio (vt+`0x64`) −1, the generic action (vt+`0xB0`) `0x100000A`.
- **Behaviour `0x49`** (vtable `0x1031A6FC`, made by `0x100D88D0`; `0x100F8230` / `0x10103170` / exit `0x100FA2F0`; prio 5, channels `0x13`, blocked `0x32`): enter: the weapon lowered (1.5), the look kept. **State 0**: f = −Y (through the area), the stand point P = the point − 0.6·Z + Y (1 m out), the look toward 6 m beyond the area's object (from the eye), slerped from the kept one by the lowering (0 while asked, its ratio while it plays, 1 after); the command: to P within 1e-4, arriving at the current speed's share of the maximum, cruising at the maximum, facing f (not at once) with the frame's up. Arrived (on the path within 0.2 × the share and facing f within 0.2 rad, or within 1e-3 standing) with the lowering asked for, done or past 0.7: the sight snapped when more than 1° off, the generic action `0x100000A` → 349 `Interaction_SlideUnder` (`FPS_CLMB_W00_SlideUnder`, 1.667 s; item custom flags `0x7000`: the magic box's direction, speed and turn, gravity on, 1.963 m forward and 0.12 m right), the area used, the head sphere off. **State 1**: the view's pitch back to the body's at π/2 rad/s; done once 349 has played. Exit: the use over, the head sphere on, the weapon raised.
- **In the engine** (`rabbids/gpe/slide_area.cpp`, `behaviour_slide.cpp`; regress.sh's `player_slide`, from (−74.6, −1.0) facing +Y): the prompt from frame 2, E at 31, 349 from frame 45 to 146; the feet follow the magic box within 0.8 mm (1.963 m forward), the eye down to 0.77 m, under the grid to y 1.231; from the north side the same the other way (to y −0.458).

## Vault and ladders

- **Data** [V]: `rabbids::ObstacleLow` (registration `0x1016B360`, size `0x160`; type 4), 279 in the game. Fields: `m_InteractionAngleFromSight` (rad), `m_InteractionLength` (setback), `m_InteractionWidth`, `m_Range` (1.75), `m_InteractionAnimation`: `0x1000004` (118) → action `0xE8` `Interaction_JumpOver` (`FPS_CLMB_W00_Over`, 1.333 s), prompt "CROSS OVER"; `0x1000005` (159) / `0x100001D` (2, in zones) → `0xE9` `Interaction_ClimbOver` (`FPS_CLMB_W01_1m`, 1.0 s), "CLIMB ON"; `m_Interaction2Sides`, `m_InteractionOnlyInZDE`. CanInteract (`0x1016A9D0`): the base's; outside a zone (`m_InteractionOnlyInZDE`), ClimbOver (`0x1000005` only) is refused with the puppet's feet more than 0.5 m above the object's origin, and any with the player more than W + 0.1 to the side of its frame. **No heights or probes.**
- **The frame** (vt+`0xBC` → `0x1016AD60`, per player before the manager's tests): Y the object's horizontal sight turned by the angle, flipped to the player's side when two-sided; lat = clamp(X · (P − T), ±max(W − 0.6, 0)); the point = T + Y·Len + X·lat, raised by 0.8 × (the cached eye − the feet); cone 60°, or 160° when the half-width is 0; allowed angle 60, vertical 80.
- **Behaviour `0x4B`** (`0x100F6EF0` / `0x100FC960` / exit `0x100F9100`; `rabbids/behaviours/player/behaviour_obstacle.cpp`): enter: the weapon lowered at 1.5 (49 `Weapon_TakeIn`, 0.289 s), the landing reactions off (`+0xC70`), the puppet's sight and look kept. **State 0**, the walk-in: S = the point brought down to the object, + 0.5·Y (facing d = −Y); the sight and look slerp from the kept ones toward d by 1.25 × the lowering's ratio (0 while the lowering is asked for, 1 without one); the command: go to S within 1e-4 at 1 × the maximum (cruise and arrival), the sight exact with the frame's up; arrived within 0.2 m of S (or past it) with the weapon down (or past 0.9 of the lowering): **the generic action** (b2 set: `0x1025BF90(anim, 0, 1)`), the obstacle locked to the player, its own object off the puppet's collision (`DYN_UnColAdd`; the Safe House obstacles have no `.coi`, so nothing), the head sphere off, the rumble (`m_Rumble_ClimbObstacle`, queued by `PadRumble`). For `0x100001D` the steering's `+0x23D` is set every frame of the walk-in (no gravity). **State 1**: the yaw input returns after 20 % of the action (× max(ratio − 0.2, 0) · 1.25), the head sphere back on past 0.76; in signal list 6005 (the action's last part) the move input commands a move; done once the action has played. Exit: the use over, the collision back, the head sphere on, the weapon raised (30, with `0x48`), the landing reactions still off (the next landing turns them back on). No sound of its own: the action's signals play them.
- **Root motion** (the puppet, `rabbids/puppet/steering.cpp`, `puppet_actions.cpp`) [V]: the action's item custom flags (vt+`0x118`, `0x10271EC0`; kept after the action ends while b2 is set) are `0xE000` for JumpOver, `0xF000` for ClimbOver. After the max-speed clamp, `0x10280320`: mb = the node's magic-box move this frame (vt+`0x11C`, `0x10271FE0`: `ACT_CurMBMoveGet` while the node plays an unfinished action, else kept with b2 or zero; through `OBJ_VecLocalToGlobal`), over dt; with `0x2000` its horizontal direction, `0x4000` its horizontal speed (blended with the steering's by the command's `+0xC0`, 0 here), `0x8000` its vertical speed; then `0x1027FB50` with flag `0x8000` (the first special state) skips the ground snap and the vertical speed kept and turns gravity off, the feet sphere staying on. With `0x1000` (ClimbOver) the sight steering takes the magic box's turn (`ACT_CurMBRotGet`), none for ClimbOver, so the body keeps its yaw. The steering itself has no command during the action (b1 isn't set and 6005 isn't live: the speed decays), so the body moves by the magic box alone, a frame after the node's move. The DYN collides as usual.
- **Ladders** [V] (`rabbids::Ladder`, hash `0x56D75758`, size `0x688`, registration `0x101757B0`, an `AIBasic`; 37 in the game): `m_LadderBarDistance` (0.3), `m_LadderBarOffset`, `m_LadderBarCount`, `m_LadderType` and two embedded `rabbids::InteractiveCallback` (registration `0x1015E4D0`, size `0x270`, type 1; a general template: its point is a base position + `m_PositionGlobal` + `m_Position` through the object (`0x1015D790`), its direction a base one turned by `m_Direction`, its range, angles, zone (`m_ZoneInteraction`, the manager's aim box), button (`m_Button` 0: E) and text are data, and its owner hooks delegates). The reset (`0x10175410`) makes the **bottom** frame (the object's turned by π, 1 m up: the callback `m_LadderDownCallback`, its point T + Z, facing −Y) and the **top** one (raised h along Z: 5, 7, 9, 5, 3, 4 m for types 0 to 5; `m_LadderUpCallback`, facing +Y), both 1 m high (vt+`0x60`); type 3 (`4mx3_UpOnly`) starts with its bottom disabled and not "unfolded" (the top's `m_Reach_Position`), unfolded by its top's use (`0x101751A0`: its two parts slide down, `0x10174E60`). Rungs: h(k) = k · 0.3 + offset above the origin along Z.
- **Behaviour `0x44`** (vtable `0x1031AC1C`, made by `0x100D8610`; `0x100F6D30` / `0x100FB490` / exit `0x100F8FA0`; the controller's state 7 while it runs): enter: the weapon lowered (1.3), the ladder's object off the puppet's collision, the actor on the ladder (`+0xC8C`), the landing reactions off. **State 0**: the walk to 0.5 m out from the callback's point (at floor height, facing it, the look slerped toward it by the lowering), failing after 1 s; within 0.316 m (the actor's object) with the weapon down: 310 `Ladder_ClimbUp_Enter` from the bottom, 321 `ClimbDown_Enter` from the top, the actor following the puppet exactly (`+0x1A4` = 2: `0x1025B140` copies its position and axes, `0x1025B300` pushes no command), every DYN sphere off (`0x102723F0(−1)`, `DYN_ZDMTypeGet`) and the steering's `+0x1AC` bit 2: `0x1027FB50` switches the DYN's apply off (`MDF_ControlApplySet`) and moves the object by the velocity, which the actions' magic boxes give (item custom flags `0xF010`). The enter pulls the `SnapBox1` bone (`0x9BD6CFAB`, `0x10273E90`) onto the first rung (1 from the bottom, count − 7 from the top) over its first half (position lerped, rotation slerped by 2 × its ratio), the body placed through the puppet's vt+`0xD8` (`0x1007A850` → `0x10275080`: sight and banking, a move from the old position, the target; the steering's reset `0x10282410`); its end plays 311 (or 313) and the free look (view mode 1). **State 1**: after each step's action (311–314, 317–320, 324–326) the body is placed so that `SnapBox1` sits on the nearest rung (its 3D distance from the origin in rungs, rounded half away from zero); the move stick's forward (`+0xC74`) plays the next action up (311 ⇄ 312…) or down (313 ⇄ 314…), at rung count − 7 going up the exit 315 / 316 (327 from the watch-over), at rung 1 going down 322 / 323 with the spheres and the DYN back; standing at the top, looking up past 0.3 rad peeks over (324 / 325), looking down or centring ends it (326). The free look's target: the body's sight turned by the look offsets (`+0xC80`). **State 2**: done once the exit has played. Exit: the weapon raised, the free look off, the DYN and spheres back, the collision back, off the ladder.
- **Input and view on a ladder** (the controller's state 7, `0x100EDA60` / `0x100EDB40`): the move stick with a 0.2 dead zone per axis (`+0xC74`); the look offsets: the mouse accumulated at 1/6000 a count (`+0x198` / `+0x19C`, ±1, kept between ladders), plus the pad's stick, normalised beyond 1, through `m_ViewTweaks[0]`'s `ladder_Climb{Up,Down}_Input_Offset_{Hor,Ver}` (up: ±0.3 rad of yaw, −0.5 to +0.4 of pitch; down: ±0.3, −0.054 to 0.6), climbing down while the action is one of 313, 314, 317–323. In view mode 1 the look update (`0x1007AEC0`) takes the look's pitch unclamped and the yaw from the look's horizontal part to the sight (`+0x6C0`); the IK's free look (`0x10076760`) blends `+0x73C` / `+0x740` toward them at `m_IK_Rotation_Blend` (10)·dt and turns CamProp1's owner matrix: by the yaw half about the object's Z and half about its own (slerped at 0.5, `0x102FEFB0`), then by the pitch about its own X; the arms don't follow. The standard pitch fades out (× (1 − the mode's blend)).
- **In the engine** (`rabbids/gpe/ladder.cpp`, `interactive_callback.cpp`, `behaviour_ladder.cpp`; regress.sh's `player_ladder` and `player_ladder_down`, the supermarket's `GPE_Ladder_4m` in `M02_SupermarketEXTtoSupermarketSAS1`: type 0, 13 bars, offset −0.095, at (−28.25, 106.665, 0), Y +X): from (−29.03, 106.65) facing it, the prompt from frame 2, E at 31, the lowering action 49 runs before 310 (`0x100FB490` / `0x100E6D30`), the rungs at 0.205 … 1.705 m (feet), the exit 315 from rung 6 to the top floor at z 4.000 (h(6) + 2.2965 = 4.0015), done at frame 287; from the top (yaw 180) 321 (2.33 s) to rung 6, then S: 313 / 314 down to rung 1 and 322 to the floor. The view on the first rung looks 53.7° up the ladder; the mouse right turns it 23° right (the offset's 0.3 rad), up raises it to 70°, down and left lower it to 33° up. In the Safe House states: `GPE_Ladder_4m($DAD)` and `GPE_Ladder_def_trap_4m` (type 0) in `MSafeHouse_Topo_LD`, `GPE_Ladder_6m` in the SAS2 and SAS3 topologies. The type 3 top interaction now slides both `m_LadderParts` at 9 m/s and plays sound item 0 at the second part, as `0x10174E60` / `0x101751A0` do; the save record and trigger remain unmirrored (deviations.md T24).
- **Safe House:** 20 ObstacleLow in the room (all JumpOver, lengths 0.05–0.3, widths 0.4–2.4), 7 more in `SafeHouse_Common` (3 ClimbOver, mostly on the subway side); none of the 42 in the Safe House states has a `.coi` of its own. The sofa in front of the spawn has one on each side (`PFB_GPE_JumpOver_2($DAD)`, `_0`).
- **In the engine** (regress.sh's `player_vault`: 20 frames still, W for 128 frames, W+E for 2, toward the sofa): the walk-in and the lowering (49) take until frame 167, where 232 `Interaction_JumpOver` starts at (−83.731, 1.845, 57.914), facing 80°. The feet follow the magic box's moves (a python reference of the exe's sampling and deltas, [formats/animation.md](formats/animation.md) 3.7) a frame behind and within 0.7 mm, up 1.30 m and on to 1.619 m forward (frame 231). There the feet sphere lands on the sofa's seat (a ground report 0.381 m above the floor), which the animation, made for a clear floor, doesn't expect; the move's last 0.09 m forward still carries it along the seat, and once the action has ended (frame 249) and the controller explores again, the body slides off the seat's edge to the floor (frame 264). The arms show during the action: they're its own (drawn without the depth range while the weapon is down, and culled by their `.geo`'s stored box: formats/visual.md). Over the shop's cash counter (regress.sh's `player_counter`, from (−58.6, −2.37) facing +X, `PFB_GPE_JumpOver($DAD)`) the player crosses `DEC_MAP_SafeHouse_MC_Home_crossablepart`, a COB of crossable 0x2 over the counter, as the player's crossable mask 0x40000002 lets it ([formats/physics.md](formats/physics.md), Crossing): E at frame 31, the feet 0.89 m up on the counter when the action ends (frame 129), then down on the floor past it at x −57.086 (frame 160).

### Phase 1 player retail checks

These observations need a PC retail capture at the same position and input. The DLL and shipped assets settle the implementation paths below, but do not settle whether the reported visual or audible result also occurs in retail.

- **Aimed footsteps and floor material:** `0x10075D60` produces speed-timed steps and foley; `0x10271420` separately plays animation sound signals. Shipped `FPS_Aim_MOV_W01.PC.trl` (`AE00C766`) has list 1002 steps at 0.467 and 1.133 s and list 2000 foley (items 70/71) at 0.400 and 1.067 s. `FPS_Aim_MOV_M01.PC.trl` (`AE013FC8`) has no signals. The `GMatManager::groundRay` at `0x102A9050` casts from feet +0.8 m to feet −0.7 m with mask `0x52801`; the surface can come from a render floor or debris above it, and a generic/no-hit result keeps the previous material (`0x10274760`). The engine's MOTION surface stand-in is logged in deviations T8/T16. Compare retail and `player_aim_footsteps` on the same Safe House path, first with a pistol, then another weapon, using separate left/right audio if possible. At a misdetected patch, record player coordinates and the floor/debris Material in both; do not delete the signal path on the strength of hearing two sets alone.
- **Vault landing:** compare the Safe House spawn sofa vault and shop counter vault in retail against `player_vault` and `player_counter`, recording the feet position at action end and 0.25 s later. The current sofa seat contact and subsequent slide follow the shipped root motion (`0x10280320`) and DYN contact; a landing correction requires a matching retail location showing that the actor reaches the floor sooner.
- **Interaction landing sounds:** with the same Safe House counter (`player_vault_sound`: start −58.6, −2.37, 57.913, yaw 0, E after 30 frames) and shelf (`player_shelf_sound`: start −62.25, 9.2, 57.924, yaw −90, Q after 30 frames, then Q again), record retail audio and the puppet's feet z and grounded state every frame. The counter's `Land_Plastic` at 0.8667 s into the vault is the shipped `AE00D7F9` signal and should play unless retail discards that signal for a separately verified reason. The shelf's two `Land_Concrete` events follow `0x100DB340` given the current DYN ground intervals; shelf enter/exit has no `+0xC70` clear. Repeat the counter, shelf, crouch area (−5.2, 18.268, 55.6, yaw 0) and slide (−74.6, −1, 57.913, yaw 90) with the rebirth bat equipped: `0x100E5A40` → `0x100DD480` explicitly plays the effects kit's item 5 when it lowers the weapon. Also compare `player_wheel_sound`: rebirth bat, wheel down once at frame 61 and wheel up once at frame 202. `0x100E6890` → `0x100DD480` plays the same item at each switch; check whether the samples are audible and whether retail has a different sound-bank or mix state. Compare the 1.46 m real fall (`player_fall_sound`) as an audible control. A same-position contact and audio capture decides whether the reported shelf silence is a physics or mixing difference.
- **Ladder pace:** time retail from E to action 310/321, the first rung, each 311/312 or 313/314 step, and exit 315/322 on `GPE_Ladder_4m` in `M02_SupermarketEXTtoSupermarketSAS1`. Compare `player_ladder`, `player_ladder_down` and `player_ladder_armed` at 60 fps. Shipped `HumanFPSActionKit.ack` gives 311/312 a 0.66667 s track at frequency 1.5 (0.44444 s per step), 313/314 a 0.73333 s track at 1.5 (0.48889 s), 310 a 0.63333 s enter, and 321 a 2.33333 s enter. `0x100FB490` adds no independent climb speed multiplier; change a rate only with a demonstrated difference. For the pull-down, inspect `GPE_Ladder_4mx3_UpOnly_1.obj` in `MBukPaPa_TopoDAY`: the top interaction moves both `m_LadderParts` toward the owner at up to 9 m/s (`0x10174E60`) and plays sound item 0 at the second part (`0x101751A0`). `player_ladder_unfold` and `palace_ladder_unfold` cover this scene.

## Collision shape

The live DYN is `Puppet_HM_First($38D)_0.dyn` (`38D01FFF`), the fixed part's DYN 0; origin at the feet, Z up [V]:

| ZDM | Centre | Radius | Flag | Role |
|---|---|---|---|---|
| 0 | (0, 0, 0.40) | 0.40 | 0 | feet: the only sphere that can make a ground contact |
| 1 | (0, 0, 1.40) | 0.35 | `0x4` | head: walls only |
| 2 | (0, 0, 0.90) | 0.35 | `0x4` | torso: walls only |

So the player is 1.75 m tall, 0.80 m crouched. Doors push the player with this DYN's ordinary contacts, not the moving-COB carry ([gpe/doors.md](gpe/doors.md) 8). `0x1007B780` re-sets the three spheres and `DYN_MaxRecSet(10)`; the steering zeroes the gravity until its first apply (`0x102827D0`). The `.zde` files are detection zones (the soft-collision zone is ZDE 11: a sphere r 0.5 at z 0.5), and the `.mtn` capsules are rigid-body bodies that push props, not needed to walk. The collision itself is [formats/physics.md](formats/physics.md), DYN.

## Doors

Every door is a `rabbids::Door` whose own AI turns (or slides) its object; the player opens it with E through the door's embedded `rabbids::InteractiveCallback` (an `InteractiveTemplate`): 30° of view, 2.5 m, at a point 0.6 m along the leaf and 1.4 m up, forced by `m_ForceInteractionParams` [V]. The use runs from behaviour `0x35` (the door's callback has `+0x160` set, so the behaviour ends at the use: **no animation, no camera change**), and the door swings **away from the player** (90° in 55 frames at 60 fps; E again closes it in 41). While it moves the callback is disabled. A door locked from the other side refuses with "Locked Door" and the handle's rattle; a lock on the player's side (or one with no object of its own: padlocks, key cards, codes, hacks) leaves the door unselectable and offers its own prompt (lockpick, remove bar, key card…). Running into a door that isn't metal and pressing E while it's selected **bashes it open** (behaviour `0x2D`, the run: the smash motion, 90° in 30 frames). A shut door steps its room's ambience at the doorway (its sound-field bind's open level), and a door's stop places a player stuck in it beside it. Details, kinds and the implementation plan: [gpe/doors.md](gpe/doors.md); the engine has stages 1 and 2 (ordinary doors open and close, bash, the sound-field door and the stops' zone; below).

## Commodes

The shelves the player pushes in front of a door, or aside, are door locks of type 5 ("commodes", `rabbids::DoorBlocker`), whose visual is the shelf [V]. **Q** (action 8, the lock's callback's `m_Button` 1) on "PUSH", within 2 m of the shelf on the room side: behaviour `0x4C` walks the player to 0.8 m before the shelf, plays a pull's begin (360 / 363 `Interaction_Pull_*_Begin`) and places the body so that its `SnapBox1` bone sits on the shelf, then plays the loop (361 / 364, root motion sideways) with the shelf following `SnapBox1` until the player passes its destination, then the end (362 / 365); the lock switches and the shelf is put at its place in front of the door or `m_CommodeDistance` aside. In front, it blocks the door ("Locked Door" from the other side); pulled in front of an open door, it closes the door four times faster. In the Safe House (`SafeHouse_Common`): two free shelves beside `GPE_Door_Wood02($DAD)` and `($DAD)_0`, one in place at `($150)_10`. Details, data and the engine's checks: [gpe/commodes.md](gpe/commodes.md).

## PC controls

The default table is `Mng_Player.reflx` `m_PadMapping_KeyboardMouse` (128 slots → action ids, `0x102DDC30`); the slot → key table (Windows virtual keys) is at DLL `0x10355000`, mouse buttons as negative masks [V].

| Action (id) | Key | Action (id) | Key |
|---|---|---|---|
| Forward / back / left / right (26–29) | W / S / A / D | Reload (20) | R |
| Run (2) | hold Left Shift | Scan (18) | T |
| Use, crouch-in, vault, ladder (10) | E | Scanner (24) | C |
| Secondary interact (8): a commode's PUSH | Q | Torch (31) | F |
| Inventory (25) | Tab | U-turn (32) | V |
| Quick slots 1–4 (11–14; the inventory's, [gameplay/inventory.md](gameplay/inventory.md) 9.4) | 1–4 | Scope (5) | Space |
| Cycle weapon (23 / 30) | wheel up / down | Attack (6, 9, 22, 4) | left mouse (fixed) |
| Aim (7) | right mouse (fixed) | Look (17) | mouse (fixed) |

No crouch or jump binding. Esc is hard-coded; Tab is ignored while Shift is held (the Steam overlay). The remap menu (`0x101A8600`, 20 actions) saves bindings in the global save (`Options.keyBindings`). Option defaults (`0x1018E490`): mouse sensitivity 50, pad sensitivity 50, FOV 60, invert off.

## The pad

How ZOMBI PC reads an Xbox 360 pad. **Status:** SDL supplies the four XInput states (`host/platform/sdl/gamepad.cpp`); `io::PadInterface` applies Gear's dead zones and button threshold, and the gamecode reads its Xbox action groups, movement, look and HUD glyph set through `abi/io.h`. The connected-pad/player-slot check and parts of the look's assist remain [I] (deviations.md T64; [roadmap.md](roadmap.md), Phase 1b).

**The exe's XInput pad** [V] (Gear's input library, `gear/input/gamepad.h`):
- `0x54F850` polls `XInputGetState` for the user indices 0–3 that have no pad and, for one that answers, makes an XInput pad (`0x567110`) and registers it with the input manager (`0x552D50`, `interactivedevicemanager.cpp`).
- The pad's poll (`0x5677A0`) reads `XInputGetState` into its state (connected or not; `XInputGetCapabilities` when it connects). Its update (`0x567340`) reads the state only when `dwPacketNumber` changed: each button into Gear's pad buttons as 0 or 255 (A 0, B 1, X 2, Y 3, D-pad down 4, left 5, up 6, right 7, Back 8 and 20, Start 10, LB 11, RB 13, the left stick's click 15, the right's 16), the triggers as they are, 0..255, into 12 (left) and 14 (right), and each stick's axes as `sThumb` / 32768 (stick 0 the left, 1 the right; y up) through `0x56E360`.
- **Dead zones**, per axis (`0x56E360` → `0x56F610`): an axis under its stick's dead zone reads 0, otherwise its value as it is (not rescaled from the dead zone's edge), and ±1 past the saturation (1). The XInput pad sets the left stick's to 7849 / 32768 (0.23953) and the right's to 8689 / 32768 (0.26517) on both axes (`0x567110`; XInput's `XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE` and `_RIGHT_`); the radial dead zone (`+0xB0`) stays 0, so the per-axis rule is the one used.
- **Pressed**: a button's value at least the pad's threshold (`0x5681D0`): 30 for the XInput pad (`XINPUT_GAMEPAD_TRIGGER_THRESHOLD`; Gear's default 128, `0x57F540`). So a trigger is a button past 30 / 255, and an axis too (below).
- **Rumble**: `0x567910` sends the two motors' speeds (`XInputSetState`). The DLL's `RumbleManager` (the AI manager's `+0x90`) queues 28-byte reflected descriptors at the end of its list (`0x102BE6B0`: priority, mode, curve, force, duration, elapsed 0; mode 0 needs a curve, whose last x is its duration) and keeps the **index** of the current one (`+0x40`, −1 none). Its update (`0x102BE720`) picks (`0x102BE600`): with no current one, the **last** queued; with one, the last queued whose priority is above the current's; none, nothing sent. A mode-1 pick is sent when it becomes the current one (`0x102BE490`, for the time it has left), any other each time it's picked (`0x102BE560`, its force for 0.1 s). Then every descriptor's time advances (`0x102BE750`; mode 0's force becomes its curve's value) and the ended ones go, last first, the current index lowered by one for each removed at or before it (`0x102BE330`). So equal priorities never displace the current pulse; when it ends (at index 0) the next pick is the newest one, sent for what it has left: an automatic's burst rumbles as a chain of pulses ([gameplay/firearms.md](gameplay/firearms.md) 8.6). Two quirks are reproduced: a current one that ends while one queued before it still runs leaves that one as the current one without sending it ([known-bugs.md](known-bugs.md) #96), and a mode-0 (curve) descriptor is sent once, at its pick, with its reflected force, so its curve is never felt (#97; no shipped descriptor the engine reads has mode 0 with a curve). The manager's off switch (`+0x44`, cleared by its constructor at `0x102BEABB`, tested by `0x102BE6B0` and `0x102BE720`) is taken as clear ([I] its writer isn't traced); the controls menu's fourth switch (`[DAT_10379E8C]+0x10D2`, toggled by `0x101A8CD0`, shown on while clear: [I] the vibration option) stops the sends, and is clear here (deviations.md T64). On PC the DRC pad index at `io::Interface` +`0x18` is −1, so both use the Xbox index from +`0x20` and scale force by 0.3. `io::Interface` +`0xBC` (`0xBB5150` → `0xBC6820` → `0xBB7CE0`) truncates force × 65535 and duration × 1000 using x87 `fistp` in truncate mode before calling the motor. The host sends the pulse to `SDL_RumbleGamepad` with that duration. `zd_player --rumble` prints these motor commands without a device. An Xbox One S controller felt the live shot and reload pulses on 2026-10-07.

**Retail rumble call sites audited** (`0x102BE6B0` direct calls in the PC DLL):

| Call site | Source | Engine status |
|---|---|---|
| `0x10055514`, `0x100557AF`, `0x10056179`, `0x10056A0D`, `0x10056B1F` | weapon paf, shot (every shot, a continuous gun's burst included: since 2026-10-08), magazine and per-shell reload | queued from the matching `Weapon_Entity` paths |
| `0x10074855`, `0x100E233A`, `0x10105E9A`, `0x1019455A` | first-person puppet's effect signal 0, stamina at zero, obstacle climb, camera decorpo | queued from those paths; the shipped stamina descriptor has no curve and makes no pulse |
| `0x1008624F`, `0x100A334A`, `0x100AACD6`, `0x102558EA` | zombie head smash, grab, near grab, actor hurt | queued from those paths (below); the grab's from the grab-bite only: the crouch-area and ladder grabs that also call `0x100A3300` aren't mirrored (T64) |
| `0x1020BEDF`, `0x102F272F` | `MountedWeapon_Gun.m_RumbleStruct` at +`0x6F4`, and an online notification | mounted weapon and online notification are not mirrored (T64) |

`Exec_StartRumble` also supplies scripted descriptors through the trigger manager (`0x102BE6B0`); those triggers are not mirrored (T64).

**The zombie-side callers** [V] (wired 2026-10-07): `PlayableActor` reads `m_Rumble_Hit` (+`0xAD4`), `m_Rumble_GrabEnter` (+`0xAF0`) and `m_Rumble_GrabNearly` (+`0xB0C`) and exposes `rumbleHit`, `rumbleGrabEnter` and `rumbleGrabNearly`. At `Actor::healthSet`, the `notify` branch calls playable vt+`0x12C` then queues `m_Rumble_Hit` before writing health (`0x10255328`–`0x1025533F`). The grab entry helper `0x100A3300` copies `m_Rumble_GrabEnter`; its callers are `0x100A23E5`, `0x100A3F3A` and `0x100A5237`. The failed-grab branch of `0x100AAC50` queues `m_Rumble_GrabNearly` after the hit-marker call and before the generic action (`0x100AACD6`). `BunnyPuppet::effectSignal(1)` queues an inline descriptor `{priority 2, mode 1, force 1.0, duration 0.3}` before the cut and smash effects (`0x100861EF`–`0x10086254`). In the engine: `Actor::healthSet` (`rabbids/entity/actor.cpp`; only for an actor whose vt+`0x12C` is a playable one, so a zombie's own health sets queue nothing), the grab-bite's first phase (`rabbids/behaviours/bunny/behaviour_grab.cpp`, `0x100A23E5`, after the phase is chosen), the prepare-grab's miss (`behaviour_prepare_attack.cpp`, `0x100AAC50`) and `BunnyPuppet::effectSignal(1)` (`rabbids/bunny/bunny_puppet.cpp`); the other two callers of `0x100A3300` (`0x100A3F3A`, `0x100A5237`) are the crouch-area and ladder grabs' updates (behaviours `0x52`, `0x5C`, vtables `0x10326164`, `0x103261A4`), which aren't mirrored. Measured (`zd_player --rumble` with a pad, low motor = force × 0.3 × 65535): each punch the player takes and the bite's kill, `m_Rumble_Hit` 15728 for 300 ms (force 0.8) two frames after the paf; the grab, `m_Rumble_GrabEnter` 9830 for 500 ms (0.5) as behaviour `0x39` starts; a dodged grab, `m_Rumble_GrabNearly` 5898 for 400 ms (0.3) at the window's end; the finishing blow's head smash, 19660 for 300 ms (1.0) (regression cases `zombie_rumble_grab`, `zombie_rumble_near`, `zombie_rumble_smash`; `zombie_rumble_near` backs away from frame 586, as the prepare grab starts, and its dodge's 5898 comes at 10.67 s: since the textile sets' picks (2026-10-07) a fourth punch comes before the grab, and backing away from frame 500 (until then) ended before the lunge, which grabbed).

**LyN's pad layer** [V]: the game names a pad's buttons by mask (`0xBB6F60`): `0x1` A, `0x2` B, `0x4` X, `0x8` Y, `0x10` LB, `0x20` RB, `0x40` LT, `0x80` RT, `0x100` Back (Gear's 20 for a device of type 3), `0x200` Start, `0x400` the left stick's click, `0x800` the right's, `0x1000` up, `0x2000` right, `0x4000` down, `0x8000` left, `0x10000` Gear's 9 (none on an XInput pad); a mask is pressed, just pressed or just released (`0xBB8190`, `0xBB80C0`, `0xBB8130`). The sticks (`0xBB7940`): stick 0 or 1 is the dead-zoned axes, scaled to length 1 when longer (its radial dead zone, `0xDF731C`, is never set: 0); stick 2 is the triggers as axes, (right / 255, left / 255).

**`io::Interface`** [V] (the exe's, vtable `0xD14768`; the pads 0–6 through its `+0x10` object, vtable `0xD1C900`): vt+`0x2C` whether the pad is there (`0xBB4A00`), +`0x30` a stick (`0xBB4260`), +`0x64` `0xBB4AB0` (the pad in use [I]), +`0xA0` / +`0xA4` / +`0xA8` a mask held, just pressed, just released (`0xBB4960`, `0xBB4820`, `0xBB48C0`), +`0x18` / +`0x1C` / +`0x20` a pad's index (`0x10196F80` asks +`0x20` for the Xbox pad's device type, 1).

**The DLL** [V]:
- The key tests (`0x10001A80` held, `0x10001840` just pressed, `0x10001960` just released) take a pad, a mask and an action: the action's key through the keyboard table and `IO_*`, or the mask through `io::Interface` +`0xA0` / +`0xA4` / +`0xA8`, and only while the game's window is the active one.
- **The game's Xbox 360 table**: `Mng_Player.reflx`'s `m_PadMapping_Xbox360Pad` (28 groups, `+0x8B0`) lists each group's actions, and `0x10005210` (in the device type's table at `0x103194B4`) makes each group's binding: a button, two buttons, a button held, or a stick. The default table:

| Group | Pad (`0x10005210`) | Actions (`m_PadMapping_Xbox360Pad`) |
|---|---|---|
| 0 | A | 10 use; `0x200`, `0x103` |
| 1 | B | 8 secondary interact (a commode's PUSH); `0x201`, `0x119` |
| 2 | X | 20 reload, 15; `0x10C`, `0x101` |
| 3 | Y | 18 scan; `0x10D`, `0x106` |
| 4 | Back | 25 inventory; `0x11A` |
| 5 | Start | `0x208` |
| 6 | the left stick's click (`0x400`, `0x800` second) | 2 run |
| 7 | the right stick's click (`0x800`, `0x400` second) | 31 torch |
| 8 | up | 23 next weapon; `0x202` |
| 9 | right | 12 holster 2; `0x204`, `0x116`, `0x11E` |
| 10 | down | 30 previous weapon; `0x203` |
| 11 | left | 11 holster 1; `0x207`, `0x115`, `0x11D` |
| 12 | `0x10000` | — |
| 13 | LB | 24 scanner; `0x11B`, `0x10E`, `0x105` |
| 14 | RB | 32 U-turn; `0x11C`, `0x10F`, `0x104` |
| 15 | LT | 7 aim; `0x10A` |
| 16 | RT | 6 fire, 4; `0x10B` |
| 17 | the left stick (`0x10004860`) | 16; `0x108`, `0x110` |
| 18 | the right stick | 17 look; `0x107` |
| 19 | LB and RB (`0x10`, `0x20`) | 1 |
| 20 | RT released after at most 0.5 s (`0x10004BA0` → `0x10005CC0`) | 9 push (the shove) |
| 21 | RT crosses 0.5 s or is released after longer (`0x10004B40` → `0x10005C30`) | — |
| 22 | RT, and the stick clicks (`0x10004D00`) | 22 |
| 23 | right, twice within 0.5 s (`0x10004AC0` → `0x10005B80`) | 14 holster 4; `0x118` |
| 24 | left, twice within 0.5 s | 13 holster 3; `0x117` |
| 25 | LT and up (`0x40`, `0x1000`) | 5 scope |
| 26 | LT and down (`0x40`, `0x4000`) | — |
| 27 | none (mask 0) | — |

  The actions `0x1xx` and `0x2xx` are the menus' and other contexts'. The binding kinds' vtables at `0x103194D0`–`0x10319650` select a button, combination, alternative, stick, short/long trigger or double press. `0x10005B80` starts a 0.5 s window at the first D-pad press and sets its second-press state; `0x10004DB0` reports that state while the button is held.
- The move stick (`0x10004860`, group 17's binding): `io::Interface` +`0x30`'s stick, with the keys over it on the moving stick (Movement, Keys to stick): stick 0, or 1 while `[0x10379E8C]+0x10D1` is set (the sticks swapped [I]).
- The look (`0x100EFA70`, group 18's): the right stick through its binding, scaled by the calibration factor (`0x100E33B0`); length through `rotationSpeedMaxFromToggle_Hor` (`0x100F3CA0`, aiming `0x100F4020`), acute angle through `rotationPadValueFromAngle` (`0x100EE740`), angular speed through `rotationSpeedFromAngle` (`0x100F3C20`), controller modifiers and the running coefficient. Yaw and pitch rates blend at `RotBlendIncrease` or `RotBlendDecrease` per second, then multiply by the frame time; mouse counts join afterward at `3.3333334e-05` and the pad sensitivity coefficient applies. The snap/assist and special-state branches of this large function are not mirrored yet (T64); `0x101989F0`'s motion sensor part is the Wii U pads' (device types 4 and 6).
- The platform (`0x101990B0`): with a pad there and in use (`io::Interface` +`0x2C`, +`0x64`), the HUD's glyph set + 1 ([formats/fire.md](formats/fire.md) 7.1).

**In the engine:** `io::PadInterface` (`engine/base/io/pad.cpp`) reads the current and previous XInput states; `PlayerManager::readPadActions` builds the 28 groups from the reflected `m_PadMapping_Xbox360Pad` actions; `PlayerManager::controlInput` overlays the keys on stick 0 (`0x10004860`) and sends stick 1 to `PlayableActor::lookInput`; `initializeEventSend` selects platform 1 for an active Xbox pad. The offline input script accepts `pad:` states so the pad path can be checked against the keyboard path, including movement, look, sprint, crouch, interaction, shove, aim, fire and rumble (`tools/regress.sh`, `pad_*`). `PadRumble` reads the reflected descriptors and picks, sends and expires them as `0x102BE720` does; weapon shooting, paf and reload, the first-person puppet's effect signal 0, stamina, obstacle climbing, and the camera's decorpo enqueue them. The host sends the timed motor pulses through SDL. The remaining rumble call sites are recorded above and in deviations.md T64.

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
the GamePad's inventory item: FUN_100E2650(round(battery)) (the TV's gauge is the actor's HUD update, 0x100E4220)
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

**The HUD gauge** ([formats/fire.md](formats/fire.md) 7.5) shows `1 − battery / 99` (`setBatteryEvent`, every frame while it's up) while the battery is at or below MinToBlink. Otherwise it shows for 8 s after a switch (on, off, the beam: `displayBatteryEvent` with the state, `0x100E2AB0`), fading over the last second.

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

### Zombie stimulus [V]

The test is `0x10257F20`, called from the zombie's detector update `0x10258C60` ([gameplay/zombies.md](gameplay/zombies.md) 5.4). A zombie detects the torch when all of these hold:
- the horizontal distance between the zombie's and the player's objects is below `m_detectFlashLight_Radius` (9 m for the zombie, 50 by the class; `m_detectFlashLight` is never read);
- the torch is lit (`0x10180670` reads the high spot's multiplier, so only the high beam counts);
- the direction from the light to the zombie's **head** (its puppet's cached Head translation) is within 0.2618 rad (15°) of the torch's axis (`0x10300CD0`);
- a ray from the light (default query mask `0x52801`), ignoring the zombie's puppet and the player's puppets 1 and 2, hits nothing.

The spawner's `m_Stimulus_FlashLight` gives the zombie the capacity bit `0x2` it needs.

The player's other stimuli are the interest manager's ([gameplay/zombies.md](gameplay/zombies.md) 5.8): when the actor becomes active (`0x1025B980` → vt+`0xB8`, `0x100E1020`) it posts its smell (type 1, radii `m_Stimuli_SmellDistance` 4 m), its nemesis smell (`0x10000`, `m_Stimuli_SmellNemesisDistance`) and its noise (`0x10`), all following it; every frame on the ground the noise's radius is driven toward `m_Stimuli_AudioDistanceOnRun` (8 m) while running, else the material's (0 but broken glass) (`0x100DC590`). **In the engine** since zombies stage 1, package 8 (`rabbids/player/playable_actor/playable_actor_stimuli.cpp`; the torch's test in `actor_detector_perception.cpp`; deviations.md T40 (10)).

### In the engine

All of the above but the zombie stimulus (the Glitch sound is dead code, kept as such); the HUD's gauge is the actor's HUD part ([formats/fire.md](formats/fire.md) 7.5, `rabbids/player/playable_actor/playable_actor_hud.cpp`). The gamecode (`rabbids/player/playable_actor/playable_actor_flash_light.cpp`) does what `0x100E72C0`, `0x100E36F0`, `0x100E2470`, `0x100E2550` and `0x10022F90` do, through the table (`OBJ_Duplicate`, `OBJ_MDFGet`, `MDF_Getf`, `MDF_Setf`, `MDF_Seti`, `MTH_FloatCurve`, `MTH_FloatCurveMaxXGet`, `TIME_Get`, `TIME_GetDT`) and the torch object's vt+`0x3C` / +`0x40` / +`0x74`; its placement uses the DLL's matrix and quaternion helpers in their operation order (`rabbids/matrix.h`). The engine's side:
- **The listener:** the user manager (`lyn::UserManager`) calls the actor's at the end of the object pass (`wor::Objects::pass`). The actor registers it in its vt+`0x18` (`ai::Model::zd_Start`), which the AI modifier calls on its first apply (`0x702FA0`).
- **The lights:** the torch's seven components are light modifiers (`k3d::LightModifier`, class 9) with their own copies of the `.lig`; `MDF_*` set their multiplier and enabled bit. The object's render bit (vt+`0x74`) registers their items (`0x63DB30` → `0x759340` → `0x63F550`), and its matrix (vt+`0x40`) reaches them when the object's changes are flushed before the frame renders (`0x610AE0`). The renderer collects the registered items every frame like the level's lights, with the same luminance test, shadow maps (level 2, 1024², the cookie through the shadow mask), forward list and sectors ([formats/lighting.md](formats/lighting.md), Lights of run-time objects).
- **Checks** (`zd_player --torch`, 60 fps, from the spawn): on and low beam at the start (the items appear after the first frame: low spot 0.9, first-person fill 0.32, specular 0.5, the rest 0); the battery drains 0.15/s. F held from frame 31 switches to the high beam on frame 47, the first whose clock is past the press + 0.25 s; that frame every beam is dark (SetBeam zeroes the old beam after the update lit it; the new one is lit by the next update), then spot 1.2, first-person fill 0.42 (the third-person fill's base, known-bugs.md #21), 0.275/s. A tap released on frame 131 switches it off: lit that frame, dark from 132 but the specular light (0.5). The battery refills from frame 192 at 1.333/s up to 99, and a press on frame 221 switches it on at once (lit from 222). On the high beam from 99 it reaches MinToBlink (10) after 324 s, flickers with `c_flashlight_blinking_batterie.crv` (f 0.52–1), switches itself off at 0 after 360 s, and refills from 1 s later. `tools/regress.sh` keeps both runs (`player_torch`, `player_torch_battery`) and a render of the high beam on a pillar (`safehouse_torch`).

- **The sounds:** `SetOn` plays item 41 (Off) or 40 (On) through the actor's vt+`0x98` (`PlayableActor::playSound`) into a list of its own, and the puppet plays it with its sound helper (`rabbids::zd_SoundKitPlayer`, How the player plays a sound) on the kits it got from the survivor's sound bank object. The engine's `slib::ai`, `snk::Interface` and `SND_*` natives play them in the sound system (`snd::SlibAi`, `snd::SnkInterface`, `snd/natives.cpp`). `zd_player --torch --sound` prints them: the Off on frame 131 (the tap's release) and the On on frame 221 (the press), both `Gpe_Flashlight_*.set` at −6 dB on bus 11; in the viewer they play live.

Still missing: the GamePad's inventory item (`0x100E2650`), the game flags (pause, cinematics, the sounds' bit 6: read as 0), scripts (`switchFlashLightMode` is there for them), the jammer zombies' curves, the third-person values (the player has no third-person puppet), and the weapons as shadow casters (no weapons yet; the arms don't cast). The untraced parts are in [deviations.md](deviations.md) T12.

## Sounds

### How the player plays a sound [V]

`actor->vt+0x98(item, instanceList, switchVar, switchValue, kitRank)` goes to the first-person puppet (`PA+0xBC`, `HumanPuppetFPS`) via `0x1025C000`, `0x10274DE0`, `0x10039F00` and `0x1003A1C0`.

- **The kit** is the puppet object's sound kit (type `0x16`) of that rank: the puppet's init (`0x10275DC0`, from `0x1007B560`) runs the helper's init (`FUN_10039B30`), which takes the object's kits with the IDs 0 to count − 1 (`OBJ_MdfCountGetByType`, `OBJ_MDFGetByID`) in that order. The puppet gets them from the survivor's **sound bank object** when it's made (`0x102BC930` copies its object's kits 0 and 1 to places 13 and 14): a `rabbids::SoundBankObject` (hash `0xA4C2A841`) whose init (`0x102BDD50`) makes itself the characters manager's `+0xF4`. The sound bank objects are `PC_SoundBank_Male_01..03.obj` and `Pc_SoundBank_Female_01..03.obj`, each alone in its kit world (`_kit_PC_SoundBank_*`, listed per voice in the manager's `m_CharacterMaleSoundBankWogs` / `m_CharacterFemaleSoundBankWogs`).
  - Rank 0 is `Pc_SoundBank_Commun.skm` (ID 0), with the banks `PC_Gen_Sfx.snk` (`8B00FDA5`: effects) and `PC_Weapon.snk`.
  - Rank 1 is the voice's, e.g. `PC_SoundBank_Male_01.skm` (ID 1) with `PC_Male_Gen_01.snk` (`_02`: `PC_Male_Gen_02.snk`, `8B00F46D`).
  - **The session's character kit does not replace rank 0** [V DLL + data]. `0x1019DB90` requests the character world (enum `0xC` of `38D018F8`) and the selected voice-bank world separately. The story's copied survivor object `Casual_First_H_M_Reg_Test.obj` (`38D0208B`) has only skeleton, table and AI components, with no type-`0x16` kit. `0x102BC930` copies type-`0x16` IDs 0 and 1 from the characters manager's `+0xF4` sound-bank object, then `0x10275DC0` → `0x10039B30` binds those IDs in order. All six shipped `PC_SoundBank_Male/Female_01..03.obj` variants have `Pc_SoundBank_Commun.skm` at ID 0 and their voice kit at ID 1. All six common-kit copies (`38D028B4`–`38D028B9`) reference the same `PC_Gen_Sfx.snk` (`8B00FDA5`) and `PC_Weapon.snk` (`91D007CB`). Loading the character world does not add another sound kit to this puppet; changing the voice variant changes rank 1 only. `Puppet_HM_First.obj`'s own kits belong to a different object and are not copied here.
  - All are play mode 0 (bank only), so **no condition graphs are needed** for the player. (`Puppet_HM_First.obj`'s own kits, `Puppet_HM_First.skm` and `_Voice.skm` with the same banks, aren't the story's: the story's puppet is the survivor's copy, Objects.)
- **The switch.** If `switchVar ≥ 0` and `switchValue ≥ 0`, it first sets the switch variable (`slib::ai` vt+0x4C → `0x5CAD00`) with the **kit** as the owner; the play makes the kit the instance's owner, so the switch multi-player reads that value. Global variables (MC_State, Stamina) ignore the owner ([formats/sound.md](formats/sound.md), Switch variables).
- **Sniper scope voice.** `APPAim` opening `0x101D6CF0` plays rank-1 item `0x12` (`ONO_GUNAIM_PANIC_SRVM1_DRC.set` for the shipped male voice) as the long inhale. Its closing phase `0x101D74B0` plays item `0x13`; the usual held-Space release uses `0x101DB490(0)` and does not enter that phase ([gameplay/firearms.md](gameplay/firearms.md) 8.8).
- **The play** (`FUN_10039F00` → `FUN_1003A1C0`). It's not restarted while the same item is still playing in that instance list (`FUN_10039C30`, `SND_InstanceIsPlaying`). Otherwise, for a list whose first slot and item are −1 (untracked, `0x10039B10`), `SND_Play(kit, item, owner, flags)` (ABI 1538) plays it and nothing is kept; for any other list, the list is reset first when the helper's flag is set (its still-playing instances stopped with `SND_InstanceStop`, `FUN_1003A440`), then `FUN_1003A4C0` plays it through the interfaces: the kit's bank (`snk::Interface` vt+0x10), its item (`slib::ai` vt+0xEC), the play (`slib::ai` vt+0x64, the kit as the switch owner) and `slib::ai` vt+0x90(instance, object, 1, 1, `0xFF`) so it follows the puppet object; the list keeps the instance. `FUN_10039F00` plays once for the active viewports whose listener is within the item's audible distance, or once without a viewport, and sets the helper's flag after. Details: [formats/sound.md](formats/sound.md), The gamecode's interface.
- **After each play**, instance parameter 10 (id `0x78`) is set on the list's instances to 1 or 0 from the byte `puppet+0x270` (0 from the constructor, `0x102708B0`). It's "wears its helmet": the armored zombie's take sets the byte (`0x100869C0`) and the helmet's ejection clears it ([gameplay/zombie_types.md](gameplay/zombie_types.md) 4.2); ragdolls clear it. The zombie voices' sets low-pass on it (1.5 kHz with the helmet, 12.25 kHz without; [formats/sound.md](formats/sound.md), User inserts). When `puppet+0x1CC` is set (0 from the constructor), `slib::ai` vt+0x90 (`0xC32AF0`, `SND_InstanceOwnerSet`) makes the instance follow the puppet object with that mode. A play into the puppet's own list (`+0x1B4`) happens only while `+0x1C8` is set (1 from the constructor).
- **Parameter ids** (`slib::ai` vt+0x88, `SND_InstanceParamSet`, exe `0xC32B90`):
  - `0x6E..0x7D` are instance parameters 0–15 (user-insert sources 3–18: source = id − `0x6B`);
  - `0x96..0xB5` are global parameters 0–31 (sources `0x13..0x32`: source = id − `0x83`; the table at `0xD9C794 + source × 4`).

### Footsteps [V]

**Cadence.** The normal walking steps are timed by speed (`HumanPuppetFPS` `FUN_10075D60`, from the after-apply callback `0x10074AE0`, right after the speed `+0x264` takes the steering's measure of this frame's DYN move). Animation signal steps are a separate path (`0x10271420`, Other movement sounds). The puppet's init (`0x1007B560`) starts the timer with tStep = tSpin = 0, foleyDone = 1 (so the first step has no foley), side 0 (left) and the scuff counter at ScuffFrequency:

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
    1. a separate rumble/shake (`FUN_100E31B0(0xC, 2, −2, 0)`) [I];
    2. **global 10** = the fall height (`+0x304` − z, at least 0), which drives `PC_Fs_Male_Land_VolFStrengh.crv`: −10 dB at 0 m, 0 dB at 10 m. `+0x304` is the actor's height while the puppet is on the ground or not going down (the Entity's update `0x10253210`, after the landing), and at the placement (`0x10255A20`);
    3. item 5 (`Land_SWITCH`) with the Material, into a local tracked list.

  Some states clear `+0xC70` and so silence the next landing. The flag is set back to 1 after any touchdown with air time over 0.25 s, even when that touchdown was silent (`0x100DB5E6`): this is a one-landing suppression, not an interaction-wide mute. The vault clears it on entry (`0x100F6F18`) and exit (`0x100F91BD`); the player's ladder does likewise (`0x100F6E90`, `0x100F90E5`). A scan of the DLL's writes to the `+0xC70` byte finds no clear in the crouch, slide or shelf behaviours (`0x100F70D0`, `0x100F8230`, `0x100F7E80`, `0x100F9E30`). Their own entry and exit therefore do not suppress a landing event. The puppet's ground timer takes only the DYN ground report (`0x10272690`), and root motion's special state can leave the feet off ground (`0x1027FB50`).

  **Interaction sound investigation (2026-10-08):** `player_fall_sound` drops 1.46 m and plays `Land_Concrete` at frame 37, global 10 = 1.4586, as the DLL's trigger requires. `player_crouch_sound` (and the existing slide case) play no floor-material landing. The counter `player_vault_sound` plays `Land_Plastic` at frame 100, **while the DYN reports no ground and the puppet's ground timer is 0**. This is the list-1002 surface-sound signal with item 5 at 0.8667 s in the shipped `FPS_CLMB_W00_Over.PC.trl` (`AE00D7F9`), played by `0x10271420` → `0x10274760`, not a touchdown from `0x100DB340`; the other signals at 0.2667 and 1.1 s are items 0 and 1. It is an intentional vault sound in the original data. `player_shelf_sound` plays `Land_Concrete` at frames 138 and 343 with global 10 = 0.0103: the shelf's alignment (`0x10102419` → `0x10275080`) holds the puppet at z 57.924 while the floor is z 57.913, so this build's DYN has no ground report for more than 0.25 s before it touches the floor again. The DLL landing function would play the same sound **given those ground reports**; there is no verified shelf-specific mute to port. The reported retail silence therefore needs a same-position ground/contact comparison before changing the landing function or the DYN. The cases retain the current outputs to expose the difference.

  **Armed interactions and wheel swap:** the earlier interaction cases started without a weapon and missed the start sound. With the rebirth bat equipped (`player_*_armed_sound`), `0x100E5A40` calls `0x100DD480` whenever an interaction lowers an armed weapon: the counter and shelf play `Land_Concrete` at frame 82, the crouch area at frame 87. The shelf also has the two ground-triggered sounds above at frames 202 and 407; its second start is frame 284. `player_wheel_sound` plays `Land_Concrete` on wheel down at frame 61 and wheel up at frame 202, with stationary feet and a 0.1 s ground timer: `0x100E6890` calls `0x100DD480` whenever a weapon was in use, before action 49/54 takes it in. In either call that function explicitly invokes the actor's vt+`0x98` with item 5, no Material switch update, on effects-kit rank 0. The puppet's copied rank-0 kit is `Pc_SoundBank_Commun.skm`, whose `PC_Gen_Sfx.snk` item 5 is `Land_SWITCH`; without a prior Material value, `0x5CAEC0` returns its first value 0 (Generique), which selects `PC_Fs_Male_Land_Concrete.set`. The current engine follows this call chain, so removing the sound at weapon lowering would contradict the DLL. A retail recording at the same rebirth loadout would settle whether this sample is audible in the shipped mix.

  **Follow-up on the voice-kit and shelf leads (2026-10-08):** the separately loaded character kit cannot change `0x100DD480`'s rank-0 item 5: the component inventory and copy/init chain above rule out an override. The original shelf alignment (`0x10102419`: `Sw = Mp · bone(SnapBox1)`, `Mn = Ms · Sw⁻¹ · Mp`, using the affine inverse at `0x1005F560`; `0x10275080`: place at the command's target) leaves the puppet feet at the shelf's z when the `SnapBox1` bone's local z is zero and the shelf sight is horizontal. The shipped Safe House shelf is at z 57.9244; the probed floor is z 57.913, an 11 mm gap. The current `player_shelf_sound` reproduces that placement (feet z 57.924 in the loop) and loses the DYN ground report until release. The exe's `OBJ_PosSetCut` (`0x6D0730`) also sets DYN flag `0x8`, which our native omits; in `DYN::BasicApply` (`0x7BEC80`) that flag skips the resting and tiny-move shortcuts. The player's DYN has `0x40` (always collide), already disabling both shortcuts, and the puppet's ground timer reads the report rather than this flag (`0x10272690`), so this omission does not explain the shelf event. The DLL and data predict the same gap; a retail same-position contact/audio capture is still required to establish whether the original produces a different report or merely mixes the sound differently. Do not mute `0x100DD480` or add a shelf-specific landing suppression on this evidence.
- **Fixed items:**
  - jump: item 10 `PC_Sfx_Male_Jump`;
  - crouch enter: item 74 `PC_Fol_Crouch` plus voice 14 `ONO_EFF_CROUCH`;
  - crouch exit: item 74;
  - fall: voice 24 `ONO_FALL`;
  - U-turn: item 77.
- **Running into a wall:** voice 1 `ONO_RUN_COLLISION`, once per contact, from the breath's running branch (Stamina and breathing). It needs a DYN wall report with the wall normal · facing < −0.95 and a height difference > 0.3.
- **Animation signals** ([formats/animation.md](formats/animation.md) 3.6) [V]: the puppet plays the sound signals (list 2000) its animations cross, after the object pass (`AfterPhysics_CB` → `0x10271420`). The walk's `PC_Fol_Walk_L` / `_R` (items 70/71) are in `FPS_MOV_W00_N_vr01` (0.733 / 1.467 s) and `_vr02` (0.467 / 0.933 s), one frame (1/30 s) long, played to their end: they play on the frame they begin, whatever their anim's weight, so **both** walks' signals play (vr02's about 20 ms before vr01's at 3 m/s), besides the speed-timed foley. The rush (`FPS_MOV_W00_Rush`) has none; the melee rush and walk (`M01`) have theirs. Vault and climb sounds are signals too (list 2000 and the footsteps of list 1002, `FPS_CLMB_W00_Over`), not fixed calls.
- **Aiming track:** `FPS_Aim_MOV_W01.PC.trl` (`AE00C766`) also carries two list 1002 surface step signals and two list 2000 foley signals per cycle, while `FPS_Aim_MOV_M01.PC.trl` (`AE013FC8`) carries none. This is shipped data, and `0x10271420` handles both lists on top of the speed timer. Whether the reported doubled sound for each weapon matches retail still needs the location and audio check above.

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

**Normal or panic.** Every voice ("ONO") multi-player switches on **MC_State** (variable 7, global): 0 Normal, 1 Stress (the panic sets). The enemy manager (`0x10292D70`, every frame before the objects) sets it on every update: Stress while a registered zombie that is aware (state 1: it has detected a player, perceives a stimulus from an entity, or a last known position) or attacking (state 2: it holds the player's grabber or puncher slot) is within **`ms_StressMusicZombieDistance` (30 m, 3D)** of player 0, else Normal (`m_AggressiveRadius` / `m_NormalRadius` aren't this radius). The same function sets [gameplay/zombies.md](gameplay/zombies.md) 5.9:
- global 1 (`0x97`): the distance to the nearest such zombie within 2 m of height; when there's none it isn't written for 3 s, then eases toward 100 at k = clamp(0.8·dt) per frame. The Safe House buzz's `VolZmbDist` insert reads it.
- globals 2 and 3 (`0x98`, `0x99`): how many enemies are registered alive, and how many are threatening;
- switch 9 (Weapon_Level): player 0's level (0–4) with the weapon in hand, from the game manager's curve.

**The anxious voice** (the panicked breaths and gasps of a chase). While `PA+0xCC4` is set, voice item 4 (`ONO_ISANXIOUS`) plays into `+0xCB0` (`0x100DB340`, after the noise `0x100DC590` and before the running zoom: vt+`0x98`(4, `+0xCB0`, no switch, kit 1), not restarted while it plays; otherwise `0x1025C080` stops that list), which then clears the flag. A zombie's engage decision (`0x100B3160`, at `0x100B38E6`: the target's actor's vt+`0x12C`) calls `0x100B2DA0` with its actor on every frame it decides with a player as its target; that sets the flag when the zombie's object is within `m_Stimuli_EnemyAttackFeedbackDistance` (`PA+0x8D4`, 30 m, the class default; squared 3D distance) of the actor's. So the voice plays while a zombie chases (the engage state 5) and stops on the first frame none does (its prepare punch or grab, a lost target). Under Stress its instance plays `ONO_ISANXIOUS_SRVM1.set` with `ONO_GUNAIMBRE_PANIC_SRVM1.set` (`zd_player --breath`).

**In the engine** (`rabbids/player/playable_actor/playable_actor_breath.cpp`, `playable_actor.cpp`): the breath, the wall bump and the Stamina switch as above. MC_State is the enemy manager's (`rabbids/managers/enemy_manager.cpp`, since zombies stage 1, package 8): Normal with no aware zombie within 30 m (the Safe House room's cases), Stress from the frame after a zombie detects the player (`zd_player --breath`, regress.sh's `zombie_lose`); the anxious voice as above (`PlayableActor::zd_EnemyAttackFeedback` from `zd_BunnyController::engageDecide`, `anxiousVoice` in the actor's frame); the game flags aren't mirrored (T18); the stamina rumble is queued but the shipped PC descriptor has no curve, so it produces no pulse.

### Heartbeat [V]

At the start of `0x100DB340` (the actor's vt+0x48), every frame, on the list `+0xD2C` (its item at `+0xD3C`):
- health (`rabbids::Actor::m_Health`, `+0x1B4`, `0x10255200`) ≤ 0, or health / max (`+0x2C0`, `0x10255240`) ≥ 0.2: the list is stopped when it holds an item;
- otherwise, when the list's item is < 0 (never played, or stopped since): item 34 (`MC_Fol_HeartBeat_NoMoreLife`, the effects kit) into it. The list keeps the item after the sound ends, so it starts once per stretch below 20 %.

Its multi-player plays the set and the scene mix `Smx_NoMoreLife_HeartBeat.smx`, a mix snapshot. The set's time insert fades it: 0 dB until 4.9 s, −5.9 dB at 10 s.

**Health** [V]: `+0x1B4` is `rabbids::Actor::m_Health` (registration `0x10256C30`), `+0x2C0` its maximum (not a reflected field). The player's init (`0x100E72C0`) sets the maximum to `m_HealthMax_Story` (**100** in `PC_Actor.reflx`; the class has 200) and the health to it; health 0 is death (behaviour 2). So the heartbeat starts **at 20** (20 × (1 / 100) rounds just under 0.2 in floats: [gameplay/melee.md](gameplay/melee.md) 7.3). What lowers it: a zombie's punch (20 × the difficulty's coefficient), its bite (110), the fall damage, scripts ([gameplay/melee.md](gameplay/melee.md) 7).

**In the engine** (`rabbids/player/playable_actor/playable_actor_health.cpp`): the heartbeat as above, with the actor's health ([gameplay/melee.md](gameplay/melee.md) 7) and the fall damage (`0x100E77D0`: `Collision_GroundPaf.crv` of the fall's height, 0 below 3.75 m; a paf of type `0x400000` sent through `0x10010780` by `0x100DB340` on each frame on the ground, between the landing and the Entity's update, which then resets the fall's reference). The zombies' punches (pafs of type `0x1008001`) and bites (the health set directly, all of it when lethal) lower it since zombies package 9. `zd_player --paf` sends the player pafs to check it (Tools).

**Being attacked** [V] (`rabbids/player/playable_actor/playable_actor_attacked.cpp`; [gameplay/zombies.md](gameplay/zombies.md) 4.4): a zombie that prepares a grab or a punch holds the player's grabber or puncher slot (`+0xE50` / `+0xE54`, object references); another may attack only when the player isn't held (`+0xE4F`), the slots are free or its own, the time since the last grab (`+0xE60`, counted every frame from the init's `m_TimeAfterGrab_Invicibility`, 0.9 s) has passed that invincibility, and the first-person puppet takes pafs (`0x100DCF70`). The prepares open the dodge's window (`0x100E3130`: `+0xE4D`, the HUD's "Avoid" text with icon 4 for device type 1, else 5) and close it (`0x100DF170`); a dodge in it (`+0xE4C`) is taken at the decision (`0x100DF320`). A grab's paired action (`0x3D`) excludes the soft collision's bits 6 while it runs, and its exit after the bites and the throw-offs raises the weapon, releases the grabber, puts **the grab's level** (`+0xE5C`) up one (at most `m_grabBiteParams`' last; GrabBiteParams `0x100E8440`) and the time since the last grab to 0; the update (`0x100DB340`, after the invincibility's countdown) takes the level down one once that time passes the level's `m_timeToReturnToPreviousLevel` while the player may be attacked, and holds the hit screen's time at 10 while the level has `m_displayBloodScreen`. `PC_Actor.reflx` has one level (2 s, no blood screen), so the level stays 0 [V data].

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
| `physics::Interface` vt+0x1C / +0x84 / +0xBC / +0xF4 | interface | the ground ray; the interactions' line of sight (query mask 1) |
| `physics::Interface` vt+0x8C / +0xC4 / +0xC8 | interface | the crouch's headroom sweep (query mask 2) |
| `ACT_CurMBMoveGet` / `ACT_CurMBRotGet` / `ACT_NodeRatioGet` | 48 / 49 / 152 | the root motion (`0x10271FE0`, `0x1027E6E0`'s `0x1000` branch); the lowering's ratio |
| `OBJ_VecLocalToGlobal` | 1949 | the magic box's move into the world |
| `SKL_OwnerTranslationGet` / `Set` | 1499 / 1500 | the crouch's and landing's hips (`0x10077E10`) |
| `DYN_UnColAdd` / `DYN_UnColRemove` | 433 / 434 | an interaction's objects off the puppet's collision (`0x10272350`) |
| `OBJ_CustomBitsGet` | 1072 | a template's object bit `0x10` (no interaction) |
| `ZDE_OverlapBvPos` | 2406 | the crouch areas' volumes (`0x101060B0`), `m_InteractionOnlyInZDE` |
| `OBJ_MDFGet` + `TeXTs::DialogSDK` | 1105 + interface | the prompt's text (class 8, `0x10010D10`) |
| `DYN_CrossableSet` | 404 | the puppet's crossable mask, `0x40000002` (its init) |
| `DYN_ZDMTypeGet` | 447 | every DYN sphere off and on (`0x102723F0`: the ladder) |
| `MDF_ControlApplySet` / `MDF_GetType` | 652 / 655 | the DYN's apply off on a ladder (`0x1027FB50`); the table's visuals (class 3) |
| `OBJ_OldPosGet` / `OBJ_PosSetCut` + the object's vt+`0x1C` | 1116 / 1121 | the puppet's placement (vt+`0xD8`, `0x10275080`: a move from the old position) |
| `SKL_BoneExists` / `SKL_OwnerGet` | 1886 / 1890 | the ladder's `SnapBox1` (`0x10273E90`) |
| `SKL_OwnerSet` | 1893 | the IK's Spine2 (`0x10079530`) and the free look's `CamProp1` (`0x10076760`) |
| `TBL_NumShapeObjsGet` / `TBL_ShapeObjsGet` / `OBJ_MdfCountGet` / `OBJ_MdfByRankGet` / `VIS_DrawMaskSet` | 2693 / 2694 / 1110 / 1109 / 1693 | the body's depth range (vt+`0x14C`, `0x1007B210`: draw mask `0x100` on the shape objects' visuals) |
| `OBJ_IsRender` / `OBJ_CustomBitsGet` | 1099 / 1072 | an `InteractiveCallback`'s prompt: its object renders or has custom bit 2 (`0x1015DB70`) |

**In our `snd` module** ([formats/sound.md](formats/sound.md), The gamecode's interface): the gamecode's helper is the gamecode's (`rabbids/sound/sound_kit_player.h`) and plays through `slib::ai` (`snd::SlibAi`), `snk::Interface` (`snd::SnkInterface`) and the `SND_*` natives; `snd::ItemPlayer::play(list, kit, item, params, switchVar, switchValue)` does the same engine-side for `zd_sound --kit` (`params.owner` is the kit's switch owner, `params.position` the puppet's); `System::playKitItem` is `SND_Play`; `System::playing` / `stop`; `System::setParam(id, 0x6E + n or 0x96 + n, value)`; `System::setSwitch(owner, variable, value)`. The footsteps' volume and pitch (global 11), the landing volume (global 10), the breath (instance parameter 5) and the heartbeat's snapshot all work; `zd_sound --kit` plays them.

User-insert source 2 is the instance's own speed (its position's change per second, `0x5D5CE0`), so the caller must move the instances with the puppet (`System::setPosition` each frame, the engine's stand-in for `slib::ai` vt+0x90). **Which footsteps read what** (both through the same `PC_Fs_Male_Walk_Vol` / `_Pitch` curves): the walks whose parent is `PC_Fs_Male_Walk_{L,R}_MODEL` read global 11, the speed the puppet sets (in the Safe House: Concrete and Dirt, Metal_Hollow, Wood_Hard; also Metal_Sheet, Grass, Leaf, Wood_Creaky, Water_Deep, Mud, Flesh); the walks whose parent is `PC_Fs_Male_Walk_MODEL` (Carpet, Porcelain, Plastic; also Gravel, Sand, Metal_Hard, the fences and grids, Matress, Wood_Boomy, glass, junk, water, fabric, cardboard), every run (`PC_Fs_Male_Run_*_MODEL`), the walk / run foley and the crouch breath read the instance's own speed. Landings read global 10.

## Open questions

**Movement and camera**
1. **The single-player start.** How the game places the player in the Safe House at start or on respawn. Leads: the bed / REBIRTH cinematics, the save restore, callers of PlayableActor vt+0x58. `Player_Start_LD` stands in.
2. ~~Eye heights in play.~~ Answered: standing, 1.600 m and 0.200 m behind the feet (the idle `FPS_WAIT_W00`); `Crouch_Wait` plays the same animation, so the crouched eye is that plus the IK's crouch hips curves ([formats/animation.md](formats/animation.md) 5.5).
3. **Field of view check.** A retail capture in docs/engine.md matched 48.8°, but the default is 60° vertical: that capture probably used another FOV setting. Needs a capture at a known setting.
4. ~~**The camera-shake object**~~ Answered: there's none; the shakes play on the camera's own skeleton and move no view (Camera, Shakes).
5. ~~**The vault's timing and motion.**~~ Answered: the root motion (the `MagicBox` bone) of `FPS_CLMB_W00_Over` (1.71 m forward, 1.30 m up at the middle, 1.333 s) / `FPS_CLMB_W01_1m` (1.62 m forward, 1.03 m up, 1.0 s) ([formats/animation.md](formats/animation.md) 3.7), which the steering turns into the DYN's velocity (`0x10280320`; Vault and ladders, Root motion). Left: whether the game's player also lands on the Safe House sofa's seat (Vault and ladders, In the engine), which needs a capture.
6. **Runtime checks:** the mouse delta's units (DirectInput counts, probably). The vertical sign follows the code (away from you looks up). (The frame order is traced: Objects and frame order.)
7. DYN flags `0x40` / `0x200`; whether a cast hit's `+0x34` is a distance or a fraction (the headroom test compares it with 0.9 × the sweep's length, which is 1.0 m for the player, so the two agree there). (The speed-modifier list is the push's: Movement. The move command's target and the immediate turn are answered: Movement, Steering, and Camera, Pitch.)

**Flashlight and sounds**
8. **The `.reflx`-over-`.rflxi` merge.** Inferred from missing fields; the loader isn't traced.
9. ~~**Mesh-collision materials** (`0x645540`): which `.mat` (the collision object's or the visual's) and how `0x6457C0` maps a triangle to an element.~~ Answered (Footsteps, [formats/motion.md](formats/motion.md) 3.1): the hit body's MOTION component's own `.mat`, by the `.geo` element of the hit triangle (the triangles numbered across the elements, `0x6456A0`; the element's u16 at +4, `0x6457C0`); with the default mask the level art's render meshes (group 7), not the LD surfaces (group 0) [I: the library's mask test]. Left: the library's filter test itself and its hit order.
10. ~~A switch value without a child.~~ Answered: the switch multi-player starts no child (`0x5DB050`: `0x5EB9F0` returns −1), so a walk or run step on Material 50 NONE (one Safe House floor, `LA_Grd_LoU_DirtBandsTile01_DA`) is silent; the land switch maps 50 to `HOLE_For_SmpSwitch.set`, which has no playable file, so landing is silent too ([formats/sound.md](formats/sound.md), Multi-players).
11. **Unknowns:** ~~instance parameter 10 set on every puppet sound~~ (the helmet: it muffles the zombie voices' sets to a 1.5 kHz low-pass, [formats/sound.md](formats/sound.md), User inserts); flag `0x10000` on the spots; the wet-add counter.
12. **Buzz and Glitch:** whether scripts start them; they're dead in the player code.
13. **The torch's shadow casters:** whether the weapons cast into its map. (The arms don't and the lower body does when shown: Flashlight, Shadow. Its update order is answered: the end of the object pass, no lag; Objects and frame order, 4.)

**Frame order**
14. ~~**`AfterPhysics_CB`'s trigger**~~ Answered: the world's event 1 (`0x6056B0(1)` in `0x603290`, after the old-transform pass and MOTION's step), hooked by `0x1025CA20` through `ai::EngineInterface` vt+`0x4C` (Objects and frame order, 6).

**Breathing**
15. **The recovery breath's length.** `ONO_RUN_BREATREC_NORM_SRVM1.set` is a random sequence (mode 6) over 4 files with the loop region 0..0 once; SLib's sequence (`0x5E3FE0`) isn't traced ([formats/sound.md](formats/sound.md), Not exact yet). The engine plays 8 files (20.7 s in `zd_sound --kit`), longer than the low stretch and the refill after it, so the breath plays until the stamina is full and the list is stopped. If SLib ends it sooner, it restarts while low and stops sooner after.

## What the engine implements

Engine milestone 1, steps 1–12 below (September 2026; of 7, all; of 11, all but the jump, fall and U-turn sounds; of 12, all but the heartbeat). The gamecode is its own library, `librabbids.dylib` (`engine/src/gamecode/rabbids/`, one file per gamecode class), which reaches the engine only through the AI function table and the interfaces in `engine/src/abi/` ([engine.md](engine.md), The gamecode library); the objects, their DYN, skeleton and AI modifiers and the frame are the engine's. Every number comes from the reflection data; the code constants are the gamecode's (the ZDM centres of `0x1007B780`, the key table, the IK's 0.2 factors).

- **Data and objects** (`PlayerManager`, `0x102D93A0`'s chain): the engine loads `Mng_Player.obj` and `MNG_CharactersCycling.obj` into the world (their AIs, `rabbids::PlayerManager` and `rabbids::CharactersCyclingManager`, take their values: the key table, the model objects, the fixed part). The player manager copies `PC_Actor.obj` and `CineCAM_mesh.obj` into the world (`OBJ_Duplicate`: `rabbids::PlayableActor` from `PC_Actor.reflx`, `rabbids::CAM_PlayableActorCamera` from `CineCAM_mesh.reflx`), the camera following the actor, and makes the puppet as `0x102BC930` does: a copy of the survivor template (the Casual one, `Casual_First_H_M_Reg_Test.obj`: its skeleton `H_M_reg_Skelet.skn`) with `Player_Fixed_Part_First.obj`'s modifiers copied in by class and ID (its DYN `Puppet_HM_First($38D)_0.dyn` at 2, its AI `rabbids::HumanPuppetFPS` with `Puppet_HM_First($38D)_1.reflx` at 3, its action kit at 9, the ZDEs and MTNs, which do nothing yet). The puppet's init takes its skeleton and DYN (`OBJ_MDFGet`), hooks `Callback_Action_AfterApply` onto the action kit and sets the DYN's spheres; its apply rank is the actor's + 1, the camera's 50.
- **Input:** through `IO_KeyboardKeyPressed`, `IO_MouseButtonPressed` and `IO_MouseMove`, which read what the platform (or a scripted input) gave the engine's IO for the frame: the keyboard table (`m_PadMapping_KeyboardMouse`, 128 slots) through the DLL's slot → virtual-key table (`0x10355000`); the platform maps SDL's scancodes (the keys' positions) to Windows virtual keys. Keys to stick, W > S and D > A. The mouse: `IO_MouseMove` counts (macOS mouse deltas while captured, through SDL's relative mode), y negated unless inverted, × mouseMul (102.195 at 50), × 3.3333334e-05, × padS. Option defaults 50 / 50 / 60, invert off.
- **Controller and behaviours** (The actor's behaviours): the actor's frame (`PlayableActor::zd_Update`, `0x10251910`); the controller's machine (`player_controller`, `state_machine`: states 4, 6, 7 (the ladder's input), 8, `0xB`–`0x11`, their transitions and the two-tick start); the explore state (`playable_actor_explore.cpp`): the move input as above (tweak 0, every curve), the look input's mouse part, the events, the stamina's refill; the behaviour manager (`behaviour_manager`, the table of 53 ids in `behaviour_table`) with the walk `0x18`, stand-still `0x1B`, run `0x2D`, refill `0x3C`, the arms' `0x12`, `0x48` and the interactions' `0x34`, `0x44`, `0x45`, `0x46`, `0x49`, `0x4B` (`behaviour_*.cpp`); the move command (`entity_command`), merged per part and resolved into the puppet's target; the gait switch with the running zoom's curves, the stamina; the weapon's lowering and raising as far as the arms go (`playable_actor_weapon.cpp`: 49 and 30, no weapon object).
- **Interactions** (Interactions, Crouch, Slide under, Vault and ladders): the level's crouch areas, obstacles, slide areas and ladders run in the engine's world (deviations.md T22); `rabbids::InteractiveObjectsManager` (selection, scoring, pick, the prompt's show and hide), run by `rabbids::AIManager` before the objects; `rabbids::InteractiveTemplate` (registration, the press, CanInteract, the line of sight, the use, kept general for the other classes: doors build on it, [gpe/doors.md](gpe/doors.md)); `rabbids::CrouchArea`, `rabbids::ObstacleLow`, `rabbids::SlideArea`, `rabbids::Ladder` with its two `rabbids::InteractiveCallback`; the actor's `StartInteraction` (types 1 to 6; 7 and 8 not yet) and its follow mode 2 on a ladder; the prompt through `rabbids::StringStruct` and the engine's `txt` (the `.txd` / `.oli` reader, `TeXTs::DialogSDK`; deviations.md T36) to the HUD (`rabbids::zd_Hud`, [formats/fire.md](formats/fire.md) 7), which FIRe draws in play and `zd_player --interact` / `--hud` print (deviations.md T35); the crouch mechanics in the puppet (`human_puppet_fps_crouch.cpp`), the root motion and the ladder's kinematic move in the steering, the puppet's placement (vt+`0xD8`), its crossable mask, its DYN spheres' switch, the body's depth range following the weapon (vt+`0x14C`) and the ladder's free look in the IK.
- **Doors** ([gpe/doors.md](gpe/doors.md) 12, stages 1 and 2): the level's doors run in the engine's world, their draws and collision objects following their matrix (deviations.md T26); `rabbids::Entity`, `rabbids::Door` (its state machine, the use and the bash, the opening and closing motions, the sounds of its kit, its sound-field bind's open level, its stops' zone query and the stuck actors' placement, `PlayableActor::placeAt`), `rabbids::DoorBlocker` (whether a lock holds the door, and on which side), the door's `InteractiveCallback` with behaviour `0x35`, the empty `Crossable_Gen` and `ScannerPickable` (deviations.md T27), and `rabbids::SoundManager` with the fields' `rabbids::SoundAreaForManager` (T28). `zd_player --doors` prints the doors' states and their stops' zone; `--fields` the sound fields.
- **Puppet and steering** (`HumanPuppetFPS`, `Steering`): the turn (at once) and pitch, the ground timer (`+0x234`, which the move input's "in the air" reads), `GoTo` to the command's target (radius, cruise and arrival speeds) / no command / the max-speed clamp, who has a command (`0x10272BF0`), the sight steering's exact and rate-limited branches, the root motion (`0x10280320`) and the special states, `ApplyToDyn` every frame with the ground snap (its ray hits the COB meshes: deviations.md T8), the ZDM centres and 10 iterations at spawn; the IK's camera part (the crouch's and landing's hips, run roll, pitch × the view mode's blend with the neck shift) on the animated pose, set into the skeleton as the game does, on Spine2 (`SKL_OwnerSet(Spine2)`, `0x10079530`), so the arms and `CamProp1` under it follow the view. Not yet: the parts that move only the arms (strafe tilt, rotation lag, the `_Camera` curves, the hand IK, which needs a weapon, the forearms' look-at, the deep-water shoulders).
- **Animation** ([formats/animation.md](formats/animation.md) 7, stage 1): the puppet's action kit (`HumanFPSActionKit.ack`) plays its action tree into the skeleton every frame through the Edge job (`act`, `edge`, `anim`); the puppet's actions (`rabbids/puppet/puppet_actions.cpp`): the tree (one action node), `PlayAction`, the per-frame request (`0x10273880`) and the weights of 38, 39, 44 / 53, 211 (`0x1007A8A0`: the speed, the gait's maximum, the stamina through the Rest and Run curves, `m_Crouch_SpeedFactor`); the generic actions through the puppet's map (`generic_action_map`, `0x10074D10`, `0x100D14C0`); the IK works on the animated pose. The arms' behaviour `0x12` asks for 38, 39, 210 and 211 ([formats/animation.md](formats/animation.md) 5.4), the run's start for the rush (generic `0x2002E`, then `0x2002F`), the interactions for theirs.
- **The first-person body** ([formats/visual.md](formats/visual.md#the-first-person-body)): the puppet's table (`tbl::Modifier`) wears the shape the survivor's `rabbids::Shape_Manager` sets (`TBL_NumShapesGet`, `TBL_SetShape`; shape 18 stands in for the save's, deviations.md T19), which copies the arms and lower body into the world, binds them to the skeleton and keeps them at Spine2 and Hips; the manager hides the lower body (`TBL_ObjGetById`, `OBJ_ControlRenderSet`, `OBJ_ControlApplySet`) and the puppet's vt+`0x54` shows it again for signal list 6000 or the custom flag `0x10` (`human_puppet_fps_lower_body.cpp`). The arms draw skinned on the animated skeleton (their palette from its matrices every frame), in the G-buffer with their depth range, lit like the level's dynamic objects (SH at the Hips, the deferred lights and the torch), and cast no shadow. In the idle, walk and rush they stay below the screen (the pitch carries them, The pose in visual.md); `zd_dump --skin` checks the skinning in the bind pose. The untraced parts are deviations.md T20 and T21.
- **Camera** (`CAM_PlayableActorCamera`): the head frame, orthonormalised; the focal zoom · `m_Focale_Current` · 60 · 0.017453292, clamped to 0.05..2.8.
- **Torch** (`PlayableActor`, `playable_actor_flash_light.cpp`): all of Flashlight but the HUD and the stimulus, its On / Off sounds included (Flashlight, In the engine).
- **Sounds:** the puppet's sound helper (`rabbids::zd_SoundKitPlayer`, `0x10039B30` / `0x10039F00` / `0x1003A1C0` / `0x1003A4C0`) on the kits the puppet copies from the survivor's sound bank object (`rabbids::SoundBankObject`; the tools load `PC_SoundBank_Male_01.obj`, deviations.md T10), and the actor's vt+`0x98`. Through them: the torch's On / Off; the footsteps (`human_puppet_fps_footsteps.cpp`: `0x10075D60`, `0x102745D0`, `0x10274760`), their surface through `rabbids::GMatManager`'s ground ray (`0x102A9050`; `Mng_GMat.obj`, loaded by the tools, T10) and the MOTION stand-in's surfaces (T16), sound global 11 (`0x1007AEC0`'s end); the animation's sound signals (`puppet_signals.cpp`, `0x10271420`, from the actor's `AfterPhysics_CB`, which the world's event 1 runs and which also makes the actor's object follow the puppet); the walk behaviour's first-move foley and crouched breath (voice 15) (`behaviour_walk.cpp`); the crouch's `PC_Fol_Crouch` (74) and voice 14 from CrouchIn, 74 again from Crouched's exit; the landing with global 10 (`playable_actor_landing.cpp`); the breath (`playable_actor_breath.cpp`, `0x100E0D60`: the run and recovery breaths with the stamina as instance parameter 5, the wall bump's voice) and the Stamina switch (`0x100E09F0`), MC_State from the enemy manager, the anxious voice (voice 4, from a chasing zombie's engage decision) (Stamina and breathing). Not yet: the heartbeat (it needs health: Heartbeat), the jump, fall and U-turn sounds (their triggers aren't implemented), water, the rain's wet add (deviations.md T17).
- **Frame** (the engine's object pass, `wor::Objects::pass`), in the game's order (Objects and frame order): the actor (rank 10: the controller reads the input and commands the puppet); the puppet (11: its DYN applies with the level's collision objects and last frame's speed; its AI: the ground timer, the turn and pitch; its action kit, which plays its action tree into the skeleton's bones, then the AfterApply callback: steering, DYN values, IK, with TIME's dt, then the head joint cached for the torch); before them the kit world's `rabbids::AIManager` (the interactive objects' manager: the selection); the kit's managers and the level's templates (32: the registration, the E press); the camera (50: the head frame through `SKL_GlobalGet`, set as the camera object's matrix, then viewport 0's focal and view); the user manager's listeners at the pass's end (the torch); then the old-transform pass, which gives each DYN its owner's transform for the next apply; the world's event 1 (the actor's `AfterPhysics_CB`: its object follows the puppet, the puppet's animation signals play); the render pass over the objects' modifiers (vt+`0x3C`: the action kits drop the signals that ended); and the flush of the objects' changes (the torch's lights take its matrix). The controller still reads the puppet's axes, which are what the actor's are after the follow. `zd_viewer --play` spawns at `Player_Start_LD` and renders viewport 0; dt is TIME's (1/60 on the first frame, at most 0.1666661 s).

Checked with `zd_player` (60 fps, from the spawn; docs/engine.md):

| Check | Result |
|---|---|
| W, 2 s | held from the spawn, the input is read from the third frame (the controller's start, The actor's behaviours), when the DYN has its ground report; the steering's speed then +0.2 per frame (12 m/s²) to 2.598 at 0.25 s, then the start ramp (`SpeedCoefFromTimerSinceMoved` 0.6 → 1): 2.676 at 0.267 s, 2.94 at 0.383 s, **3.000** from 0.467 s. The body moves at each speed a frame later (the DYN applies last frame's). (Read on the first frame, as before the controller's machine, the first speed was 0.187: no ground report yet, so the move input slewed the accel scale toward the air's 0.3) |
| D / A, S, W+D, S+D, W+Shift | **2.548**, **2.325**, 2.770 (53° off forward), 2.419, **4.900** m/s |
| Letting go | Shift: 4.9 → 3.0 in one frame (the walk gait's maximum clamps the speed, `0x10280A50`); W: −0.308 per frame (18.5 m/s²), stopped in 10 frames, idle once the blended stick is under 0.1 |
| Stairs | The Safe House subway stairs are a 34.8° ramp in collision (`DEC_TOPO_Subway_Stairs`). Walking down from the top: 8 frames at most without a ground report (the snap pulls the body back after the 0.1 s grace), no landing (was 24 frames and the landing's 0.20 m eye dip); running down: at most 9 (was 50, a 0.36 m dip). Walking and running up: no frame off the ground, as before |
| Strafing | D, then A: 2.548, 2.239, 1.738 (the braking branch, Movement), 1.429, … 0.195, then −0.114, −0.314, … (+0.2 per frame); D turning right at 5 counts a frame (1.02 rad/s): 2.548 m/s, 88.3° right of the view (90.2° without turning: the animated `CamProp1` is turned about 0.2°, the bind pose's 0.24°), the move lagging two frames of turn |
| Stamina | 1 → 0 in 8.0 s of sprint; the refill starts 2 s after the run's end (and a frame: its behaviour starts on the explore's next tick), walking or standing, full 5 s later |
| Mouse | +1 count x: yaw −0.1952°; −1 count y: pitch +0.0034 rad; pitch stops at +1.0 and −1.35 |
| Eye | feet (−83.720, −5.064, 57.913) + the idle's `CamProp1` (−0.0001, −0.2001, 1.6000) turned by the sight: eye (−83.714, −5.264, 59.513), 1.6000 m up and 0.200 m behind the feet (the spawn's frame, before the first apply, still has the bind pose's 1.6596 m); walking at 3 m/s it bobs 1.5933–1.6400 m and sways ±1.5 cm over 1.072 s, at 2.325 m/s (S) 1.5959–1.6340 and ±1.3 cm over 1.209 s, running (the rush) 1.5662–1.6742 and ±7 cm; standing and looking fully down (−1.35) it settles at 1.4438 m (0.156 m down) |
| Animation | every frame of standing, walking at 3 and 2.325 m/s and running puts `CamProp1` within 1e-6 m of `tools/zombi/animation.py` (its job and its tree; [formats/animation.md](formats/animation.md) 7) |
| Field of view | 60.000° (π/3 in float); 54.545° after 0.6 s of sprint (zoom 1.1), 56.1° at 0.5 s |
| Footsteps | step delays at the keyboard's speeds, against `FPS_FootstepsDelays.crv`: S 2.325 m/s every 35 frames (0.5788 s), D 2.548 every 32 (0.5322), W+D 2.770 every 30 (0.4928), W 3.000 every 28 (0.4600), running 4.900 every 19 (0.3090); left and right alternate; the speed-timed foley 3 frames (0.05 s) before each step but the first after the spawn; turning in place at 4.088 rad/s (20 counts a frame) a step every 13 frames (0.2042 s), every second one a scuff. From rest (W at frame 31): the first-move foley at frame 31, the first step at frame 60 (its forced step lost, known-bugs.md #30). Sound global 11: 2.9998 walking, 4.8997 running, 3.6354 climbing the stairs (the speed has the vertical part), −4.0878 turning in place |
| Aimed footsteps | `player_aim_footsteps` with a pistol: the `FPS_Aim_MOV_W01` signals add surface steps and foley to the speed-timed sounds. The material changes from Dirt on debris to Concrete and Metal_Hollow on the stairs; the near-paired steps at frames 203/205 and 283/285 are visible in the sound log. Retail audio at the same place remains to be checked. |
| Surfaces | `zd_player --sound` prints the Material each step read: 4 Concrete on the lino and HUB floors (`LT_Floor*`, the spawn), 1 Dirt on the floor debris and cardboard props (`PFB_Pr_Gen_Sta_Drt_*`), 30 Carpet in the travel agency (`LT_Floor01TravelAgency`), 7 Metal_Hollow on the treads of the stairs to the hall (`StairsToHall`, `LT_Stairs.mta`); the walk switch plays the concrete set for Dirt and Concrete, `Heavy_Walk_Carpet` on carpet, `Walk_L_MtlHollow` on the stairs |
| Animation foley | two `PC_Fol_Walk` per step while walking (vr02's then vr01's, 1–3 frames apart at 3 m/s, e.g. L at frames 64 and 65 after the step at 60, W from frame 31: 38 starts at frame 33, once the measured speed passes 0.05 m/s), none while running (the rush has no signals). A bump that stops the body (the speed under 0.05 m/s for a frame) has the arms' behaviour ask for 39 and then 38 again, which restarts the walk's animation and its foley |
| Landing | dropped from 1.46 m above the spawn's floor: 36 frames in the air, the landing on the next frame (the actor reads the puppet's ground timer of the frame before): `PC_Fs_Male_Land_Concrete`, global 10 = 1.4586 m |
| Breathing | `zd_player --breath` (regress.sh's `player_breath`), W+Shift from the spawn: the explore's run event at frame 3 (its first input), the run behaviour at frame 4 (the tick after), the run breath (`ONO_RUN_BREATH_NORM_M1.set`) at frame 5 with parameter 5 = 0.9979 (1 − 0.125/60), −88.1 dB of user insert, then −18.8 dB at 0.5 s (st 0.940), −8.3 at 2 s (0.752), −2.6 at 4 s (0.502), 0 from 7 s; the Stamina switch 1 from 4 s, 2 from 6.5 s, 3 from 7.5 s. The wall across the room at frame 105: the bump's voice (`ONO_RUN_COLLISION_SRVM1_NORM.set`) at frame 106, once. Stamina 0 at frame 483 (8.0 s), the low flag with it; frame 484: the run ends, the recovery breath (`ONO_RUN_BREATREC_NORM_SRVM1.set`) replaces the run breath. The refill from frame 606 (2 s), the low flag cleared at frame 651 (st 0.153), the latch cleared at 652; the recovery breath plays on to full stamina (frame 905: 301 refills of 0.2 · 1/60 in float) and is stopped at frame 907, its fade-out over 3 s. A 115-frame sprint back from full stamina (st 0.7604): the run breath from frame 978, a bump at 1088; walking, it plays on while the stamina refills (from frame 1213) and is stopped at frame 1285 (full), ended at 1302. MC_State 0 throughout. (Each frame here is 3 later than with the run started on the first frame, as before the controller's machine; the second sprint's 1 later: the run behaviour's tick) |
| Anxious voice | `zombie_chase_breath`: `Roaming_00` detects the player standing at (−5.01, 8.13) and chases him (engage, state 5, by frame 180); the anxious voice (item 4: `ONO_ISANXIOUS_SRVM1.set` with `ONO_GUNAIMBRE_PANIC_SRVM1.set`, MC_State 1) starts at frame 182 and its list is stopped at frame 372, as the zombie leaves the chase for its prepare punch (state `0x1A` by frame 380) |
| Crouch area | `player_crawl` (Crouch, In the engine): E at frame 31, CrouchIn at 37, Crouched at 70 with the eye at 0.7983 m, 1.5 m/s crouched, the 1.21 m tunnel passed with the head and torso spheres off, the stand-up at x ≈ −0.87 (frame 394), the eye back at 1.59 m 0.33 s later, 3 m/s again |
| Vault | `player_vault` (Vault and ladders, In the engine): 232 from frame 167, the feet on the magic box's path within 0.7 mm to 1.30 m up and 1.619 m forward, then on the sofa's seat (0.381 m) until the action ends (frame 249), on the floor at frame 264; the arms drawn on every frame (`safehouse_vault_arms`) |
| Counter | `player_counter` (Vault and ladders, In the engine): over the shop's counter through its crossable box, the feet on the floor past it at x −57.086 |
| Crouch cycles | `player_crouch_cycles`: into the crouch area and back out five times: the action tree back to 3 nodes crouched and 5 standing between the transitions, and no live sound at the end (the crouched breath stopped) |
| Slide | `player_slide` (Slide under): 349 from frame 45 to 146, the feet on the magic box's path within 0.8 mm (1.963 m), the eye down to 0.77 m, out at y 1.231 |
| Doors | `player_door`, `player_door_back`, `player_door_push`, `player_door_locked` ([gpe/doors.md](gpe/doors.md) 12): the bedroom door opens away from the player in 55 frames (Open_Start on the frame after E, Open_Stop at 90°) and closes in 41, from either side; closed onto the player standing in its arc it carries them back through the doorway (1.07 m); a door barricaded on the other side says "Locked Door" for 1.5 s and rattles |
| Ladder | `player_ladder` / `player_ladder_down` (Vault and ladders, In the engine): up, action 49 completes before 310, the rungs 0.205 … 1.705 m, the exit 315 onto the top at z 4.000; down, action 49 completes before 321, then 313 / 314 to rung 1 and 322 to the floor at z 0.085; the free look's limits: 23° right for the mouse's offset of 0.3 rad, 70° up, 33° up looking down |
| Ladder with a weapon and pull-down | `player_ladder_armed`: with a handgun, E at frame 31 runs action 49 through frame 50 before 310 is active at frame 55. `player_ladder_unfold`: the Palace type 3 ladder plays `GPE_Ladder_Mtl.set` at frame 33; `palace_ladder_unfold` shows the two parts lowered. Both stand on the secret corridor's floor beside the hatch, in `M06_PalacetoPalaceSAS1` (since 2026-10-07; they stood on the folded ladder's own collision in `MBukPaPa_TopoDAY`, which has no floor collision there, with the eye 0.2 m above the corridor's 5.5 m ceiling: once the interaction's line of sight (`0x102B5630`, query mask 1, `0x102B60F4`) met the render meshes as the game's does, a beam of `SecretCorridor01`'s render mesh at the ceiling hid the ladder from there; on the floor the prompt, the use at frame 32 and the sound at frame 33 are as before). |

The Phase 1 player check ran `tools/regress.sh --texts` and `--renders` against a build of its starting commit. Four text cases changed as intended (`player_ladder`, `player_ladder_down`, `player_ladder_armed`, `player_ladder_unfold`); all other text cases matched. The Palace unfold render changed by 9,133 pixels (the sliding parts); every other render that produced an image matched, apart from a 13-pixel variation in the optional `gs_park_ao_lyngame` case, within the 300-pixel threshold. Six existing `--map` render cases (`safehouse_map`, `buckingham`, `supermarket`, `safehouse_tiles`, `fire_hud`, `fire_battery`) produced no image in either build because their path resolved to zero worlds in this data set; the comparison tool currently skips missing outputs when both sides are absent.

Not implemented yet: the other interactive classes, the doors' later stages (the sound-field door, the zones' queries, the locks, streaming, zombies: [gpe/doors.md](gpe/doors.md) 12), the U-turn (V), jump, water, the pad, the rest of the animation's stage 2 (idle variations, the signal lists other than the sounds, footsteps, 1001 and the lower body's; [formats/animation.md](formats/animation.md) 7), the IK's arm parts, the fire-arms and the pickups and inventory (the health, the heartbeat, the cricket bat with its aim and swing, and the shove are: [gameplay/melee.md](gameplay/melee.md) 12), the option menu and saved bindings. Temporary differences are in [deviations.md](deviations.md).

## Implementation order (milestone 1)

Physics has its own order in [formats/physics.md](formats/physics.md) (COB data → DYN core → broadphase → player glue → max-step reaper → moving COBs → zones → MOTION). Around it:

1. **Data readers.** A reflection reader with the class-default merge, keyed by the name hash ([formats/reflection.md](formats/reflection.md)): `PC_Actor.reflx`, `Puppet_HM_First($38D)_1.reflx` (reached through the fixed part, as the game does), `CineCAM_mesh.reflx`, `Mng_Player.reflx`. The `.crv` curves through `k3d::Curve`; the `.dyn`; the `.skn` for `CamProp1`'s bind matrix.
2. **Input** (platform): the virtual-key table and the slot → action lists from `Mng_Player`; action states (held / pressed); keys to stick (W > S, D > A); the mouse delta × mouseMul / 30000 × padS with the invert flag; option defaults 50 / 50 / 60.
3. **Controller** (the explore state): the move input exactly as above (tweak index 0, every curve), running on held Shift with stamina, the look input (yaw on the actor, pitch clamped to +1.0 / −1.35).
4. **Puppet and steering** into the DYN (accel 12 / decel 18.5, max speed by mode, the DYN values every frame).
5. **Camera:** eye = puppet × the animated `CamProp1`, with the procedural pitch and neck shift; the crouch hips offset and landing curves; run roll; 60° vertical (π/3 exactly) × `m_Focale_Current` × the running zoom. The animations are [formats/animation.md](formats/animation.md) 7's stage 1 (done; T1 retired).
6. **Spawn:** `--wog M01M02_SafeHouseRoomSASS`, feet at `Player_Start_LD`.
7. ~~**Interactions:** the `InteractiveManager` candidate test and E; crouch areas (CrouchIn / Crouched, the hips curves, the collider shrink, × 0.5 speed, automatic stand-up); obstacles' selection, frame and prompt, the vault's root motion.~~ Done, with the actor's behaviours (Interactions, Crouch, Vault and ladders), then the slide areas (Slide under), the ladders and the doors' stage 1 ([gpe/doors.md](gpe/doors.md) 12). Left: the other interactive classes and the doors' later stages.
8. ~~**Torch as data:** `PC_SpotLight.obj` and its seven lights at `CamProp1` with the offset and slerp rule; an intensity hook per beam, low beam at start, the specular light always on; the regular spot shadow (level 2). Then remove the viewer's `setTorch`.~~ Done (Flashlight, In the engine).
9. ~~**Torch logic** mirroring `0x100E36F0`: battery, blink curve, input timing (0.25 s), SetOn / SetBeam, the curve modes behind a script-style API.~~ Done.
10. ~~**The `snd` additions** (bank items, switch variables, instance parameters, pitch, mix snapshots), then the torch's on/off sounds.~~ Done: the gamecode's sound helper, the puppet's kits and the torch's On / Off (Flashlight, In the engine).
11. ~~**Footsteps** (speed-timed, alternation, foley; the surface from a down-ray, global 11 = speed), then landing, jump and crouch sounds (global 10 = fall height) and the first-move foley.~~ Done (the crouch's with step 7: enter `0x100F70D0`, item 74 and voice 14; exit `0x100F92D0`, item 74) but the jump sounds, whose trigger isn't implemented (item 10 in `0x100DD520`, item 5 without a Material in `0x100DD480`), and the fall's voice (24, `0x100F79D0`) and U-turn (77, `0x100F8410`); plus the animation's sound signals (Sounds).
12. ~~**Stamina and breathing** (MC_State Normal until there are zombies)~~ Done, with the wall bump's voice (Stamina and breathing; MC_State: deviations.md T18). The heartbeat and its mix snapshot came with the health (Heartbeat; [gameplay/melee.md](gameplay/melee.md) 7).
13. **With zombies:** ~~the enemy manager's globals, Stress (MC_State), the torch stimulus~~ (zombies stage 1, package 8, with the smell and noise stimuli), ~~health and the heartbeat~~ (melee stage 1); ~~the anxious voice (`+0xCC4`)~~ (Stamina and breathing).
