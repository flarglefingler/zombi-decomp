# The mover: `rabbids::AI_Mover`

The gamecode's moving platforms, doors, grilles, cages and fans: an AI instance that slides or turns a list of objects, or takes them to a waypoint. What the class does frame by frame, which of it the shipped data reaches, and how the engine's checks hold it to the DLL.

**Conventions** (as in [doors.md](doors.md)):
- Addresses `0x10xxxxxx` are in the gamecode (`Rabbids.win32.f.dll`).
- [V] means read in code or data; [I] means inferred.
- `M+0x…` is a field of the mover (class `0xDE59D95A`, registration `0x1014A270`, 0x250 bytes), `I[n]` the `n`th 32-bit word of one of its objects (`rabbids::AIMovabaleObject`, 0xD8 bytes, the list at `M+0x230`, its count at `+0x234`).

## 1. The class [V]

| Field | Offset | Meaning |
|---|---|---|
| `m_ReachType` | `M+0x1A8` | 0 takes each object to a waypoint (the reach, `0x10148FE0`); 1 slides it and/or turns it (`0x10149370`, `0x101491B0`). The update tests `< 1` |
| `m_PointA`, `m_PointB` | `+0x1AC`, `+0x1C8` | `rabbids::SoundAtPoint` (`m_SoundIDPlay`, −1 none), each with a sound list (`+0x1B0`, `+0x1CC`) and a played flag (`+0x1C4`, `+0x1E0`) |
| `m_Timer_WaitingAtPointA` / `B` | `+0x1E4`, `+0x1E8` | the wait after reaching A / B |
| `m_ObjectToReach_Obj`, `_Time` | `+0x1EC`, `+0x1F4` | the shared waypoint and the leg's time (reach) |
| `m_Translation_Direction`, `_Distance`, `_Speed`, `_SpeedBack` | `+0x1F8`, `+0x204`, `+0x208`, `+0x20C` | the leg in the object's frame; the speed back is the speed when it is not above 0 |
| `m_Rotation_AxeAndDegre`, `_Speed`, `_IsContinue` | `+0x210`, `+0x21C`, `+0x220` | the turn in degrees about X, Y, Z (the first of Z, Y, X that isn't zero is used), its speed (degrees a second) and whether it goes on the same way |
| `m_TranslationRotationObjToReach_Cycle`, `m_CountCycle` | `+0x224`, `+0x228` | the cycles to make: −1 endless, 0 one leg, n a cycle of there and back n times; the value 2 reads `m_CountCycle` |
| `m_ObjectsMover` | `+0x230` | the objects; an empty list moves the mover's own object (`0x10149A10`) |
| `m_IsAutomaticStart` | `+0x23C` | the move flag at the init |

Runtime: `+0x240` the leg length squared, `+0x244` the point the next sound is for (1: A), `+0x245` a rotation is set, `+0x246` a translation is set (a direction, a distance and a speed above 0; both are 0 in a reach), `+0x247` moving, `+0x248` has updated, `+0x24C` the cycles to make.

An object's words: `I[0]` the object, `I[2]` its own waypoint (reach), `I[4]` / `I[0x14]` the legs' two matrices (reach; the translation's two ends are the translation rows of the same two blocks), `I[0x24]` the reach legs left (`m_ObjectToReach_CurrentCycle`), `I[0x25]` stopped, `I[0x26]` the elapsed time, `I[0x27]` the translation legs left, `I[0x28..0x2A]` the unit direction of the leg, `I[0x2B]` the rotation legs left, `I[0x2C]` the turn is on its way back, `I[0x2D..0x32]` the target and running angle of Z, Y and X, `I[0x33]` the end of a leg (`m_IsAtHalfCycle`), `+0xCD` the translation is on its way back (the speed back), `I[0x34]` the wait left (`m_Timer_OnPoint`), `I[0x35]` the point it is at (`m_IsPointA`, **kept** by a start: the data's value, 1, is only the first).

## 2. The frame [V]

`0x101481B0`: the entity update, then (moving) `+0x248` set and the objects walked (`0x10148E80`). For each object:

1. a wait left runs down by dt and nothing else happens (`I[0x34]`);
2. the point sound for `+0x244` is played once (`0x10148C80`: it stops the other point's, sets the played flags; no sound id leaves both flags clear);
3. a leg's end (`I[0x33]`) toggles `+0x244` and the object's point, sets the wait to the new point's, and clears the flag;
4. the reach (`0x10148FE0`) or, in a move, the translation (`0x10149370`) and the rotation (`0x101491B0`).

**Start** (`Exec_Move(1)`, the init): the sounds' flags and lists cleared, `+0x244` back at A, the cycles to make read (`0x10148B90`), then for each object its waits cleared and:
- reach (`0x10148470`): the flags cleared, the legs `0` (no cycle) or `cycles × 2 − 1`, the object's matrix and the waypoint's (the entry's own, then `m_ObjectToReach_Obj`, else the object);
- a move (`0x101487F0`, `0x10148560`): the legs likewise, the object's matrix twice, the speed back, and for a translation the leg (the direction scaled to the distance, turned into the object's frame by the matrix's rows, scaled to the distance again; the end that far from the start; the unit direction); and the turn's targets (degrees × 0.017453292) with the running angles at 0.
An object that can't be found switches the mover's own object off (`OBJ_ControlApplySet`) and ends the start.

**Reach** (`0x10148FE0`): the fraction is the elapsed time over the leg's time *before* this frame's step. With no leg left (cycles counted) the object is flagged at its end and stopped. Otherwise the clock advances and the object is put at the fraction (rotation by slerp, position by lerp, no easing curve) or, past the leg's time, at the end, where the leg ends (`0x101482F0`): the flag, a leg less (cycles counted), the clock to 0, the two matrices **swapped** (so the next leg goes back; an endless mover goes to and fro, a cycle is two legs). **A reach's last leg is followed by the stop one update later, which flags the end again**, so the point toggles twice and the sound state ends where it began.

**Translation** (`0x10149370`): a leg left (or endless cycles), a distance and a direction; the object advances `direction × speed × dt` (the speed back on the way back); past the leg's length it is put on the end, the ends swap, the direction turns round, the legs fall (cycles counted) and the end is flagged.

**Rotation** (`0x101491B0`): the speed is `m_Rotation_Speed`, or, with a translation, the angle over the translation's time `distance / speed` (the turn and the slide end together); the step is `speed × 0.017453292 × dt`, negative on the way back unless the turn is continuous and negative for a negative target. The running angle grows by the step's size; the object turns by the step about its Z (sight turned about the banking), Y or X (`0x10149800`, `0x101496E0`, `0x101495C0`). Past the target the running angle is reset to 0 (the overshoot is not carried), the end is flagged, the rotation legs fall (**even for endless cycles**) and the way flips.

## 3. The methods [V]

The DLL registers five. `Exec_Move` (`0x101482A0`) sets `+0x247` from its parameter (`rabbids::MoveParam {m_Move}`, or the first word of an SCR call's stock) and starts on a 1. `Test_IsOver` (`0x10148E00`) is true when it has updated, the cycles are not endless and the last object's counter (the reach's, the translation's, or with a rotation and no translation the rotation's) is below 0. `Test_IsMoving` (`0x10148D70`) is true when it has updated and the same counter is not below 0 (always, for endless cycles) — it doesn't read `+0x247`, so a stopped mover still reads as moving. `Test_IsAtHalfCycle` (`0x10148D50`) is the last object's flag of a leg's end, true from the leg's update to the next one. `Exec_HideObjectMover` (`0x10148200`, `rabbids::MoverHideParam {m_Hide}`) calls `OBJ_ControlRenderSet` on every object with the parameter's byte as it stands.

The data calls `Exec_Move` (46 triggers, three of them stops: `AI_Mover_5`, `AI_Mover_6` and `AI_Mover_TheCage` get `m_Move=0`) and `Test_IsOver` (3 triggers); nothing calls the other three. [V, `tools/data_census.py`, [census](../formats/census.md) 1]

## 4. The data [V]

104 instances; (reach type, cycles, continuous rotation, automatic start): (1, −1, 1, 1) 39 (fans, the jammers' spinning heads, `Elice02`), (1, 0, 0, 0) 33 (lift, doors, grilles, drawers, cages: one leg, started by a script), (1, 0, 0, 1) 16 (the same started by being applied), (0, 0, 0, 0) 11 (the hidden door, the lift doors' reclose, the final cage, the planks), (0, 1, 0, 1) 2 (the Front Gates container doors: the owner reaches itself in two legs), (1, −1, 0, 1) 2 (`WP_Finish_1`: a translation and a turn together, a wait at A), (0, 0, 0, 1) 1. An object updates only while its sector is active and its object and AI modifier apply, so most of them stand still until a sequencer applies them.

## 5. In the engine

`rabbids/gpe/mover/ai_mover.{h,cpp}` is the DLL's state machine with the object's words as fields and the single-precision order of the operations kept. The value that is not traced is the translation's default direction (taken as the zero vector, which the class defaults hold). `ZD_MOVER_TRACE=<hex key text|1>` prints, to stderr, each start, stop, first update, leg end and point of the movers whose object's key contains the text. `ZOMBI --headless --call OBJECT,CLASS,RANK,METHOD,ARG,T[,PERIOD]` makes a script call by hand (`zd_ScriptMethodCall`, the SCR call's 0x8C-byte stock), `--object-state` / `--object-matrix NAME[,NAME]` list the objects' places and axes.

`tools/check_movers.py` (regress case `movers`) holds each combination to a single-precision model written from the decompiled functions, on the shipped objects in their levels:

| Combination | Object, level | What it checks |
|---|---|---|
| (1, −1, 1, 1) | `Elice02`, `M00_Nightmare` | 15° a frame, a leg's end every 25 frames (the running angle passes 360° in 25 steps), `Test_IsAtHalfCycle` pulses, never over, always moving; `Exec_Move(0)` holds it, `Exec_Move(1)` turns it again |
| (1, 0, 0, 0) | the Ravens Flat lift, `AI_Mover_ASCMotion` | still until started; 2 m/s up to 0.3 mm of the model; a stop freezes it (`Test_IsMoving` stays true); a start goes on from there |
| (1, 0, 0, 1) | `AI_Mover_Door_Left_AscLeft`, Ravens Flat | starts by itself when applied; 1 m along the door's sight at 0.25 m/s; the leg ends in update 241, the point in 242; `Test_IsOver` from the end |
| (0, 0, 0, 0) | the hidden door, `AI_Mover_01_HiddenDoor` | the door goes to `POSE_HiddenDoor_P1` linearly, stops where `Exec_Move(0)` leaves it, starts again from there; `Test_IsOver` and a two-update `Test_IsAtHalfCycle` at the leg's end |
| (0, 0, 0, 1) | `AI_Mover_Door_ExtRight_AscRight_Reclose` | starts with no call; the leg ends after 3 s, the point toggles in the next two updates |
| (0, 1, 0, 1) | `Container_DoorB_1`, Front Gates | two legs of the same length (the swap), the stop and the double toggle after the second; `Test_IsOver` only then |
| (1, −1, 0, 1) | `WP_Finish_1`'s two movers | translation and rotation end together after 2 updates (200°/s over 0.025 m); the point toggles A to B with no wait, B to A with 1.1 s; the object shifts 0.025 m and turns 6.7° at B |

Before this check the engine's reach stopped after its first leg whatever the cycles (so a reach of one cycle, the two Front Gates container doors, stopped with its counter at 0 and `Test_IsOver` never held, and an endless reach would not have repeated), its point state was reset at each start, `Test_IsAtHalfCycle` and `Exec_HideObjectMover` were unregistered, and the sound state didn't toggle on the stop. No shipped data reaches the endless reach or a mover that restarts after an odd number of legs, so no shipped behaviour changed (the regress cases of the circus, the lifts, the shutters and the bunker are identical).
