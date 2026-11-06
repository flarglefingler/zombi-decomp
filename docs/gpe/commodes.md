# Commodes: the shelves pushed in front of doors

Research for the movable furniture of the levels: the shelves the player pushes across a doorway to block it, or pushes aside to free it. What it is in the data, which class runs it, the key and the player's side, how the shelf moves, and what the engine implements.

**Conventions** (as in [doors.md](doors.md)):
- Addresses `0x10xxxxxx` are in the gamecode (`Rabbids.win32.f.dll`); the others are in `ZOMBI.exe`.
- [V] means read in code or data; [I] means inferred.
- `L+0x…` is a field of `rabbids::DoorBlocker` (a door's lock, [doors.md](doors.md) 11.1), `D+0x…` one of `rabbids::Door`, `B+0x…` one of behaviour `0x4C`.

## 1. Summary

- **The pushable shelf is a door lock** [V]: a `rabbids::DoorBlocker` of type 5 (the "commode", `m_CommodeSide`, `m_CommodeDistance`, `m_CommodeSynchroOffset`) in a door's `m_Locks`, whose visual (`m_Visual.m_Blocker`) is the shelf object. There's no class of its own and no AI on the shelf. When the shelf stands in front of the door (`m_IsOn`), the lock is on and blocks the door like any lock.
- **The key is Q** [V]: the lock's callback has `m_Button` 1, action 8 (the secondary interact, Q on PC; [../player.md](../player.md), PC controls), a single press, prompt "PUSH" (rank 11) both ways.
- **The player pulls it sideways** [V]: behaviour `0x4C` walks the player to 0.8 m before the shelf, plays a pull's begin (360 or 363), places the body so that its `SnapBox1` bone sits on the shelf, then plays the pull's loop (361 or 364: root motion, 2 m sideways per cycle), the shelf following `SnapBox1` every frame, until the player passes the shelf's destination, then the end (362 or 365). The lock then switches, and the shelf is put exactly at its place in front of the door or aside. The arms show (the weapon is put away), the view is the body's (no camera of its own), and the shelf's kit plays `Move_Start` and the looping `Move_Lp`.
- **Doors**: a shelf in front blocks the door (its prompt isn't offered on the shelf's side; from the other side E gives "Locked Door" and the handle's rattle). Pulling a shelf in front of an open door closes the door four times faster.
- **`rabbids::GPE_MovableObjects` is something else** [V]: a physics prop pushed by characters' zones and hits (section 7), and no `.ai` in the game uses it.
- **In the engine** (September 2026): done (section 8). The Safe House's two free shelves can be pushed in front of their doors and back.

## 2. The objects [V]

Ten commodes in the game, each a door's third lock (two barricade slots, then the commode) but on the fake doors (their only lock):

| Door | World | Enabled, on | Side, distance | Shelf |
|---|---|---|---|---|
| `GPE_Door_Wood02($150)_10` (−7.00, −16.92, 60.91) | `SafeHouse_Common` | 1, 1 | 0, 1.5 | `PFB_GPE_Shelves_5` (5 trigger lists each way) |
| `GPE_Door_Wood02($DAD)` (−64.35, 6.89, 57.92) | `SafeHouse_Common` | 1, 0 | 0, 1.5 | `PFB_GPE_Shelves($DAD)` |
| `GPE_Door_Wood02($DAD)_0` (−65.79, 18.82, 57.95) | `SafeHouse_Common` | 1, 0 | 1, 1.75 | `PFB_GPE_Shelves($DAD)_0` |
| `GPE_Door_WoodRavenShelve` | `BrickLane_CommonRavensFlat` | 1, 1 | 0, 2.0 | `PFB_GPE_Shelves` |
| `GPE_Fake_Door($53D)`, `GPE_Fake_Door` | `MBrkLnChSe_Topo_LD` (church sewer) | 1, 1 | 0, 2.0 (offset −0.015) | `PFB_GPE_Shelves($53D)_2`, `_0` (trigger lists) |
| `GPE_Fake_DoorTowerOfLondon` | `MThaTo_M10_CallForEvac_LD` | 1, 0 | 0, 3.0 (offset −0.015) | `GPE_CommodeTowerOfLondon` |
| `GPE_Door_Wood02` | `MBrkLnSMin_Topo_LD` (supermarket, inside) | 0, 0 | 0, 3.0 | `PFB_GPE_Shelves($EFD)` |
| `PFB_GPE_Door_Wood01($AFD)_0` | `BrkLnGS_Topo_LD` (gas station) | 0, 0 | 0, 3.0 | `PFB_GPE_Shelves($AFD)_0` |
| `PFB_GPE_Door_Wood02_0($53D)_1` | `MBrkLnRF_Topo_LD` (Ravens Flat) | 0, 0 | 0, 3.0 | `PFB_GPE_Shelves_8` |

The Palace has none. A disabled commode's shelf is never shown (below); scripts may enable one [I: not traced].

**The shelf** (`PFB_GPE_Shelves*.obj`): a visual, a COB (a box 1.5 m wide, 2 m high, from its origin 0.49 m back along −Y, its sight), two MOTION bodies (type 2, a mesh in group 13 and a `COL` mesh in group 0), a sound kit (`GPE_Shelves_Wood.snk`: item 1 `GPE_Shelves_Wood_Move_Start`, item 2 `_Move_Lp`), one or two zones (`ShelvesL`, `ShelvesR`). No AI. Control flags without `0x10`: **not rendered from load**; the lock shows it. Each `.obj` also lists an unresolved sound kit (reference flag `0x10000000`, `ADD0AD5E`, not in the archives) before its own: the object loader `0x6E9850` skips such references. The broken version (`PFB_GPE_Broken_Shelves*`, `m_DestroyedBlocker`) is shown only for a commode a save restored as moved (section 3.4).

**The lock's callback** (`m_LockUnlockCallback`, an `InteractiveCallback` of template type 5, [doors.md](doors.md) 7.1), the same on all ten: `m_Button` 1, `m_Press` 0, `m_Reach_Position` 1, `m_AllowedAngle` 40, `m_Range` 2, `m_Angle` 150, `m_Direction` 180, `m_Position` (0, 0.4, 1.4), `m_InteractivePositionUpdate` 0, `m_CheckCollisionToInteract` 1, `m_SpeedAtInteractionPosition` 0, `m_AnimToPlay` 0, `m_needToUseThirdPersonView` 0. The door's `m_ForceInteractionParams` skips type-5 locks (`0x101574C0`), so these values stand. `m_Visual.m_Position` (0, 0.3, 0); texts `m_Text_Lock` and `m_Text_Unlock` rank 11 ("PUSH").

## 3. The lock's side [V]

### 3.1 Init (`0x1016E250`, from the door's init)

The callback on the **door's** object (`0x1015E270`: its object `cb+0x1C`, its initial frame from the door's), its reset (vt+`0x10`), its begin delegate (`L+0x290` = `0x1016D660`) and activation delegate (`L+0x2A0` = `0x1016D960`); `L+0x3E6` = `m_IsOn`; the text `m_Text_Unlock` when on, else `m_Text_Lock`; the flags cleared, but `L+0x3E4` ("place the visual") set; `L+0x430` cleared; `L+0x400` = the callback's `m_AnimToPlay`.

### 3.2 Update (`0x1016C0C0`, the lock's vt+`0x48`, from the door's update while the player is within 10 m)

1. `L+0x444` counted down; the callback's update (`0x1015D790`: its registration with the interactive objects' manager on the first, its input, its point).
2. With `L+0x3E4` and `m_IsEnable` exactly 1: `L+0x3E4` cleared, the shelf applied and rendered by `m_IsOn` (`OBJ_ControlApplySet` / `RenderSet`), then for a commode, through the door's AI (`0x100A6800`):
   ```
   A = the door callback's point (0x100F65B0: D+0x278 vt+0x70; 0.6 m along the leaf, 1.4 m up)
   l = OBJ_VecGlobalToLocal(door object, A − door position)
   R = 0x102FF6F0(D+0x5AC initial sight, D+0x5B8 axis)      rows X, Y, Z
   fx = l.x + m_Position.x, fy = l.y + m_Position.y
   on  (L+0x418) = D+0x5D0 + ((R.X·fx + R.Y·fy) + R.Z·0)
   off (L+0x424) = the same with fx + m_CommodeDistance (side 0) or fx − m_CommodeDistance (side 1)
   ```
   The shelf (applied and rendered again) moved to `on` when `m_IsOn`, else `off` (object vt+`0x1C`), its sight −`D+0x5AC` with the door's axis as banking (vt+`0x30`): **in front of the door's middle, 0.3 m out on the door's +Y side, facing the door; or `m_CommodeDistance` along the door's X**. The place in the level doesn't count: the Safe House's two free shelves are placed in front of their doors in the data and go aside at the first update. With `L+0x430` (section 3.4) the shelf is hidden and the broken one shown at `on` + 0.25·`D+0x5C4`.
3. Once the callback isn't in use (`0x10161CB0`: `+0xA0`) and the lock was used (`L+0x3E1`): the switch (`0x1016E110`: when the use succeeded, `L+0x3D5`, `0x1016DE80(!m_IsOn)`: m_IsOn flipped, the other text, the trigger lists run, `L+0x3E4` set, so the shelf is placed at the next update), then `L+0x3D5`, `L+0x3E1`, `L+0x3E3` cleared and the callback's animation back (vt+`0xF8`). (The DRC apps `0xE` and `0x10` (`0x102AABF0`) take no part for a commode.)

### 3.3 Late update (`0x1016E060`, from the door's `0x10152040`) and the door's view

For a commode the callback's base is the **shelf's** position and sight (`cb+0x228`, `cb+0x21C`; the other types use the door's object), so its point is the shelf's position + `m_Position` through the door's initial frame (`m_InteractivePositionUpdate` 0): 0.4 m out from the shelf toward the room and 1.4 m up; its direction the shelf's sight turned by `m_Direction` 180°: the room side. Its enable (`cb+0xA1`) is `L+0x3D4`, which the door's update writes: for a commode, active (`0x1016CFE0`: enabled and not `L+0x430`) and not used up (`m_UseOneTime` 0 on all), **whether the door is open or not** (the other types only while it's closed).

A commode that's on is a lock that's on ([doors.md](doors.md) 11.1): the door won't open (`0x10155680`), its own callback is disabled on the shelf's side (`0x101556F0`, the side test against the shelf), E from the other side gives `m_Text_LockedOtherSide` and item 10 (`0x10155760`), and an opening door's switch-off of its locks (`0x10155F40`) spares it. The door's navigation link is enabled while a commode is on (`0x1014C760`, for the NPCs: stage 6).

### 3.4 Save

The save's door state (`0x101BDFA0` → `0x10156330` → `0x1016D600` per lock): a commode whose saved bit is set is enabled, switched to the opposite of its initial state, and `L+0x430` = "initially off": no longer active, the broken shelf shown in front of the door [V code; I: what the bit means]. No save here.

## 4. The use [V]

- **Selection**: the manager's tests ([../player.md](../player.md), Interactions) on the lock's callback: within 2 m of its point, the player within 75° of its direction (the room side), the view within 40° of the point. The line of sight is a physics ray with query mask 1 that ignores the door (the template's object), not the shelf; the shelf's MOTION shapes (groups 0 and 13, query flags `0xAA` and `0x854`) don't answer mask 1, so it doesn't hide its own point, which lies inside its box. The door's own callback (E) and the commode's (Q) are separate candidates; the better score is selected.
- **Q** (action 8) pressed: the begin delegate (`0x1016D660`: `L+0x444` = 2, true for a commode), the actor's `StartInteraction` (`0x100E0190`) with template type 5: the AI of class `rabbids::Door` on the template's object (`0x100A6800`), its first type-5 lock (`0x100DF3C0`), behaviour `0x4C` (`0x100D8890` → constructor `0x1000CE00`) with that lock (`B+0xC`) and the template (`B+0x10`), started directly.
- The template's use (vt+`0xC8`) is never called for a commode: behaviour `0x4C` marks the lock itself (state 2), so the activation delegate `0x1016D960` (whose default case would mark it too) isn't reached.

## 5. Behaviour 0x4C [V]

Vtable `0x1031AD20`, `0x60` bytes, prio 5, channels `0x13`, blocked `0x12` (so it displaces the arms' behaviour and the walk; the interaction behaviours block `0x32`). Fields: `B+8` the state, `B+0xC` the lock, `B+0x10` the template, `B+0x14` a matrix, `B+0x54` the begin's frames, `B+0x58` the shelf's sound kit, `B+0x5C` the loop's sound instance.

The actions (`HumanFPSActionKit.ack`):

| Id | Action | Animation | Length | Custom flags |
|---|---|---|---|---|
| 360 / 363 | `Interaction_Pull_Right_Begin` / `_Left_` | `FPS_ACT_W00_Pull_Lt_Bg` / `_Rt_Bg` | 0.500 s | 0 |
| 361 / 364 | `Interaction_Pull_Right_Loop` / `_Left_` | `FPS_ACT_W00_Pull_Lt_Cy` / `_Rt_Cy` | 1.167 s, the magic box 1.966 m to the body's −X / +X | `0xF000` (root motion, no gravity) |
| 362 / 365 | `Interaction_Pull_Right_End` / `_Left_` | `FPS_ACT_W00_Pull_Lt_Ed` / `_Rt_Ed` | 0.433 s | 0 |

"Right" (360–362) is picked when the shelf is in front with side 0 or aside with side 1, "left" otherwise. `SnapBox1` (`0x9BD6CFAB`) is at (−0.034, 0.905, 0) in the object's space in all six (the body 0.9 m behind the hands).

- **Enter** (`0x100F7E80`): state 0; the weapon lowered at 1.0 (`0x100E5A40`: 49 `Weapon_TakeIn`); `B+0x58` = the shelf's sound kit (`OBJ_MDFGet(shelf, 0x16, 0)`); the soft collision's excluded bits 6 (puppet vt+`0xE0`).
- **Every update** the door's zombie damage (`D+0x644`, `D+0x640`) is cleared.
- **State 0** (`0x10101D76`). While the puppet's action isn't a begin: once the last action is over (`0x1025BE80`) and the actor's object is within √0.1 m of the stand point (the callback's point less (`m_CommodeSynchroOffset` + 0.4)·the shelf's sight, at the door's height), `B+0x54` = 0, the begin asked for (`0x1025BF60(begin, 0, 1)`) and item 1 played on the shelf's kit (`SND_Play(kit, 1, shelf, 0)`). Then, with `m_Reach_Position` (1 on all): during the begin, the alignment below; else the walk: to the stand point at floor height (the callback's point less its height, vt+`0x60`) within 1e-4, arriving at `m_SpeedAtInteractionPosition`'s share (0), cruising at the maximum, facing the shelf's sight with the frame's up, the view pitched toward 0.2 m above the callback's point at most π rad/s (as CrouchIn's). No time limit.
- **The alignment** (`0x10102419`): `Sw` = `SnapBox1`'s owner matrix (`0x10273E90`) through the puppet's object's; its first two frames kept in `B+0x14` (never read). From the third, every frame: `Mn = Mp·Sw⁻¹·Ms` (rows; `0x1005F560`, `0x10012790`; Mp the puppet's matrix, Ms the shelf's): the body that puts `SnapBox1` on the shelf's matrix; a command to its position less the offset along the shelf's sight (`0x1025A460`, within 1e-4, arriving at 0) with its Y as sight and look and its Z as up, and the puppet placed there (vt+`0xD8`, `0x100909D0`'s block from the command). So the body pops onto the shelf at the begin's third frame. Once the begin has played (`0x10273350`): the loop asked for; for a shelf going in front of an open door (`m_IsOn` 0, `0x100A7580`: the door's flag 4, or not shown) the door's fast close (`0x10155FE0(…, 1)`: `D+0x6A5`, event 7); item 2 played and kept (`B+0x5C`); the puppet's update delegate set to the follow (`0x10090BA0(this, 0x10106CB0)`); the shelf out of the puppet's collision (`0x10272350`, `DYN_UnColAdd`); the last placement placed rather than moved (the block's `+0x51`); state 1.
- **The follow** (`0x10106CB0`, the puppet's vt+`0x48` → `0x10272E20` at the start of its update, after its DYN's apply and before its action kit's): while the puppet's action is a loop (361 or 364), the shelf's position (vt+`0x1C`) is `SnapBox1`'s world position moved by `m_CommodeSynchroOffset` along the puppet's Y, at the shelf's own height; its sight doesn't change. The world z the function computes first replaces the bone's local z in the x and y it computes next (known-bugs.md #39; nothing with the body upright).
- **State 1** (`0x10101AFC`): the destination is `L+0x424` (aside) for a shelf in front, else the door callback's point; less the shelf's sight (a unit vector taken from a position: known-bugs.md #40), at the door's height. d = (destination − the actor object's position) · the actor's X. The right loop (361) moving to the body's −X ends when d > 0, the left one (364) when d < 0: the end asked for (362 / 365) and the loop's sound stopped (`SND_InstanceStop`), state 2. Otherwise a loop that played out is asked for again.
- **State 2** (`0x10101A8B`): once neither end is asked for nor playing (`0x1025BEC0`, `0x1025BE80`), done: `L+0x3E1` = `L+0x3D5` = 1.
- **Exit** (`0x100F9E30`): an aborted push's loop sound stopped; the delegate cleared (`+0x220` = `+0x228` = 0); the shelf in the collision again (`0x102724B0`); the weapon raised (`0x100E5870(1)`, 30 `Weapon_TakeOut` with `0x48`); the template's use over (vt+`0xCC`), after which the lock's next update switches it (3.2 step 3); the soft collision's bits back.

The player keeps the body's own view (the begin's placement and the loop's root motion move it; the IK's camera follows); the free look isn't used. The begin's placement puts the feet at the shelf's origin's height (the door's, 1.1 cm above the Safe House's floor there), and the loop's flag `0x8000` turns gravity off, so the player lands 1.1 cm when the end starts, more than a second after the last ground contact: the landing's sound plays (the vault turns the landing reactions off, `+0xC70`; this behaviour doesn't).

## 6. What it changes for doors and zombies

Covered above for the doors (3.3, 5). For zombies [V calls; I purpose; stage 6 of [doors.md](doors.md)]: the door's damage bookkeeping is cleared during a push, a door with its commode on stays shut (the lock blocks it; a zombie's smash goes through `0x10153D40`'s damage, whose strength (`0x10152ED0`) is −1 with a lock on that isn't a barricade), and the navigation link reflects it. The shelf's zones (`ShelvesL` / `R`) and its MOTION bodies (a kinematic mesh: props and shots) aren't read by any of this code.

## 7. Not the commodes [V]

- `rabbids::GPE_MovableObjects` (registration `0x10132640`, hash `0x5114ECB9`, size 100, base `0xECF99449`; vtable `0x1032E4B0`): `m_Internals_WeightObject` (`+0x24`, −1: use `m_Internals_ForceObjectCustom` `+0x28`), `m_Internals_ReferenceSight` (`+0x2C`), `m_Movements_CanMoveWithoutPaf` (`+0x38`), `m_Movements_RunRespond` (`+0x3C`), `m_Movements_AllowedPafType` (`+0x40`), `m_Movements_Allowed` (`+0x44`), `m_Orientation_ForceBanking` (`+0x48`), `m_Orientation_ForceSight` (`+0x4C`), `m_Orientation` (`+0x50`), `CallbackPaf`. Its update (`0x10131FF0`) pushes its object's MOTION body 0 (physics `vt+0x2C` → body vt+`0x20` / `+0x28`) away from each character whose zone of custom bits 3 overlaps its zone (100 / weight / 6 along the line, or a turn about its banking for `m_Movements_Allowed` 4), and can force its banking up or its sight; `CallbackPaf` (`0x10131AD0`) pushes it by a hit (`m_Movements_AllowedPafType` 1: hits with flag `0x2000` only). A physics prop for bumping and shooting: no `.ai` in the game names it.
- `rabbids::PushableDoor`, `GPE_Kinematic`, `AIMovabaleObject`: no `.ai` uses them ([doors.md](doors.md) 1).
- The "PUSH" prompt's only other user among the AIs' reflection data is `IA_Interactive_Piques.ai` (a `rabbids::InteractiveObjects` panel); "MOVE", "PULL" and "PUSH BACK" (ranks 10, 12, 30) have none.

## 8. In the engine

- **Gamecode**: `rabbids/gpe/door_blocker.cpp` (the commode's init, update, late update, the switch; the other types' interactions still aren't, stage 4), `rabbids/behaviours/player/behaviour_commode.cpp` (behaviour `0x4C`: `zd_BehaviourCommode`), `StartInteraction`'s case 5 (`playable_actor_interaction.cpp`), the puppet's update delegate (`HumanPuppetFPS::updateDelegateSet`), the door's `commode()`, `openOrHidden()`, `closeFast()`, and its locks' update and late update.
- **Engine**: `OBJ_VecGlobalToLocal` (1950, `0x6D3AB0`); the shelf is the level's object, which the world takes in when the lock names it (`ai::EngineInterface::zd_LevelObjectGet` → `wor::Objects::levelObject`, deviations.md T22), so its draws and COB follow it (T26); the scene keeps the draws of objects not rendered from load (`k3d::Scene::hiddenInstances`), which the renderer adds hidden until the object's placement shows them; the object loader skips unresolved references (`0x6E9850`), which gave the shelves an empty sound kit in front of their own; the rays' stand-in passes a moving level object's COB when its MOTION shapes don't answer the ray's mask (T8).
- **Checks** (`ZOMBI --headless --commodes`: each commode's shelf, position, sight, on, active, offered, enabled and in use, on the first frame and whenever they change; regress.sh's `player_commode`, `player_commode_door`, `player_commode_locked` and the render `safehouse_commode`):

| Check | Result |
|---|---|
| Placement | at the first frame the Safe House's three shelves are placed: `($150)_10`'s in front at (−6.3987, −16.6222, 60.9131), `($DAD)`'s aside at (−62.2457, 7.1948, 57.9244), `($DAD)_0`'s aside at (−65.4936, 19.9681, 57.9468), facing their doors |
| In front | from (−62.25, 9.2) facing −Y: "PUSH" from frame 3; Q on frame 31: `0x4C` pending on 31, running on 32 with 49 `Weapon_TakeIn`; at the stand point on 59: 363 `Interaction_Pull_Left_Begin` and `Move_Start`; the body on the shelf from 62 (feet (−62.303, 8.100, 57.924)); 364 `_Left_Loop` and `Move_Lp` on 90, the shelf following from x −62.2457 to −63.6926 (frame 135); 365 `_Left_End` on 136; done on 162; the lock on and 30 `Weapon_TakeOut` on 163, the shelf at its place (−63.7457, 7.1948) on 164; "PUSH" again from 164. A landing (1.1 cm) on 138 |
| Aside again | Q on frame 233 (the body 0.23 m from the stand point): 360 `_Right_Begin` on 261, 361 on 292, the shelf from x −63.748 to −62.168 (frame 340), the lock off on 368, the shelf aside at (−62.2457, 7.1948) on 369 |
| An open door | the door opened with E on 31 (Opened on 87), the player strafes to the shelf, Q on 159: the loop on 218 closes the door fast: Closing on 218 with `Close_Start`, Closed on 228 (10 frames; 41 at the normal speed) with `Close_Stop`; afterwards only "PUSH" is offered on that side |
| The other side | `($150)_10` from (−6.4, −18.3) facing +Y, its shelf in front on the far side: "OPEN"; E on 31: `Handle_Shake` and "Locked Door" until 120 |
| Unchanged | every existing render identical; every existing the headless mode table identical but the load's warnings (36 fewer: the unresolved references no longer read) |

Not mirrored ([I], deviations.md T29): the save, the DRC apps, the soft collision, the shelf's MOTION bodies and zones, the other lock types' interactions (stage 4).

### Church sewer shelf (2026-11-05)

[V] `DoorBlocker::onSet` (`0x1016DE80`) runs `trig_exec_lock` or
`trig_exec_unlock` before storing the new `m_IsOn`, including switches made
by a restored save (`0x1016D600`). Both lists are reflected at `0x1016E730`.
They were parsed neither at load nor at the switch. The Church sewer's fake
door `53D021CE` uses its unlock list to enable `53D0275D`
(`PFB_GPE_JumpOver($53D)_2`, ClimbOver) and disable the crawl area; its lock
list reverses those controls. No change to the obstacle's selection geometry.

`church_shelf_climb` pushes the shelf at the reported location, approaches
its front, selects “CLIMB ON”, runs action 233 and returns to movement.
The old build never offers that climb. Existing `player_commode*` cases
remain identical (317, 280 and 94 lines). The new case has no previous baseline;
its output verifies the prompt, action 233 and return to movement. Targeted
checks only, scratch saves/config.
