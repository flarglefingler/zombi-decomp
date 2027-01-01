# Doors (`rabbids::Door`)

Door data, state machines, locks, collision, sound and streaming. The interaction system it plugs into (`rabbids::InteractiveManager` `0x102B5630`, `rabbids::InteractiveTemplate`, E) is [../player.md](../player.md)'s Crouch and Vault sections.

**Conventions** (as in [../player.md](../player.md)):
- Addresses `0x10xxxxxx` are in the gamecode (`Rabbids.win32.f.dll`); the others are in `ZOMBI.exe`.
- [V] means read in code or data; [I] means inferred.
- `D+0x…` is a field of `rabbids::Door`; `cb+0x…` one of the door's open/close callback (`rabbids::InteractiveCallback`, at `D+0x278`); `L+0x…` one of a lock (`rabbids::DoorBlocker`, `0x448` bytes each).
- Texts are ranks in `Interaction Prompt.txd` (`A6D027C5`, through `InteractiveText.obj`); the English strings are the `.oli` files'.
- Names for unnamed functions and states are ours: `zd_` in these tables, no prefix in the C++ symbols ([../names.csv](../names.csv)).

## 1. Summary

- **Every door is a `rabbids::Door`** [V]: 234 objects, each placed once in the worlds, all through prefab groups (`PFB_GPE_Door_*`) but 4. `rabbids::PushableDoor`, `DoorWithKey`, `DoorKey` and `GPE_Kinematic` are classes of the DLL that no `.ai` uses, and there's no `GPE_CardLock` at all (not even a string). The DRC's door apps are single objects in the kit world `_kit_PC_weapons` (`DRC_AppDoorInteraction` → `rabbids::DoorInteraction`, `DRC_AppDoorPicking` → `AppDoorPicking`, `DRC_AppDoorHacking` → `APPDoorHacking`). Key-card doors, barricades, bars and padlocks are **locks** inside the door (`m_Locks`, an array of `rabbids::DoorBlocker`).
- **A door is a kinematic object moved by the gamecode** [V]: its AI turns its own object every frame (object vt+`0x30`, sight and banking) about its initial Z axis, or slides it (vt+`0x1C`), at a speed read from a curve. No animation, no MOTION body drives it, no physics solves it.
- **Its collision is its COB, which follows the object's matrix** [V]; the DYN's moving-COB carry never applies to a door (its object keeps no old transform), so a door that swings into the player pushes it out through the DYN's ordinary contacts (the embedded-sphere push), and a door that ends its move with an actor stuck in it places that actor beside it (`0x10152730`).
- **The player opens it with E** through the door's embedded interactive callback [V]: 30° of allowed view angle, 2.5 m, aimed at a point 0.6 m along the leaf and 1.4 m up (forced by `m_ForceInteractionParams` on 224 of the 234 doors). The use posts an "open" event to the door's state machine; the door swings **away from the player** (90° in about 0.92 s at 60 fps on the standard curve), and E again closes it (about 0.68 s). No player animation, no camera change.
- **Sounds** are the door's own sound kit's items: 2 Open_Start, 8 Open_Stop, 0 Close_Start, 1 Close_Stop, 10 Handle_Shake (refused), 4 Explo (destroyed), 5–7 shakes. The door also opens and closes its **sound-field door** (`snf::Interface`), which is what cuts the neighbouring room's ambience when it's shut. **Sector portals don't close** with doors.
- **Implementation:** ordinary, sliding and streaming doors, locks, lockpick/keypad apps, hammer interactions, saves and zombie bashing run. The remaining callbacks and host representations are tracked in T26–T29 and T84; section 12 points to the source and checks.

## 2. The objects

### 2.1 Components [V]

A typical door, `GPE_Door_WoodSafehouse($DAD)_0.obj` (`DAD03003`, `SafeHouse_Common`, prefab `PFB_GPE_Door_WoodSafehouse($DAD)_1`):

| Component | File | What |
|---|---|---|
| visual (3), ID 0 | `GPE_Door_WoodSafehouse($DAD).vii` | the door; `MDF_ControlRenderSet` from `m_displayVisual` every frame (`0x10152090`) |
| visual (3), ID 0 | `…_Back($DAD).vii` | the leaf's other side |
| visual (3), ID 10 (metal doors) | e.g. `GPE_Door_MetalClassicBlue_0($DAD)_0.vii` | the padlock: rendered while a type-3 lock is active (`D+0x560`, `0x10157F80`, `0x101526E0(3)`) |
| COB (20) | `…coi` → geo `CBD0043B` | a 12-triangle box, 1.25 m along local +X from the origin, ±0.05 m in Y, 2.5 m up (`GPE_Door_Metal01_0.PC.geo`, shared by 204 of the 222 swinging doors; the bunker's 13 use `GPE_Door_COLBunker`, the sliding ones their own; 4 doors have no COB) |
| MOTION (68) | `…mtn` | body 0: type 2 (kinematic) box, group 1, 148–188 kg; body 1: a **door zone** (type 5), group 19, same box (the leaf 1.257 × 0.047–0.059 × 2.508 m) |
| AI (69) | `….ai` → `rabbids::Door` | the door |
| AI (69) | `…_Nav….ai` → `rabbids::Crossable_Gen` | the NPC navigation link (`D+0x638`) |
| AI (69) | `…_Sound….ai` → `rabbids::Crossable_Gen` (ID 6) | the AI's sound navigation (`D+0x63C`, `m_Audio_CrossableType`) |
| AI (69) | `…_Scan….ai` → `rabbids::ScannerPickable` | the DRC scanner's tag |
| sound kit (22) | `….skm` | the door's sounds (section 9) |
| zone (19) | `….zde` | a box over the leaf, 1.26 m to each side (`D+0x564`; [../formats/physics.md](../formats/physics.md) A.4.1) |

Airlock and shutter doors add `rabbids::SynchroLoading` and `rabbids::Sequencer_LD` AIs (`GPE_DoorSAS_Loading`, `GPE_MetalShutterDoor`).

**Geometry** [V]: the object's origin is the hinge at floor level; the leaf extends along local **+X** (1.25–1.26 m), its faces are ±Y (the object's sight), Z is up. The interaction point (0.6, 0, 1.4) is the middle of the leaf at hand height.

**Attachments** [V exe, DLL, data; host scene bridge I/T104]: opening (`0x10154A90`) and closing (`0x10154080`) set the door object's sight and banking through vt+`0x30`, or position through vt+`0x1C` for a sliding door. The door does not maintain a separate attachment list. The exe's object hierarchy (`0x62ED80`) links each child from its `.obj` father key; `0x62FA40` → `0x62F250(1)` dirties children when the leaf moves and `0x62F340` → `0x62EB80` composes their local transform with the father's current matrix. In the shipped files, 147 objects are direct children of a door-named object: card/code lights, digicodes, the Safe House/exit tags and signs; 104 have a live Omni light component. For example, `DAD01E4E` (`VFX_DoorCard_LightRed01($DAD).obj`) is local `(1.1821,-0.2709,1.0911)` under the Safe House card door `DAD01E3D`; `E42021C0` (`GPE_TagHome.obj`) is local `(0.6159,-0.0323,1.5473)` under the Supermarket card door `EFD03637`. The host links children that are live objects, and composes placements for scene-only children; their draws, Omni light and self-starting particle source follow. The save writes the door state on Opened/Closed (`0x10154930` / `0x10153F50` → `0x101BFB20`), and the child follows the restored door's current matrix on continue. `tools/check_door_attachments.py` checks closed, half-open and open positions for both examples and the Safe House light after continue. `safehouse_card_door_half` renders the light on its leaf mid-turn.

**Object flags** [V, all 234]: apply rank 30 (after the player's actor 10 and puppet 11, before the camera 50), dynamic state 3 (lit by the SH probes, [../formats/lighting.md](../formats/lighting.md)), sector mask 255 but 4, control flags `0x2000CD7` (or `0xCD5`, `0x2020CD7`, `0x2000CD3`): `0x80` keeps an **initial transform copy** (what `OBJ_PosInitGet` / `OBJ_SightInitGet` / `OBJ_BankingInitGet` read, 1119 / 1154 / 1061), and **no `0x100`**, so the object keeps no old transform (`0x633B20` returns its current one). No collision object in the game has `0x100` in its file (2,027 of them checked); the DLL sets it (`OBJ_ControlOldPosSet`) only on characters' objects: the player's (`0x102BC930`, `0x102D9470`) and the zombie puppet's build (`0x102BD620`, [../gameplay/zombies.md](../gameplay/zombies.md)).

### 2.2 Counts [V]

234 doors in 90-odd prefab families (`GPE_Door_MetalClassicBlue` 21, `GPE_Door_MetalClassic` 18, `GPE_DoorSAS_LoadingSewer` 14, `GPE_Door_Wood02ns` 12, …). By field:

| Field | Values |
|---|---|
| `m_DoorType` | 0 (wood) 135, 1 (metal) 96, 2 (fake) 3 |
| `m_OpeningType` | 0 rotation 222, 1 translation 12 |
| `m_RotationAngle` | 90° 198, 20° 35 (the airlock and teleport doors, "EXIT" / "ENTER"), 0° 1 |
| `m_RotationType` | 0 curve 226, 1 constant speed 8 |
| `m_InitialState` | 0 closed 226, 1 / 2 open 8 |
| `m_ForceInteractionParams` | 1: 224, 0: 10 |
| `m_DynLoadingObject` set | 52 (the doors to an airlock or another level state, section 11.3) |
| blocked by a lock at load | 95 (section 11) |
| ordinary: rotating 90°, not blocked, no streaming or special gate, not fake | **74** |

Per world, the ordinary ones: `SafeHouse_Common` 11, `MSafeHouseRo_Topo_LD` 1 (the bedroom door, `GPE_Door_MetalClassicBlue($DAD)_0` at (−75.87, 11.76, 57.92)), `MSafeHouseSu_TopoSAS3_LD` 1, `MSafeHouse_Topo_LD` 3, `MBrkLnRF_Topo_LD` 11, `BrkLnNur_Topo_LD` 8, `MBrkLnChSe_Topo_LD` 5, `MBukPaPa_Topo_LD` 2 (`GPE_Door_MetalPalace`, (−296.05, 53.18, 6) and (−301.14, 53.18, 6)), `MBrkLnSM_Topo_LD` 2 (`GPE_Door_MetalGrid`), `BrickLane_CommonSupermarket` 3, and 1–3 in 18 others. The Safe House room state `M01M02_SafeHouseRoomSASS` loads 27 doors (`SafeHouse_Common` 26, `MSafeHouseRo_Topo_LD` 1), 12 of them ordinary. Mission scripts control their locks; see [campaign](../gameplay/flow/campaign.md).

## 3. The class

### 3.1 Registration [V]

`0x10158460`: hash `0xFB973B9B`, size `0x6B8`, constructor `0x10151840` (vtable `0x10330CC8`, secondary vtables at `+4` `0x10330DA0` and `+0x30` `0x10330DCC`), base `rabbids::Entity` (`0x4C7B0298`, `0x1025D000`). Class defaults: `rabbids_Door.rflxi` (`46D0263E`).

| Slot | Function | What |
|---|---|---|
| vt+`0x10` | `0x10157F80` | reset: the initial frame and targets, the modifiers it uses, the state machine reset (section 4) |
| vt+`0x14` | `0x101574C0` | init: the interaction values, the locks, the first state |
| vt+`0x18` | `0x10157260` | start: `Entity`'s (`0x1025CA20`), and the six dust templates (`VFX_Dust_WoodDoor1_Step1..3`, `…MetalDoor1…`, keys `4BD03ADA`…`4BD03B45`) for smashing |
| vt+`0x1C` | `0x10251910` | the update, split into vt+`0x48`, +`0x4C`, +`0x50` with dt (the same function as the player's actor's) |
| vt+`0x48` | `0x10152090` | the door's update (section 5.4) |
| vt+`0x4C` | `0x1019F8A0` | nothing |
| vt+`0x50` | `0x10152040` | the late part: `0x10156D40` (the callback's enable) and each lock's `0x1016E060` |

### 3.2 Fields [V: `0x10158460`; defaults from the `.rflxi`]

| Off | Field | Default | Use |
|---|---|---|---|
| `0x1A8` | `m_DoorType` | 0 | 0 wood, 1 metal (no bash-open, no smashing: `0x101569C0`, `0x10153D40`), 2 fake (the callback is never enabled, `0x10156D40`) |
| `0x1AC` | `m_displayVisual` | 1 | visual 0's render; at 0 the COB is off too, unless a lock blocks (`0x10152090`) |
| `0x1B0` | `m_OpeningType` | 0 | 0 rotation, 1 translation |
| `0x1B4` | `m_RotationDirection` | 2 | 0 always −1, 1 always +1, 2 away from the opener (section 6.1) |
| `0x1B8` | `m_InitialState` | 0 | 0 closed, 1 open (+1), 2 open (−1); rewritten when the door opens or closes, for the save (`0x10154930`, `0x10153F50`) |
| `0x1BC` | `m_TimerLock` | 3 | never read |
| `0x1C0` | `m_AutoOpening` | 0 | opens by itself when idle (`0x10153D40`); no door sets it |
| `0x1C4` / `0x1D4` | `m_NeededTriggers` / `m_LogicalConnector` | none / 0 | triggers the use needs (0 AND, 1 OR; `0x10152E60`); no door has any |
| `0x1D8` | `m_DynLoadingObject` | 2 × null | `rabbids::DynLoading` objects gating the door (section 11.3) |
| `0x1E8` | `m_ForceInteractionParams` | 1 | overrides the callback's (and the locks') interaction values (section 7.1) |
| `0x1E9`–`0x1F2` | `m_SpecialDoor1..10` | 0 | 1 and 2 gate the door on `ai::EngineInterface` vt+`0x80` (`D+0x678`); 3 disables the callback while a game state holds (`0x10155C90`); 4–10 never read |
| `0x1F4` | `m_RotationType` | 1 | 0 speed from `m_CurveSpeed`, 1 constant `m_RotationAngle / m_RotationTime` |
| `0x1F8` | `m_RotationTime` | 2 s | type 1 |
| `0x1FC` / `0x204` | `m_CurveSpeed` / `m_CurveSpeed_RotationClose` | `crv_Door_Speed` / `crv_Door_Rotation_Close_Speed` | rad/s by the fraction turned |
| `0x20C` | `m_RotationAngle` | 90 | degrees |
| `0x210` / `0x218` / `0x21C` | `m_TranslateCurveSpeed` / `m_TranslateDirection` / `m_TranslateMove` | `crv_Door_Speed` / 0 / 1 | translation: m/s by the fraction moved; direction 0 +Z, 1 −Z, 2 +Y, 3 −Y, 4 +X, 5 −X of the object; metres |
| `0x220`–`0x274` | `m_Text_Smash`, `m_SmashDelay` (1), `m_SmashRotationType` (1), `m_SmashRotationTime` (0.5), `m_SmashCurveSpeed`, `m_SmashDestroy` (1; 0 on 226 doors), `m_Shake_*` curves, `m_breaking1PartTime` (4), `m_breaking2PartTime` (3), `m_damageToPlayerOnZombiSmashing` (5) | | smashing and bashing (section 11.5) |
| `0x278` | `m_OpenCloseCallback` | | the embedded `rabbids::InteractiveCallback` (section 7) |
| `0x4E8` / `0x4FC` / `0x510` | `m_Text_Open` / `m_Text_Close` / `m_Text_LockedOtherSide` | | the prompts: 0 "OPEN", 1 "CLOSE", 47 "Locked Door" on most doors |
| `0x524` | `m_miniMapSectors` | | minimap |
| `0x534` | `m_Locks` | none | the locks, `0x448` bytes each at `D+0x538`, count `D+0x53C` (section 11) |
| `0x544` / `0x550` | `m_NavlinkOffset` / `m_NavlinkHeavyDoorDelay` (15) | | the NPC navigation link |
| `0x554` | `m_Audio_CrossableType` | `0x200` | overwritten by vt+`0x10`: `0x200` with a sound-navigation AI, else 1 |
| `0x558` / `0x559` | `m_IsDoorImpactSoundBind` (1) / `m_ForceFullUpdate` (0) | | the sound-field door (section 9.2); update at any distance |

The instance files leave most of these to the defaults; they set the curves (226 doors `crv_Door_Speed_testhak.crv` `51110772`), `m_RotationType` 0, the texts, the locks, the callback's (ignored) values. Script entry points registered with the class (`ClassRegistrator` vt+`0x28`) [V]: `Exec_OpenDoor` (`0x10153B50`, `PlayerParam {m_playerID, m_ForceAction, m_OpenClockwise}`), `Exec_CloseDoor` (`0x10153930`), `Exec_UnlockAll` (`0x10153CA0`), `Exec_Lock` (`0x101539F0`, `LockDoorParam {m_LockMode}`: 0 enables locks 2 and 3, 1 locks 4 and 5, 2 lock 0, each switched on), `Exec_RealLock` (`0x10153C20`, `{m_LockId}`), `Exec_Break` (`0x101537C0`, `{m_TimeToBreak}`), `CallbackPaf` (`0x10212D40`, hits), `BeforeDestroy_InteractiveTemplate_CB` (`0x10151570`), and the tests `Test_PlayerTryToOpen` (`0x10155EF0`: the player's try, `D+0x6A8`, or a lock's, its `+0x444`), `Test_DoorIsOpened` / `Opening` / `Closed` / `Closing` (`0x10156BF0`, `0x10156C20`, `0x10156BC0`, `0x10156BD0`), `Test_DoorIsLocked` / `Unlocked` (`0x10155680` and its negation) and `Test_DoorUnlockFailed` (`0x10156C50`: an active lock's callback showing its timed text, vt+`0xE0` > −1). Each registered function (`0x101515A0`…) calls its body on the instance (`+0x1C` back to the class); a lock's switch-on, `Exec_Lock`'s and `Exec_RealLock`'s, is section 11.1's. The fourteen the scripts use are mirrored (`Rabbids/Gameplay/Doors/Door.cpp`, the bodies in `DoorStates.cpp` and `DoorStates.cpp`); `CallbackPaf` and `BeforeDestroy_InteractiveTemplate_CB` aren't (T84).

## 4. Life cycle [V unless marked]

**Reset, vt+`0x10`** (`0x10157F80`), before init [V: world reset `0x601880` / `0x7032B0`, then initialization `0x6A2FC0` / `0x702F30`; see T22]:
- `Entity`'s reset (`0x1025CE00`); the state machine reset (`0x100147A0` on `D+0x584`); flags `D+0x690` = `0x10` ("idle") | `0x8000` ("find the sound-field door"), the current and previous state 5.
- The initial frame from the object: sight `D+0x5AC` (vt+`0x2C`, the Y axis), the rotation axis `D+0x5B8` (vt+`0x34`, the Z axis), X `D+0x5C4` (vt+`0x24`), position `D+0x5D0` (vt+`0x18`).
- The two open sights: `D+0x5DC` = `MTH_VecRotate`(`D+0x5AC`, +angle, `D+0x5B8`) and `D+0x5E8` = the same by −angle (`0x10301500`, which turns clockwise for a positive angle: its sine term is (v⊥ × axis)).
- The modifiers: the padlock visual (`OBJ_MDFGetByID(obj, 3, 10)`), a class-81 component `D+0x55C` (no door has one: null), the zone `D+0x564` (`OBJ_MDFGet(obj, 0x13, 0)`), the navigation link (`0x10151390`: the object's AI whose instance is a `rabbids::Crossable_Gen`), the sound navigation (`OBJ_MDFGetByID(obj, 0x45, 6)`, if a `Crossable_Gen`).
- `CallbackPaf` hooked on the object's modifier of rank 0 (`OBJ_MdfByRankGet`, `0x100106E0`).

**Init, vt+`0x14`** (`0x101574C0`):
- `Entity`'s init (`0x1025CAA0`): among others its sound helper at `D+0x78` takes the object's sound kits (`0x10039B30`, [../player.md](../player.md) How the player plays a sound).
- `m_ForceInteractionParams`: the callback's values forced (section 7.1), and the same into each lock's callback but the type-5 ones.
- The callback set up on the object (`0x1015E270`: its initial matrix from `OBJ_PosInitGet`, `OBJ_SightInitGet`, `OBJ_BankingInitGet`), its init (vt+`0x10`), `cb+0x160` = 1 (its vt+`0xE8`: the player's interaction ends at the use, without an action, section 7.2), its two delegates: `cb+0x188` = `0x101567B0` (may the player use it) and `cb+0x198` = `0x101569C0` (the use). A fake door (type 2) clears the callback's enable `cb+0xA1` here, and nothing sets it again.
- Each lock's init; the barricade rule (section 11.1).
- The streaming and special gates (`D+0x66C`, `D+0x678`); with either, or a `SynchroLoading` AI (flag `0x4000`), the door starts closed whatever the data says.
- The MOTION bodies: `physics::Interface` vt+`0x2C` (the object's `.mtn` entity) → body 0 vt+`0xAC`(1), body 1 vt+`0xAC`(0) (section 8.3).
- The state machine started (`0x10014660`) and the first event posted: `m_InitialState` 0 → event 10 (closed). 1 or 2 with a rotation: the object's sight set at once to `D+0x5DC` (+1) or `D+0x5E8` (−1) (vt+`0x30`, with `D+0x5B8` as the banking), event 9 (opened). 1 or 2 with a translation: the object moved by the direction × `m_TranslateMove` (vt+`0x1C`), event 9.

**Update**: section 5.4.

## 5. The state machine

### 5.1 The DLL's state machine [V structure; the dispatch order is summarised]

Doors use a small hierarchical state machine the gamecode shares (no class name in the DLL; `StateMachine` here): built with `0x10013CF0` (root), `0x10013D80` (a state: id, parent, three delegates) and `0x10013F00` (a transition: from, to, event, guard, action), run by `0x10014660` (start), `0x10014800` (update), `0x100144F0` (post an event; queued while a dispatch runs, `0x10014080`), `0x100144C0` (the same through the definition at `D+0x56C`) and `0x10013B30` (is the current state this id). The door's definition is at `D+0x56C`, its running machine at `D+0x584`.
- A state's delegates are its **enter** (state vt+0 → `+0x20`), **exit** (vt+4 → `+0x30`) and **update** (vt+`0xC` → `+0x40`) (`0x10013500`, vtable `0x1031B064`).
- A transition fires when the event matches, its guard (if any) returns true; the first matching one of the innermost state, then its parents' (`0x100137C0`). Entering a state with children enters its first child (`0x10014060`). Leaving runs the exits innermost first; entering runs the enters outermost first (`0x10013890`).
- The update (`0x10014800`) posts **event 2** (a tick carrying dt) through the transitions, then runs each active state's update, innermost first.

### 5.2 The door's states and events [V: `0x10152FA0`]

| Id | Parent | our name | Enter / exit / update |
|---|---|---|---|
| 4 | – | Root | |
| 5 | 4 | Init | |
| 6 | 4 | Closed | `0x10153F50` / `0x10154070` / `0x10153D40` (zombie damage, shakes, auto-opening) |
| 7 | 6 | ClosedIdle (first child) | – / – / nothing |
| 8 | 6 | WaitLoading | – / `0x101555D0` / `0x10155500` (the loading icon) |
| 9 | 4 | Moving | `0x101547F0` / `0x10154890` (the MOTION bodies, section 8.3) |
| 10 | 9 | Opening (first child) | `0x10155140` / `0x101554E0` / `0x10154A90` |
| 11 | 9 | Closing | `0x101545C0` / `0x101546A0` / `0x10154080` |
| 12 | 4 | Opened | `0x10154930` / `0x10154A50` / – |
| 13 | 4 | Destroyed | `0x101546C0` |

| From | Event | To | Guard |
|---|---|---|---|
| 5 Init, 9 Moving | 10 "is closed" | 6 Closed (→ 7) | |
| 5 Init, 9 Moving | 9 "is opened" | 12 Opened | |
| 7 ClosedIdle | 6 "open" | 10 Opening | `0x10153CD0` (the streaming and special gates) |
| 7 ClosedIdle | 6 | 8 WaitLoading | (when the gate refused) |
| 8 WaitLoading | 2 tick | 10 Opening | `0x10153CD0` |
| 8 WaitLoading | 2 tick | 7 ClosedIdle | `0x101547C0` (nothing to wait for any more) |
| 6 Closed | 8 "destroy" | 13 Destroyed | `0x10153CD0` |
| 10 Opening, 12 Opened | 7 "close" | 11 Closing | |
| 10 Opening, 12 Opened | 2 tick | 11 Closing | `0x10154910` (streaming doors close behind the player, section 11.3) |
| 11 Closing | 6 "open" | 10 Opening | |

The door's flags `D+0x690` [V]: `0x1` opening, `0x2` closing, `0x4` open (from Opened to Closed), `0x8` closed, `0x10` idle (neither opening nor closing: set by reset and by the exits of 10 and 11, cleared by their enters), `0x20` in the doors list, `0x80` smash motion, `0x100` opened by a use (for `m_SmashDelay`), `0x200` broken (the per-frame render and COB control off), `0x400` late update ran, `0x2000` play the start sound, `0x4000` has `SynchroLoading`, `0x8000` sound-field door not found yet, `0x10000` sound-field door open. `D+0x69C` / `D+0x698` = current / previous state id.

### 5.3 What each state does [V]

- **Closed** (enter `0x10153F50`): flags `0x8`, not `0x4`; the navigation delay `D+0x664` = `m_NavlinkHeavyDoorDelay`; the prompt text = `m_Text_Open`; the callback's allowed angle back from 360; the prompt refreshed (`0x1015E020`); stuck actors placed out (`0x10152730`, section 8.2); `m_InitialState` = 0 and the save updated (`0x101BFB20`).
- **Opening** (enter `0x10155140`): flags `0x1`, not `0x10`; the prompt text = `m_Text_Close` and the callback's allowed angle 360 (while `0x100` is clear, which it is at this point); the prompt hidden (callback vt+`0x58`(0)); with flag `0x2000`: the tracked sound stopped and item 2 (Open_Start) played; with no active barricade every lock but a blocking commode is switched off (`0x10155F40`); with a rotation and a zone, the enemies in the zone on the side the leaf swings into are hit (section 11.5). Update: section 6.2. Exit (`0x101554E0`): flags `0x10`, not `0x1`, `0x80`, `0x100`.
- **Opened** (enter `0x10154930`): flags `0x4`, not `0x8`; text `m_Text_Close`; allowed angle 360; prompt refreshed; stuck actors placed out; `m_InitialState` = (direction < 0) + 1 and the save updated.
- **Closing** (enter `0x101545C0`): flags `0x2`, not `0x10`, `0x80`, `0x100`; text `m_Text_Open`; allowed angle back; prompt hidden; the tracked sound stopped, item 0 (Close_Start) played into it; progress 0. Update: section 6.3. Exit (`0x101546A0`): flags `0x10`, not `0x2`.
- **Destroyed** (enter `0x101546C0`): flags `0x204`; item 4 (Explo); `OBJ_ControlRenderSet(obj, 0)`; the door's AI modifier and its COB switched off (`MDF_ControlApplySet`); out of the doors list.

### 5.4 The per-frame update (`0x10152090`, vt+`0x48`) [V]

1. `Entity`'s update (`0x1025B790`).
2. **Distance**: after the door's 6th update, unless `m_ForceFullUpdate`, the rest of step 2 runs only while player 0 (the players list `DAT_103952F4`: `+0x10C4` active, `+0x10C8` the player, its position `0x1019A150`) is within 10 m (squared distance < 100): the callback's update (cb vt+`0x48`, `0x1015D790`: the interaction point from the object's current matrix, section 7.1) and each lock's update and prompt state.
3. The state machine's update (`0x10014800` on `D+0x584`).
4. Unless broken (`0x200`): visual 0's render = `m_displayVisual`; the COB applied unless the door is hidden and no lock is active (`MDF_ControlApplySet(OBJ_MDFGet(obj, 0x14, 0), …)`).
5. The navigation link and sound-navigation state (`0x10156DF0`), then the sound-field door (`0x10156F50`, section 9.2).
6. Registration in the doors list (`DAT_103952F4+0x1118`) once (flag `0x20`); a few damage bookkeeping fields.

The late update (vt+`0x50`, `0x10152040` → `0x10156D40`) keeps the door's position and sight (`D+0x4A0`, `D+0x494`) and sets **the callback's enable** `cb+0xA1` (`D+0x319`) = idle (`0x10`) and no lock prompt is offered on this side (`0x101556F0`: an active lock that is on, tested against the player's side by `0x101529D0` [I: the side semantics]) and no DRC-hack lock is armed (`0x10155DD0`); fake doors never touch it (it stays 0 from init). So **while the door moves, it can't be used** (the manager skips a disabled template [I: the other agent's test on `+0xA1`]).

## 6. Opening and closing

### 6.1 The use and the direction [V]

The use (`0x101569C0`, the callback's `cb+0x198` delegate):
- Not idle (`0x10`) or the needed triggers fail: item 10 (Handle_Shake), nothing else.
- In **Closed** (and not waiting for streaming, `0x10013B30(8)`):
  - the opener has behaviour `0x2D` running (`0x1025DA10`: the run, [../player.md](../player.md), The actor's behaviours) and the door isn't metal (`m_DoorType` 1; the bedroom door `GPE_Door_MetalClassicBlue($DAD)_0` is type 0 despite its name): **bash open** (`0x10156000(opener, force 1, no start sound, 0)`, then `0x10156930(1, 0)`: the smash motion (`0x80`), item 3 (a second Open_Start entry) and a noise stimulus (`0x10295490`: at the door's position, life 5, radius 20, path radius 20, priority 2, no emitter, type `0x10`, for all; mirrored 2026-11-11, `tools/check_door_bash_noise.py`, the regress case `door_bash_noise`)). The selection doesn't depend on the run: the door is selected from 2.5 m while running as while walking, so E has to come within the 0.3 s or so a running player spends in range before reaching the leaf;
  - otherwise `0x10156000(opener, force = not locked, start sound 1, 0)`; then flag `0x100` and `D+0x604` = `m_SmashDelay` (in the Opening update `0x10156EA0` counts it down and, when it runs out, sets the text and the allowed angle as the Opening enter does; the enter already did, so this has no visible effect on a normal open [I]).
- In **Opened**: fast close off (`D+0x6A5` = 0), event 7 (close).
- Moving with at least half done (`D+0x694` ≥ 0.5): reverse (close an opening door that was closed before, reopen a closing door that was open). Unreachable for the player, whose callback is disabled while the door moves [V code, I that nothing else calls it].

**Open** (`0x10156000(opener, force, sound, direction)`):
1. Nothing when `m_SpecialDoor3`'s game state holds (`0x10155C90`), or when not forced and a lock blocks (`0x10155680`: a lock active and on).
2. Flag `0x2000` = sound.
3. The direction `D+0x608`, from `m_RotationDirection` (or the script's `m_OpenClockwise`: 1 → mode 0, 2 → mode 1): mode 0 → −1, mode 1 → +1, mode 2 → **away from the opener**: d = (door position − opener position) · door sight (Y); d ≥ 0 → −1, else +1. With no opener it uses a stored position (`D+0x64C`, a zombie's) or player 0's.
4. With an opener, `0x10156820(opener)`; with `SynchroLoading`, the opener's puppet's `0x102713F0(1)` [I].
5. Event 6 (open).

**Why mode 2 swings away** [V]: the open sight for −1 is `MTH_VecRotate`(sight, −angle, Z), a counter-clockwise turn, which takes +X (the leaf) toward +Y; −1 is chosen when the opener is on the −Y side (d ≥ 0). So the leaf swings into the half-space the opener isn't in; +1 mirrors it.

### 6.2 The opening motion (`0x10154A90`, Opening's update) [V]

Rotation (`m_OpeningType` 0), per frame with TIME's dt:
```
Y = the object's sight (vt+0x2C)
done = |MTH_VecAngle(Y, initSight D+0x5AC, axis D+0x5B8)| in degrees          (0x10300540)
speed (rad/s) = type 0: MTH_FloatCurve(m_CurveSpeed, done / m_RotationAngle)
                type 1: (m_RotationAngle / m_RotationTime) · π/180
       (smash motion, flag 0x80: m_SmashCurveSpeed / m_SmashRotationType / m_SmashRotationTime instead)
Y' = MTH_VecRotate(Y, direction · speed · dt, axis)                             (0x103016D0 → 0x10301500)
object vt+0x30(Y', axis)                                                        // sight and banking
if |m_RotationAngle · π/180| <= |MTH_VecAngle(Y', initSight, axis)|:
    object vt+0x30(direction == −1 ? D+0x5E8 : D+0x5DC, axis)                 // snapped to the open sight
    event 9; the tracked sound stopped; item 8 (Open_Stop)
D+0x694 = done / m_RotationAngle                                                // progress (from before the step)
```
Translation (`m_OpeningType` 1): the direction from `m_TranslateDirection` (the object's current axes), r = |position − initial position (`OBJ_PosInitGet`)| / |direction · `m_TranslateMove`|; while r ≤ 1 the position moves by direction · `MTH_FloatCurve(m_TranslateCurveSpeed, r)` · dt (vt+`0x1C`); past it, event 9 and item 8.

**Durations at 60 fps** [I: the Python stand-in for the exe's curve evaluation, `k3d::Curve`, with the loop above]:

| Curve | Speed | Motion | Frames |
|---|---|---|---|
| `crv_Door_Speed_testhak.crv` (226 doors) | 1.718 → 1.760 rad/s (one Hermite segment) | open 90° | 55 (0.92 s) |
| same | | open 20° (airlocks) | 13 |
| `crv_Door_Rotation_Close_Speed.crv` (233 doors) | 2.204 → 2.508 rad/s (linear) | close 90° / 20° | 41 / 9 |
| `crv_Door_Speed.crv` (8 doors; translations) | bell: 0.1 → 2.09 (at 0.46) → 0.1 | open 90° / slide 1 m / 1.05 m | 202 / 129 / 135 |
| the smash motion (bash, zombies): `m_SmashRotationType` 1 on every door | 90° / `m_SmashRotationTime` (0.5 s) = π rad/s | open 90° | 30 |

### 6.3 Closing (`0x10154080`, Closing's update) [V]

```
remaining = |MTH_VecAngle(Y, initSight, axis)| in degrees
speed = type 0: MTH_FloatCurve(m_CurveSpeed_RotationClose, remaining / m_RotationAngle); type 1: as opening
s = MTH_VecAngle(initSight, Y, axis); sign = s > 0 ? +1 : −1
if fast close (D+0x6A5): speed ×= 4
object vt+0x30(MTH_VecRotate(Y, sign · speed · dt, axis), axis)
a = MTH_VecAngle(Y', initSight, axis)
if (sign == −1 and a <= 0) or (sign == +1 and a >= 0):                           // passed the closed sight
    fast close off; object vt+0x30(initSight, axis); event 10; tracked sound stopped; item 1 (Close_Stop)
D+0x694 = (m_RotationAngle − opened angle D+0x600) / m_RotationAngle
```
Translation back: the same with the direction reversed and the curve at r; the fast close ×4 too. The fast close is set only by the commode behaviour (0x4C, update `0x10101A60`; `0x10155FE0(…, 1)`; [commodes](commodes.md)): when the player pushes a door's commode and the door is open or hidden, it closes the door fast [V call].

## 7. The player's side

### 7.1 The callback [V]

`rabbids::InteractiveCallback` (`0x1015E4D0`: hash `0x4E7CAE20`, size `0x270`, constructor `0x1015D4B0`, vtable `0x1032B188`) is an `InteractiveTemplate` (`0x10161ED0`: `0x75865BC3`, `0xD0`; `m_InteractiveTemplateType` at `+0x30`, the camera fields `+0x48`–`+0x9C`) with, at: `0xD0 m_Button`, `0xD4 m_AdditionalButton`, `0xD8 m_Press`, `0xDC m_InteractionDuration`, `0xE0 m_Reach_Position`, `0xE1 m_Reach_Orientation`, `0xE4 m_Reach_Waypoint`, `0xEC m_Reach_Teleport`, `0xF0 m_SpeedAtInteractionPosition`, `0xF8 m_AllowedAngle`, `0xFC m_Range`, `0x100 m_Angle`, `0x104 m_Direction`, `0x108 m_Position`, `0x114 m_PositionGlobal`, `0x120 m_ZoneInteraction[2]`, `0x138 m_ScaleZoneWithDist`, `0x139 m_CheckCollisionToInteract`, `0x13A m_InteractivePositionUpdate`, `0x13B m_ForceInteraction`, `0x13C m_Text`, `0x150 m_AnimToPlay`, `0x154 m_RenderParamId`. Its methods the doors use: vt+`0x10` init (`0x1015E440`), vt+`0x48` update (`0x1015D790`), vt+`0x58` / +`0x5C` the prompt (`0x1015DB70` / `0x1015DD70`), vt+`0x84` the allowed angle, vt+`0x98` the button's action (`0x1015E080`: `m_Button` 0 → action 10 INTERACTPRIMARY (E), 1 → 8, 3 → 22, else −1), vt+`0x94` `m_Press`, vt+`0xA0` `m_Reach_Position`, vt+`0xB0` `m_AnimToPlay`, vt+`0xC4` begin (`0x1015E300`), vt+`0xC8` use (`0x1015E380`), vt+`0xCC` end (`0x1015E3E0`), vt+`0xD0` the template's input test (`0x101614C0`).

**The door's values.** With `m_ForceInteractionParams` (224 doors) init writes: `m_AllowedAngle` **30**, `m_Range` **2.5**, `m_Position` **(0.6, 0, 1.4)**, `m_PositionGlobal` 0, `m_ZoneInteraction` (−0.6, 0, −0.3) and (0.6, 0, 0.5); the instances' own values (45°, 2.5, (0.75, 0, 1.4) on most) are overwritten. The rest keep the `.rflxi`'s: `m_Button` 0 (E), `m_Press` 0 (a press), `m_Angle` 360, `m_Direction` 0, `m_Reach_Position` 0, `m_InteractivePositionUpdate` 1, `m_CheckCollisionToInteract` 1, `m_AnimToPlay` 0 (−1 in 76 instances), `m_needToUseThirdPersonView` 0, `m_CameraMode` −1. While the door is open or opening, the allowed angle is **360** (any view direction), back to 30 when it closes (section 5.3). Every frame (`0x1015D790`) the interaction point (`cb+0x234`) is the object's position at the callback's init (`cb+0x228`, `0x1015E440`) + its current rotation × `m_Position` (`OBJ_VecLocalToGlobal`, with `m_InteractivePositionUpdate`; without it, the initial matrix's) + `m_PositionGlobal`, so **it turns with the leaf** about the hinge; its direction (`cb+0x240`) is a vector (`cb+0x21C`) turned by `m_Direction` about Z [I: which vector].

### 7.2 From E to the door [V]

1. The manager selects the enabled callback (`cb+0xA1`, section 5.4) and E is pressed: the template's input (`0x101614C0`) calls vt+`0xC4` (`0x1015E300`).
2. Begin: the door's `cb+0x188` delegate (`0x101567B0`): when a lock that blocks is on the other side (`0x10155760`), `m_Text_LockedOtherSide` for 1.5 s (`0x1015DF70`; a message: the E prompt hides and the text alone slides in, [../formats/fire.md](../formats/fire.md) 7.4) and item 10 (Handle_Shake), and the use is refused. Otherwise the actor starts its interaction (`0x10161CE0` → `0x100E0190`, the user kept at `cb+0xA8`).
3. `0x100E0190` picks the behaviour by `m_InteractiveTemplateType` (0 for doors) and the template's vt+`0xE8` (`cb+0x160`): 0 → behaviour `0x34` (vtable `0x1031AB78`), 1 → `0x35` (`0x1031ABAC`). The door's init set `cb+0x160` = 1, so a door gets **`0x35`**.
4. The behaviour's update (`0x101049C0`, shared by both) walks and turns to the interaction point for up to 1.5 s when `m_Reach_Position` asks (its start `0x100F8520`; not for a door's own callback, but for a lock that sets it at its begin: the lockpick's 14 shipped locks without a teleport walk to the callback's point, the barricade's removal likewise, and the ones with a waypoint teleport or walk to it: `BehaviourInteraction::walkIn`, loot.md 4), then calls the template's vt+`0xC8` → `0x1015E380` → the door's `cb+0x198` delegate, **the use** (`0x101569C0`, section 6.1). Then, with vt+`0xE8` 0 it would play generic action `0x27` (or `0xD2`) with `m_AnimToPlay` and wait for it (`0x1025BF60`, `0x1025BF90`, `0x1025BEA0`); with 1, the door's case, the behaviour ends there.

So the door starts moving when E is handled [I: that the reach phase is skipped on the first update when `m_Reach_Position` is 0; in the engine, E pressed on frame 31 starts `0x35` that frame and the door enters Opening on frame 32], swings away from the player, the player plays **no animation** for it, and the view isn't taken (the door callback's camera fields are the defaults: no third-person view, camera mode −1) [V data, I that behaviour `0x35` reads nothing else]. The locks' callbacks are different: `m_needToUseThirdPersonView` 1, camera mode 5, camera actions 100/101, `m_Reach_Position` 1 with a waypoint (`POS_MCanimBlb.obj`…) and animations (section 11).

## 8. Collision

### 8.1 The COB follows the door [V]

The COB is the object's component; the DYN collides in the COB's space from its owner's matrix (`0x7BB470`, [../formats/physics.md](../formats/physics.md) 2.4), so it's wherever the object is when the character applies. The door moves at apply rank 30, the player's puppet's DYN applies at rank 11: **the player meets the door where the previous frame left it**.

The DYN's moving-COB pre-pass (`0x7BAD20`) carries a character by the COB's move from its **old** transform to its current one. `0x633B20` returns the current transform for an object without control flag `0x100`, which no door (no COB in the game) has, so the carry is exactly zero for doors [V]. A door that swings into the player therefore pushes it only through the regular contacts: at the next apply the sphere starts inside the leaf's box (12 triangles, 0.10 m thick), each face whose plane it crosses with its centre inside the triangle gives an embedded contact (code 666, time −1: out along that face's normal to r + 1 mm), and the embedded report with the smallest move wins, which is the face on the sphere's side [I: the DYN's rules applied to a moving box]. Run in the engine (`player_door_push`): the player standing in the open leaf's arc at (−75.253, 11.156) and closing the bedroom door is carried back through the doorway, 1.07 m over the 40 frames of the close, to (−76.320, 10.826), lifted up to 5 cm and without a ground report around frames 256–260. An embedded contact moves the sphere but leaves its speed as it was (the response is skipped for `0x80000000` reports, [../formats/physics.md](../formats/physics.md) 2.3).

### 8.2 Stuck actors [V]

When the door reaches Closed or Opened (`0x10152730`, from both enters):
1. Two filters are queued (`SCR_AddFilter`, `0x63C7C0`): `0x10001` with `0x13` keeps the modifiers of class 0x13 (zones), `0x90001` with `0xD` those of ID 13 (`0x63CBF0`: the modifier's `+0x10` and `+0x14`). ID 13 is the puppets' body zone: the player's `Puppet_HM_First_1.zde` (`A8D0049E`, a box ±0.45 × ±0.35 × −0.05..1.1 m) and its `($38D)` copy, the zombies' `Zombie_puppet_1.zde`, the turret's, the explosive barrels' (45 files).
2. `ZDE_OverlapSnPBvBvGetAllObj` (2402, `0x80A9F0` → `0x7752E0`) on the door's zone (`D+0x564`), at most 8: the objects whose bodies the zone's body is paired with in the sweep-and-prune (the reference's pairs, `+0x6C` / count `+0x70`, type 3 skipped), each once, of an active object (`0x602FE0`) that passes the object filters (`0x63CDB0`) and the modifier filters; then the filters are cleared (`0x63C8C0`). Without its zone (`D+0x564` null) nothing happens. The pairs need the door's zone on the body zones' layer, 2 (zones pair only within their layer, [../formats/physics.md](../formats/physics.md) 3.3): of the zones on the data's `GPE_Door*` objects 148 are on layer 2 and 366 on layer 1, whose doors never find a puppet (the bedroom's `GPE_Door_MetalClassicBlue($DAD)_0` does) [V code + data, 2026-10-07].
3. For each: its first `rabbids::Puppet` (`0x10140E70`: class hash `0x83535F61`); its DYN (`OBJ_MDFGet` class 0x15) whose last apply ran out of iterations (`DYN_FlagsGet` & `0x10000000`: every collision pass ended embedded, [../formats/physics.md](../formats/physics.md) 2.3).
4. The target: the door's position + 0.6 × its X (along the leaf, `0x1031E214`) + 0.8 × its sight (`0x1031AFE0`), the sight negated when the puppet is behind the door ((puppet − door) · sight < 0).
5. The puppet's actor (`+0xBC`), when it has one, is placed there facing the puppet's sight, Z up: `0x1025C8C0(target, sight, (0, 0, 1), 1, 0, 1, 1)`. That is the actor's object moved (vt+`0x1C`, vt+`0x30`); its puppet placed at it (vt+`0xB0` = `0x10255A20` → `0x1025C910`: a target block, `0x100909D0`, with the actor's position, sight and banking, the speed the puppet's `+0x264`, placed rather than moved, `+0x51`, given to the puppet's vt+`0xD8`; the actor's `+0x188`; the puppet's category reset, vt+`0x120`(vt+`0x124`() = 0)); the actor's behaviours of channel 2 killed (`0x1025DB70`), its fall's reference at its height (`+0x304`); and its vt+`0x60`(1) (`0x100E1670`: the puppet's look set to the actor's sight with the pitch 0, vt+`0x108` = `0x1007A720`).

The zones are trigger volumes only: nothing in the `.zde` runtime moves anything ([../formats/physics.md](../formats/physics.md) 3.3).

### 8.3 MOTION [V code; I semantics]

The door's `.mtn` body 0 (kinematic box, group 1: props collide with it; rays and shots see it) is on while the door rests and off while it moves; body 1, the **door zone** (group 19, rules `0x1012`: groups 1, 4, 12, so props; `m_doorZoneRotationStrength`, `m_doorZoneCentrifugalStrength`), is on only while it moves (Moving's enter `0x101547F0` / exit `0x10154890`, init). The switch is the body wrapper's vt+`0xAC` (`0x728D40`: every shape's vt+`0x68`). Kinematic bodies are driven to their object's transform before MOTION's substeps ([../formats/motion.md](../formats/motion.md) 3). So a moving door sweeps props (the Safe House's shopping cart) out of its way; the player's DYN never sees MOTION.

### 8.4 The Safe House shutter to the subway [V code + data; run 2026-10-14]

`PFB_GPE_MetalShutterDoor($ADD)` (`ADD23DBF`, `SafeHouse_Common`, (−34.902, −0.850, 60.909), sight −X: the Safe House room on −X, the subway's west landing on +X) is a translating door, 1 m up (+Z). Its COB (`GPE_MetalShutterDoor.PC.geo`, `ADD1B420`) is a box 4.67 m wide, 0.13 m deep, from 0.25 m to 3.05 m above its origin: shut, it leaves the 0.25 m gap that `LD_ZDE_ZombieCrouchAreaShutter` lets zombies crawl through; open, 1.25 m.
- **Opening.** In M02, `LD_MissionObj_SEQ_M02_LATER` [9] switches `AI_DL_SafehouseRoomtoSafehouseSUB` on once objective 1 is validated; its "CheckLoadingOverToOpenShutter" unlocks and opens the shutter (`Exec_UnlockAll`, `Exec_OpenDoor`) once the subway's state has loaded, and closes it again ("CheckPlayerFarEnoughToCloseShutter") once the player is out of both loading zones and no zombie is in the crawl zone. The shutter's own sequencer (`GPE_MetalShutterDoorSEQ.ai`) applies `PFB_GPE_SlideArea` under it while it's open ("Activate SlideUnder", `Exec_GaoControlFlagSet` mode 2) and takes it off when it's shut. The second shutter `($ADD)_0`, 5 m north, does the same with `PFB_GPE_SlideArea($ADD)`, but its object isn't applied from load (section 2.1's flags, `0x2000CD3`) and the subway's wall `DEC_TOPO_Subway_Main_ETAGE_WEST` closes its doorway on that side (x −34.96).
- **The slide** is the slide area's (behaviour `0x49`, action 349, [../player.md](../player.md), Slide under): 1.963 m forward with the head sphere off. The feet and torso spheres pass under the open shutter's edge without a contact.
- **The fake shutter.** `GPE_MetalShutterDoor_SafeHouse_FAKE LEF` (`DAD00DCA`, the subway's `MSafeHouse_Topo_LD`, (−34.900, −0.900, 60.915)) is a closed shutter in the same doorway, with a COB from the floor up (`GPE_MetalShutterDoor_C_Mover.PC.geo`). Its control flags `0x12000CC3` have the file's `0x400` but not `0x4`, so the object's initialisation clears its applied bit (`0x632250`: `0x8` from `0x4`; `0x632BA0`: `0x400` from `0x8` and its fathers'), and the DYN's pairs skip it (`0x7B8F60` → `0x602FE0`); the COB modifier's apply change (`0x6B9830`) frees its sweep-and-prune reference too. The only script that names it, `SEQ_Default($DAD)` in `MSafeHouseSu_TopoSAS1_LD` (`Test_AlwaysTrue` → `Exec_GaoControlFlagSet` mode 1 on it and `DAD00DC5`), sits on an object that isn't applied either (`0xC51`) and that no script applies, so it never runs: in the game the fake is never there.
- **Bug fixed (2026-10-14).** The engine took a scene COB's activity from the file's `0x400`, so the fake collided in every state that loads the subway: the slide stopped at x −35.384, the feet sphere against the fake's face at x −34.984 (`ZOMBI --headless --reports`: 62 contacts with `DAD00DCA` from frame 270), 0.48 m short of the shutter, and the subway was out of reach. The activity is now the run-time `0x400` the initialisation computes (`k3d::SceneCollisionObject::applied`, [../formats/physics.md](../formats/physics.md) 2.4); a run-time object's instance follows its object's flags (`cob::Modifier`). Check (`tools/check_shutter_slide.py`, regress.sh's `safehouse_shutter_slide`): from (−36.2, −0.85) facing +X with M02's objective 1 validated, the shutter is Opened at frame 167, SLIDE UNDER is offered from 170, E at 201: the slide runs from 201 to 316 and the player stands at (−34.103, −0.974), 0.8 m past the shutter's plane, on the subway's floor, with no contact with the fake.

## 9. Sounds and effects

### 9.1 The door's kit [V]

The door plays through `rabbids::Entity`'s sound helper at `D+0x78` (`0x1003A180(item, tracked, …)`: its own untracked list at `+0xC` or the tracked one at `+0x20`; `0x1003A4B0` stops the tracked one), on the door's `.skm` (kit rank 0). Items, the same numbers in every door bank (`GPE_Door_Wood_Reg_Classic.snk`, `GPE_Door_Metal_Reg_Classic.snk`, `GPE_Door_Lock_Magnetic_*.snk`, `GPE_Door_Metal_Shutter_Safehouse.snk`):

| Item | Set (wood) | Played |
|---|---|---|
| 0 | `…_Close_Start` | Closing's enter (tracked) |
| 1 | `…_Close_Stop` | closed (tracked list stopped first) |
| 2 (3 the same set) | `…_Open_Start` | Opening's enter when the use asked for it (tracked); 3 on a bash |
| 8 | `…_Open_Stop` | opened |
| 10 | `…_Handle_Shake` | refused (not idle, triggers missing, locked from the other side) |
| 4 | `…_Explo` | destroyed |
| 5, 6, 7 | `…_Shake`, `…_Boom`, `…_Crac` | zombies hitting it |
| 9, 11 | `…_Board_Nail_UnLock` / `_Lock` | barricades |
| 20, 21 | `GPE_Card_Swipe_01`, `…_Refuse` | card locks |
| 30 | `GPE_Door_BarricadeOn_Gen` | barricades |

The shutter's bank loops `…_Slide_Lp` on 0 and 2 and stops it with 1 and 8.

### 9.2 The sound-field door [V]

`0x10156F50` ties the door to the level's sound fields (`snf::Interface`, DLL global `0x1039A120`; exe vtable `0xC90010`, [../formats/sound.md](../formats/sound.md), Sound fields):

- **The fields.** `rabbids::SoundManager` (`Mng_Sound.obj`, the kit world `_kit_interne`; hash `0xC0C58179`, size `0x260`, registration `0x102A5BC0`, constructor `0x102A3CB0`, vtable `0x1034A170`) keeps them. Its attach (vt+`0x0C`, `0x102A5770`) sets the AI manager's `+0x40` and empties its list (`+0x74`: data `+0x78`, count `+0x7C`, 8 bytes each: the field modifier and its object's handle).
  - Each of the game's 53 sound field objects (`SND_SNF_*.obj`) has a `rabbids::SoundAreaForManager` AI (hash `0xEC5EABBC`, size `0x30`, registration `0x102A6020`, vtable `0x1034A3D8`). Its init (vt+`0x14`, `0x102A5F50`) adds its object's field (`OBJ_MDFGet` class 0x17) with the object's handle (vt+`0x14`, `0x10006150`) to the list. The add (`0x102A45B0`) drops the entries whose object is gone on the way and keeps one entry per field. It then hooks `BeforeDestroy_CB` (`0x102A5F00` → `0x102A50B0`: the field taken out).
  - The manager's update (vt+`0x4C`, `0x102A51A0`, the AI manager's update after `0x1029FF80`) has two parts. The first fades global sound parameter 0 (`+0x254`) by whether the four views' listeners are in the sound zones its vt+`0x48` collects (`0x102A4C00`: every object's zone of ID 5; **not built**: no shipped `.zde` has ID 5, so the list is empty and the fade stays 0, `tools/data_census.py zones`). Then `0x102A5370`: the first field whose layer 1 has a current bind (vt+`0x10`) gives global parameter 16 (`slib::ai` +`0x88`, id `0xA6`) its progression (vt+`0x18`, kept in `+0x84`).
- **The search.** Once (flag `0x8000`), for each entry whose handle is valid, the door searches both layers: vt+`0x28`(field, layer, door position + 0.5 z, 1.0) (`0x6E5A80` → `0x6DD8F0`). That is the point in the field's space, then the layer's binds in `m_sortedBindIndex` order: the first whose box holds it, up to 1 m above the box's top (`0x6DE010`), and whose shape holds it (vt+4). The result is the bind's UID or −1.
  - The result is stored into `D+0x620` / `D+0x624` **whatever it is**. A found bind also clears `0x8000` and keeps its field and handle (`D+0x628` / `+0x62C`, `D+0x630` / `+0x634`). So a field later in the list overwrites a bind found in an earlier one with −1, while `0x8000` stays cleared: that door never sets its open level again ([../known-bugs.md](../known-bugs.md) #37).
- **The open level.** Whenever its open state changes (and right after the search), the door calls vt+`0x1C`(field, layer, bind, 1 or 0) (`0x6E5B90` → `0x771DF0`: the bind by its UID; `0x779A90`). That sets the bind's shape's **open level** (`+0x60`, clamped to 0..1; 1 from the shape's constructor `0x779210`). The state is open while opening or open (flags `0x1` or `0x4`), or always when `m_IsDoorImpactSoundBind` is 0; closed otherwise. A closing door stays open (flag `0x4` stays until Closed's enter) until it's shut.
- **The effect.** Every shape's progression ends with `0x84C080`: p' = clamp((1 / max(o, 1e-6)) · (p − 0.5) + 0.5, 0, 1). Open (1), the two rooms' beds cross-fade across the doorway; shut (0), the fade becomes a step at the quad (p 0.5 inside it stays 0.5), so the other room isn't heard through a closed door. A layer-0 bind borrows its shape from a layer-1 bind with the same slot tag, so one level serves both layers.

**What the data gives** (`ZOMBI --headless --fields`, the binds each door's first update found):
- In the Safe House room state, 9 of the 27 doors find a bind:
  - on both layers: the bedroom door (`Door3b`), `GPE_Door_Wood02($DAD)` (`Door8`), `…($DAD)_0` (`Door12`), `GPE_Door_WoodBlood01e($DAD)` (`Door11`), `PFB_GPE_Door_Wood05ens($DAD)_2` (layer 0 `Door14`, layer 1 `Door15`: one shape) and `…_3` (`Copy of Door8` / `Door16`);
  - on layer 1 only (the binds the ambience layer doesn't list): `GPE_Door_MetalGridCardLock($DAD)` (`Door3a`), `GPE_Door_WoodBlood01e($DAD)_1` (`Door6`), `…_2` (`Door7`).
  - The others' hinges are outside every bind's shape.
- In `M06_PalacetoPalaceSAS1`, the two fields are `SND_SNF_MBukPaPa` and then the lift's `SND_SNF_BukPaPa_TopoSAS1`. Only the digicode door to the BlackLight room (`GPE_Door_MetalCodeLocker($AFD)`, (−265.55, 112.20)) is in a bind (`0x80000007` / `0x80000008` of the first field). The second field takes it back to −1 (known-bugs #37 [I: that the game initialises the two fields' objects in the worlds' order]), so no Palace door cuts the ambience.

Checked in the engine (`player_door_field`): from (−76.6, 11.156), the eye 0.86 m into `Door3b`'s Living side, with the door shut the layer-0 progression is 0: Living at 0 mB, Hall −10000. On frame 32 (Opening's enter) the level goes to 1 and the progression to 0.1454: Living −137 mB, Hall −1675 mB. It stays so through the open, the close's start and the close. On frame 224 (Closed) it's back to 0 / −10000.

### 9.3 Effects

Opening, closing and resting play no particles. The zombies' hits use the dust templates loaded at start (`0x10157260`: `VFX_Dust_WoodDoor1_Step1..3`, `VFX_Dust_MetalDoor1_Step1..3`, keys `0x4BD03ADA`, `…AF5`, `…AF7`, `…B3D`, `…B41`, `…B45`, shared by the doors, `0x1001DD40`): the first two for the shake's parts, the third for the burst (11.5) [V].

## 10. Sectors [V]

Doorways have sector portals (the Safe House: `PTL_RoomShopsToExitDoor`, `PTL_RoomShopsToSubway`…), but **nothing closes them**: every shipped portal has flags 0, the table has no portal native (`ViD_*` are sector queries, `ViD_SectoUpdateApply` is the only one the DLL calls), and the door code touches no sector. A closed door hides what's behind it only by its depth; the view still traverses the portal ([../formats/world.md](../formats/world.md), Sectors). The door object is re-placed in its sectors as it turns (the flush, `0x610AE0` → `0x63E1E0`).

## 11. Locks and kinds of doors

### 11.1 `rabbids::DoorBlocker` [V]

`0x1016E730`: hash `0x649C41A8`, size `0x448`, constructor `0x1016BDC0`, base `AIBasic`. Fields: `0x30 m_IsEnable` (int), `0x34 m_IsOn`, `0x38 m_Visual {m_Blocker, m_Position, m_DestroyedBlocker}` (the bar or plank object shown), `0x54 m_LockType`, `0x58 m_InventoryItem`, `0x5C m_CommodeSide`, `0x60 m_CommodeDistance`, `0x64 m_CommodeSynchroOffset`, `0x68 m_Digicode_UnlockNumber`, `0x70 m_PrepperHack_trigTest`, `0xF0`/`0xF4` `m_PrepperHack_dialogInit`/`End`, `0xF8 m_templateID`, `0xFC m_UseOneTime`, `0x100 m_Overtime`, `0x104 m_OvertimeApplicationDRC`, `0x108 m_LockUnlockCallback` (an `InteractiveCallback`), `0x378`/`0x38C`/`0x3A0` `m_Text_Lock`/`FailUnlock`/`Unlock`, `0x3B4`/`0x3C4` `trig_exec_lock`/`unlock`.

- **Active** (`0x1016CFE0`): type 0 never; type 5 when enabled and `L+0x430` is clear; the others when enabled. A lock **blocks** the door when it's active and on (`0x10155680`).
- **The barricade rule** (init `0x101574C0`): count the type-4 locks (the call to `0x1016CFE0` in that loop has its result dropped); if there are two or more, or any active lock of type 3, 7, 8, 9 or 10, every type-4 lock's `m_IsEnable` becomes "no active 3/7/8/9/10 lock" and, when that enables it, `m_UseOneTime` 0. So a door with two plank slots and nothing else offers "NAIL BARRICADE" on both, whatever the data's `m_IsEnable`.
- Opening a door with no active barricade switches off every lock but a blocking commode (`0x10155F40`).
- **A switch after a use** (`0x1016E110(succeeded)`): `m_IsOn` flipped (`0x1016DE80`); then a padlock, card, card lock, digicode or hack (3, 7, 8, 9, 10) sets every padlock of its door the same (`0x1016E020`) and, switched off, opens the door for its user (`L+0x3DC`, which its activation `0x1016D960` keeps: `0x10156000(user, 0, 1, 0)`), a key card or digicode (7, 9) switching every lock off (`0x10155F40`); a barricade (4) sets every barricade of its door the same (`0x1016DF50`: on, its visual applied and rendered with only the second of its visual modifiers rendered, `0x1016CE60`; off, its visual neither). The scripts' `Exec_Lock` and `Exec_RealLock` enable a lock (`m_IsEnable` 1) and, when it's off, switch it on through it, then clear the scanner pickable's `+0xCC` (`0x1001B0F0`, `0x101E0620`); in the opening's data, M03's `LD_MISSION_OBJECTIF_SEQ_M03_ALTER` locks the Safe House's two card-lock grid doors again (`Exec_Lock` mode 2: their lock 0, type 8) and `LD_Seq_COmmon` one of them (`Exec_RealLock` 0) [V code + data].
- **Sides.** The door tests a lock's side against the lock's visual object (`m_Visual.m_Blocker`: the bar, a plank, the commode), with the door's sight (`0x101529D0` for player 0, `0x10155760` for the callback's user; the projection `0x103013A0`). A lock that's on, on the player's side, disables the door's callback (`0x101556F0` in the late update): its own prompt is offered instead. From the other side the door can be selected, and E is refused at the begin with `m_Text_LockedOtherSide` ("Locked Door", 1.5 s) and item 10. A lock **without** a visual (padlock, key card, card lock, digicode, hack) counts as on the player's side for the first test, so while it's active and on the door can't be selected from either side, only the lock (stage 4). In the Safe House room state: the six card-lock doors and the two shutters can't be selected; `GPE_Door_WoodSafehouse($DAD)`, its plank slot on the −X side nailed, says "Locked Door" from the +X side.

| Type | Text (lock / unlock / refused) | Animation (`m_AnimToPlay`) | Slots / blocking at load | What it needs |
|---|---|---|---|---|
| 0 | – | – | 180 / – | nothing: an attachment's visual (`GPE_Door_MetalAttach01F/B`) |
| 3 padlock | 35 "LOCKPICK" / 0 "OPEN" / 49 "Need Lockpick" | `0x1000001` | 172 / 26 | the lockpick (inventory), `AppDoorPicking` |
| 4 barricade | 19 "NAIL BARRICADE" / 18 "REMOVE BARRICADE" | `0x1000035` (`0x1000006` on one) | 119 / 16 | planks (inventory) to nail |
| 5 commode | 11 "PUSH" / 11 "PUSH" | – | 10 / 4 | a shelf pushed in front of the door or aside with Q (`m_CommodeSide`, `m_CommodeDistance`; [commodes.md](commodes.md)) |
| 6 bar | 32 "REMOVE BAR" / 32 / 46 "Blocked Door" | `0x1000038` | 200 / 28 | the bar's removal animation at a waypoint (`POS_AnimeRemoveBarF/B`); only from its side |
| 7 key card | – / 43 "USE KEYCARD" / 44 "Keycard Required" (55 "Need Security Clearance", 56 "USE RETINAL SCANNER" on the bunker's eye door) | – | 10 / 10 | the card in the inventory (`m_InventoryItem` 506, 517, 523–526, 535); mirrored, below |
| 8 card lock | same ("USE KEYCARD" / "Keycard Required") | – | 7 / 7 | opened from elsewhere [I]; a try always fails with the text (11.1a) |
| 9 digicode | 64 "ENTER CODE" / 65 "Code Required" | `0x100003D` | 16 / 16 | `APPDigicode` on the DRC, `m_Digicode_UnlockNumber` |
| 10 DRC hack | "OPEN" / "Scan for remote hack." ("Locked Door" at the nursery's) | – | 5 / 5 | the scanner's hack: the door scanned (its pickable's type 0x52) arms it, the Prepper's line, 5 s, his test or the door's gate, the end line and the door opened ([../gameplay/scanner.md](../gameplay/scanner.md) 5; M02's supermarket `GPE_Door_PrepperDoor($EFD)`, the nursery's, the palace's); the Safe House shutters' are opened by the scripts |

**The key card's use** (type 7) [V DLL, run]. Its callback sits on the door's object: the late update (`0x1016E060`) gives it the door's position and sight and enables it while it's offered (active, not used up, the door closed), so "USE KEYCARD" is the door's prompt from either side (the door's own callback is off while the lock is active and on). The begin (`0x1016D660`) always lets it start (`+0x444` = 2). The activation (`0x1016D960`, the callback's use) keeps the user (`+0x3DC`) and marks a use to finish (`+0x3E1`); with the card in the GamePad inventory (`0x101F6E30`) it succeeds and the card is taken off (`0x101F94C0`: a quest item, as every card is, off the quest items' list); the door plays the reader's sound (`0x1016D2B0`: item `0x14` accepted, `0x15` refused). The lock's update (`0x1016C0C0`), once the callback is no longer in use, switches the lock (`0x1016E110`: off, the padlocks the same, the door opened for its user, every lock off) only when the DRC manager's table has the use's GamePad application: `0xE` (`DRC_AppDoorInteraction`, which the table's init `0x102AB360` never fills), else the type's, `0x10` for a key card (`DRC_AppSlider.obj`, `rabbids::AppSlider`, hash `0xB03866A2`, a `DRCApplication` whose slides are the Wii U's). A refused card shows `m_Text_FailUnlock` ("Keycard Required") for 1.5 s to the user (`0x1015DF70`, which `Test_DoorUnlockFailed` sees) with the door's sound 10; a code card (`0x101E0520`: 506, 517, 523–526) with the scanner's door hacking device (`0x101D8200`, level 5) changes that text's rank to `0x4C` for good. In M02 (Safe House, `GPE_Door_WoodCardLocker($DAD)`, the badge 523): the refusal activates objective 3 ("Find Badge") and the Prepper's "You'll need a keycard to get out"; with the badge the door opens and "That's the one." plays.

**The barricade's use** (type 4) [V DLL, run 2026-10-15]. Each plank slot's callback sits on the door's object (the late update gives it the door's position and sight) with the door's forced interaction values (`0x101574C0`: every lock's but a commode's, 30°, 2.5 m, (0.6, 0, 1.4), the zone (−0.6, 0, −0.3)..(0.6, 0, 0.5); a barricade's or bar's camera mode −1 and `DOF_Barricade`'s render parameter `0x203` when its default mode is 0), Q (`m_Button` 1). Its init (`0x1016E250`) clears its damage, renders only the second of its planks' four visuals (the nailed look; the third and fourth are the damaged ones), raises `m_Visual.m_Position` to 1.5 m and ±0.02 across, gives a nailed slot the removal's generic action `0x1000035` in the third person, takes the planks out of the callback's collision tests (`0x10161350`) and sets its camera's default mode 0. The planks stand at the door's position plus that offset in their own axes (the update's placement, `+0x3E4`), applied and rendered while on. **Nailing** (off, "NAIL BARRICADE"): the begin (`0x1016D660`) wants the hammer (511, a quest item, never used up) — else AITexts' 0x21 "Need hammer" for 1.5 s — then a plank (519) — else 0x20 "Need planks" (the players list's `m_LocalizationMenuBank`, file 7) — with no generic action, in the first person; the use (`0x1016D960`) takes a plank (`0x101F4450(0x207, 1)`), shows the planks (`0x1016CE60`), clears the door's zombie damage (`D+0x644`), plays the door's item `0x1E` (`GPE_Door_BarricadeOn_Gen`) and ends the interaction (generic `0x10000`); once the callback isn't in use the update switches it on and every barricade of the door with it (`0x1016DF50`), so one nail does both sides, and the next use's action is the removal's. **Removing** (on, "REMOVE BARRICADE") [V DLL, run 2026-10-15]: with the hammer the begin walks the player to the slot's waypoint (`POS_AnimeBarricadeF/B`) for `Interaction_RemovePlanks_Begin` (`0x1000035`, `MC1_ACT_W00_Door_Brcd_Bg`, then its loop `_Cy`) in the third person with `DOF_Barricade`: the slots' callbacks have camera mode −1 and default mode 0 (the data's, kept by the lock's init), so the interaction (`0x100F8520`) asks the camera's mode 0, attached to the third-person animation's camera prop (CamProp1), which these animations hold about 0.7 m in front of the survivor, 1.7 m up, looking back at him (the TV's shot while the GamePad is used); the hammer (the puppet's copy of `m_HammerTemplate`) is shown and linked to RightProp1 while the action has signal list `0x177A` (`0x1007F2B0`), as action `0x129` does; the use asks the GamePad's mashing application (application 30, `rabbids::APPMashing`, `DRC_AppMashing.obj`: `0x102AC4B0`), gives it the lock's succeeded flag for its result (`+0xB8`, `0x101CF340`) and opens it in mode 4 on the door with 8 presses (`0x102ACA00`, `0x102304C0`); without the hammer any more it's cancelled. The mashing (`Rabbids/UserInterface/GamePad/APPMashing.cpp`) shows on FIRe's player 1 (`dps_mashing_application`, `displayMashEvent("1", "4", "5", "4", the menu bank's 5:0xDF "Close")`, the bar, `TAP`, Q Close) over the GamePad's screen; each press adds 50 / 8 to its gauge, which falls by 50 / 3 a second down to 1, with the kit's `HUD_DRC_AppMashing_PointGen_Up` (item 3); at 50 the icons hide, and 0.7 s later it succeeds and closes; Q, Escape or the X (the DRC manager's `0x102ABEA0(0, 0)`) gives up. Its presses come from action `0x103`'s binding in the menus' set (the controller's `+0xBC`), a key and pad button binding (vtable `0x103194D0`, made by `0x10005210`): the key's source held and changed (`vt+8`, `vt+0x10`: on PC E, as the maintainer saw in retail, plan.md's check 17) and the button's (`vt+4`, `vt+0xC`: the pad's A, read apart since 2026-10-15, each source with its own last gauge `+0x100` / `+0x108`); a third source is the touch pressed in its area (0.291..0.737 × 0.361..0.603 of the window: on PC the mouse clicked there). Each source adds only when the gauge hasn't moved since its last press. Its closing (`0x1022F3A0`) writes the result into the lock and marks it done, and with nothing current the switch turns the minimap back on, whose manager part (`0x101CF790`, type `0xB`) turns the GamePad screen off again the frame after (`player_barricade_remove_display`: views 2 and 3, with the pointer's "+" from a mouse moved while the mashing let it go, leave the TV); the lock's update then plays `_Success` (`0x1000036`, `_Up`) or `_Fail` (`0x1000037`, `_End`), and at the interaction's end switches every barricade off (the planks hidden) or shows `m_Text_FailUnlock`. **Strength**: while nailed, each active barricade adds its `m_Overtime` (12 s) to what the zombies must deal before the door gives way (`0x10152ED0`; a lock in use adds its `m_OvertimeApplicationDRC`, 7), and takes the door's damage (`0x1016D1D0`): past a third, two thirds and all of `m_Overtime` above the damage it was nailed at, its third, third and fourth visuals with `VFX_Dust_WoodPlank_Step1..3`'s copies at the planks (`0x1016D2E0`); a burst without an opener breaks every barricade while the door's locked (`0x1016D010`: hidden, the fourth stage's dust, off) and cancels its use.

**The bar's use** (type 6) [V DLL, run 2026-10-15]. A bar (`GPE_Door_MetalBar01F/B`, "REMOVE BAR", text 32) lies across the door on one side, in a pair of brackets (`GPE_Door_MetalAttach01F/B`, the door's type-0 locks); both objects are hidden from load (`0x12000CC3`) and the locks' update shows them: with `+0x3E4` and `m_IsEnable` 1 every lock but a barricade or a commode with a visual (`0x1016C0C0`'s third branch) has it applied and rendered by `m_IsOn`, put at the door's position plus `m_Visual.m_Position` in the visual's own axes (`OBJ_VecLocalToGlobal`) and turned to the door's sight and banking. The init (`0x1016E250`) gives a bar's callback camera default mode 0 (mode −1 unless 4) and takes the bar out of its collision tests (`0x10161350`). Its callback sits on the door's object (the late update `0x1016E060`) with the data's values but the door's forced ones: E, `m_AnimToPlay` `0x1000038` (the player's action 0x12D), third person, `m_Reach_Position` with `m_Reach_Teleport` to `POS_AnimeRemoveBarF/B`, `m_Angle` 180 about the door's sight, so it's offered from the bar's side only; from the other side the door's own E says "Locked Door" (section 7.2). The begin (`0x1016D660`) always lets it start. The use (`0x1016D960` case 6) opens the GamePad's mashing (application 30, `rabbids::APPMashing`) in **mode 5** on the door with the lock's succeeded flag for its result (`0x102AC4B0(0x1E, 1)`, `0x101CF340`, `0x101CF320`, `0x102ACA00(5, door)`): the same screen and presses as the barricade's removal (above), mode 5's sound. Once it's done the update plays `0x1000039` (succeeded: the bar neither applied nor rendered) or `0x100003A`; at the interaction's end the switch (`0x1016E110`: `m_IsOn` flipped, nothing else for a bar), the application closed (`0x102ACBE0`) and, when it held, `m_Text_FailUnlock` ("Blocked Door", 46) for 1.5 s without the door's sound 10. In the engine (`player_door_bar`, the subway's `GPE_Door_MetalClassicBlue` at (0.31, 11.59), lock 2, from (0.9, 13.4) facing −Y): "REMOVE BAR" from frame 0, E at 61, teleported to the waypoint (0.914, 12.386), the mashing from 62, filled by twelve presses of E (frames 214–246), closed at 289, `0x1000039`, the interaction over at 389 and "OPEN" from 390; Q in the mashing gives up: "Blocked Door" and the bar stays. `subway_door_bar` renders the bar in its brackets.

The key-card objective placeholders (`LD_Place_Holder_KeyCard_Objective`, `rabbids::InteractiveObjects`) execute trigger lists when used (`0x1015FF90`), which include `Exec_OpenDoor` / `Exec_CloseDoor` on doors and `Exec_ActivatorEventDRCUnlockDoorPlaceholder` [V]; no shipped object names the unlock placeholder ([formats/census.md](../formats/census.md) 2.3).

### 11.1a Trying a door that cannot be opened [V DLL, run 2026-11-10; headless `door_tries`]

A door the player cannot open yet is still **tried**: its lock offers its prompt, E does something, and a failed try says why. Nothing is special-cased by type; it is the one path every lock takes:

1. **Offered.** The door's update (`0x10152090`) calls each lock's update (`0x1016C0C0`) and writes the lock's `+0x3D4`: the lock is active, not a used-up `m_UseOneTime` lock, and the door is closed (a barricade also not with a commode or bar on this side; a commode also while on).
2. **Enabled.** The door's late update (`0x10152040`) calls each lock's late update (`0x1016E060`): for **every type** (a commode takes its visual's object, the others the door's) the callback's base becomes that object's position and sight and its enable (`cb+0xA1`) is `+0x3D4`, a hack lock (type 10) not while it is armed and not done (`+0x43C`, `+0x43D`). The lock's update runs the callback's update (`0x1015D790`, which registers it with the interactive manager) whatever the type, then the placement of its visual, the minigame step and the use's end below. The old port ran these only for types 0, 3, 4, 5, 6, 7 and 9: **types 8 (card lock) and 10 (DRC hack) were never updated nor enabled, so a card-lock door and a hack door could not be selected at all**.
3. **The prompt** is the callback's text, `m_Text_Unlock` while the lock is on (`0x10098A10` at the init and the switches), the door's own callback being off while an active lock is on (11.1, Sides): "USE KEYCARD" (7, 8), "OPEN" (a hack, a padlock's unlock text), "ENTER CODE" (9), "LOCKPICK" (a padlock that is off), "REMOVE BAR" (6). A text whose entry is a message ("Locked Door", mu16_User0 1) is shown at once as the HUD message instead of a prompt ([../formats/fire.md](../formats/fire.md) 7.4).
4. **E.** Begin (`0x1016D660`: a padlock or digicode picks its generic action and view by the tool, a barricade checks the hammer and planks and may refuse with its own texts; every other type starts). The activation (`0x1016D960`) by type: 3 and 9 open their minigame when the tool is there (a padlock: a lockpick, 0x1F8); 4 and 6 the nailing or the mashing; **7** takes the card (`m_InventoryItem`) from the inventory and succeeds with it, the reader's sound 0x14 (accepted) or 0x15 (refused); **8** a card lock never succeeds while on (`+0x3D5` 0); **10** succeeds only when the door's scanner pickable is analysed (`0x1001B0F0`, `0x101E0570`: state 4 or 5) and the Prepper's test (`m_PrepperHack_trigTest`, else the door's gate `0x10152680`) passes; 0 and 5 succeed. The prompt is hidden (cb vt+`0x58`(0)).
5. **The end of the use** (the lock's update once the callback is no longer in use): the switch with the use's result (`0x1016E110`, 11.1) for the types that have an application and for 5, 6, 10, 8 and 4, and, **when the use failed and `m_Text_FailUnlock` is set** (its rank `+0x398` is not −1): a padlock shows it only without a lockpick; a bar shows it without the door's sound; a digicode shows none (its own screen); **every other type (key card, card lock, hack, barricade, commode) shows it for 1.5 s as the HUD message to the user (`0x1015DF70`) and plays the door's item 10, `Handle_Shake`, the locked rattle** (`0x1016CC78`, `0x1003A180`). A card lock or a code card (506, 517, 523–526 as `0x101E0520` says) with the scanner's door hacking device (`0x101D8200` on application 0x12) changes the text's rank to 0x4C for good.

| Lock | Doors (surveyed states) | Prompt | After E without the means |
|---|---|---|---|
| 7 key card | 8 locks (`GPE_Door_WoodCardLocker($DAD)`, `($DAD)_0`, `($EFD)`, `($EFD)_0`, `PFB_GPE_Door_WoodCardLock_80($ADD)`, `GPE_Door_MetalFenceCardLock`, `GPE_Door_MetalFence02` "OPEN", `GPE_DoorTeleport_BunkerScanEye` "USE RETINAL SCANNER") | "USE KEYCARD" | "Keycard Required" (or "Locked Door"; "Need Security Clearance" at the retinal scanner) and the rattle |
| 8 card lock | 6 (`GPE_Door_MetalGridCardLock($DAD)`, `GPE_Door_MetalGridCardLock`, `GPE_Door_WoodCardLocker($DAD)_1`, `GPE_Door_WoodCardLocker`, `GPE_Door_MetalNurseryCardLock`, `GPE_Door_MetalPalaceCardLock`) | "USE KEYCARD" | "Keycard Required" and the rattle, always (it is opened from elsewhere, not by a try [I: the DRC placeholders' scripts, 11.1]) |
| 10 DRC hack | 3 (`GPE_Door_PrepperDoor($EFD)` M02, `GPE_Door_PrepperDoor` in the bunker and the nursery, `PFB_GPE_MetalShutterDoor($ADD)`) | "OPEN" (the shutters have no text) | "Scan for remote hack." (M02, bunker) or "Locked Door" (nursery), and the rattle; scanned (11.1, 10), the hack opens the door by itself |
| 9 digicode | 11 | "ENTER CODE" | the keypad screen (its own); the lock's "Code Required" is never shown by the update, which skips type 9 |
| 3 padlock | 122 locks (17 on at load) | "OPEN" / "LOCKPICK" | "Need Lockpick" or "Locked Door" without a lockpick, and the rattle |
| 6 bar, 4 barricade, 5 commode | 77 / 107 / 10 | "REMOVE BAR", "NAIL / REMOVE BARRICADE", "PUSH" | "Blocked Door" (no rattle), "Need hammer" / "Need planks", none |

(`ZOMBI --headless --doors` prints a `door lock NAME i type T active A on O offered F enabled E text "…" fail "…"` line for each of a door's first four locks when the door is listed and whenever one changes. Counts: the locks listed by `--doors` in 21 level states, 166 doors; the whole data's slots and blocking-at-load counts are the table in 11.1.) `door_tries` (`tools/check_door_tries.py`) walks a hack door of each text, a card lock of each kind and a key card reader through their prompt, E, the message (1.5 s) and the rattle. The Safe House shutters' hack locks have no text at all: they are enabled but show nothing [retail check: whether E on one does anything].

### 11.2 Kinds

| Kind | Count | How it opens | Needs |
|---|---|---|---|
| Ordinary swinging door | 74 | E, section 6 | interaction callback |
| Barricade-able (type-4 slots, not nailed) | most wooden doors | E; Q on a slot nails a plank (both slots), Q on a nailed one removes them | the hammer and planks (inventory), the lock's interaction; removal through the mashing application |
| Locked (padlock, bars, commode, card, code, hack) | 95 blocking at load | the lock's own interaction, then E (a bar: E from its side, the mashing; mirrored, 11.1) | inventory, DRC apps, animations, cameras |
| Streaming door (`m_DynLoadingObject`) | 52 | E; waits in WaitLoading for the next level state, closes behind (event 2 guard `0x10154910`) | `rabbids::DynLoading`, world streaming |
| Airlock exit / teleport (`GPE_DoorSAS_Loading*`, `GPE_DoorTeleport_*`, 20°, "EXIT" / "ENTER") | 35 | E opens 20°; `SynchroLoading` and `Sequencer_LD` (`GPE_DoorSAS_SEQfade`) fade and change the level state | scripts, sequencers, level-state loading |
| Sliding (bunker `GPE_Door_MetalBunker02/04` 1.05 m along −X, lifts 1 m, the Safe House shutters `PFB_GPE_MetalShutterDoor` 1 m up) | 12 | as above with a translation; the shutters and lifts have no prompt (texts −1) and open by script or hack | scripts, DRC |
| Special (`m_SpecialDoor1/2`, 3) | 3 | gated by an engine state | `ai::EngineInterface` vt+`0x80` (PC always ready, section 11.7) |
| Fake (`GPE_Fake_Door*`) | 3 | never | – |
| Script-driven | any | `Exec_OpenDoor` / `CloseDoor` / `Lock` / `RealLock` / `UnlockAll` / `Break` | the trigger system |

The Safe House room state's 27 doors: 12 ordinary (11 in `SafeHouse_Common`, most with plank slots, and the bedroom door); six card locks (type 8: the two `GPE_Door_MetalGridCardLock`, `GPE_Door_WoodCardLocker($DAD)_1`, `GPE_Door_WoodCardLocker`; type 7: `GPE_Door_WoodCardLocker($DAD)` and `($DAD)_0`, which is also special); a commode (`GPE_Door_Wood02($150)_10`); a nailed barricade (`GPE_Door_WoodSafehouse($DAD)`: two plank slots, one on); four streaming doors to the subway's airlocks (`GPE_Door_MetalClassicBlue`, `AI_DL_SafehouseSUBtoSafehouseSAS1..3`); the airlock exit (`GPE_DoorSAS_Loading`); and the two shutters between the room and the subway (type 10; only `PFB_GPE_MetalShutterDoor($ADD)` names the loading objects, `AI_DL_SafehouseSUBtoSafehouseRoom` and `AI_DL_SafehouseRoomtoSafehouseSUB`; `($ADD)_0` names none).

The bars, attachments and planks a lock shows are separate objects (`GPE_Door_MetalBar01F.obj`…, placed with the door by its prefab), not rendered from load (control flags without `0x10`); the lock shows or hides them (`0x1016C0C0`'s placement by `m_IsOn`, `0x1016D5A0`) [V]. They don't move with the door, which can't move while they're on; an attachment (type 0) is switched off with the others when the door opens (`0x10155F40`), so it hides.

### 11.3 Streaming doors [V code, I purpose]

The guard `0x10153CD0` lets a door with `rabbids::DynLoading` objects (`AI_DL_SafehouseSUBtoSafehouseSAS1.obj`…, resolved by `0x10151430` into `D+0x670` / `+0x674`) open only when `0x10153700` says one of them is loaded and the loading manager isn't late-busy (`0x101B1FD0` on the Universe's `+0x58`). A refused open waits in WaitLoading: `0x10155500` sets the game flow's loading flag (`+0x19`, a HUD text) whatever the distance; the √10 m test is only for the special doors (`+0x1D`, `+0x1E`). The tick opens it when ready. Once open, `0x10154910` (`D+0x66C` and `0x10153780`) closes it again when none of its DynLoading objects is loaded or loading, that is when another state has taken over. The special doors 1 and 2 use `ai::EngineInterface` vt+`0x80`(`D+0x67C` + 1) in the same place. How the states load and which rooms they bring in: [../levels.md](../levels.md), Streaming: rooms behind doors, and [streaming](../gameplay/flow/streaming.md).

### 11.4 Saves

[V] Opened and Closed rewrite `m_InitialState` (1 / 2 by direction, 0) and call `0x101BFB20` (`rabbids_save::Door`, the save's "doors" list) only while `D+0x680` is set. Init (`0x101574C0`) clears that flag and forces the initial state closed for streaming, synchro-loading and special doors. **Lock changes still save:** update `0x10152090` compares the blocker mask (`0x10155610`, `D+0x684`) and calls `0x101BFB20` whenever it changes, independently of `D+0x680` and player distance. The writer `0x10156B20` has no such gate; init always reads through `0x101BDFA0` → `0x10156330` before applying the streaming-door closed state. Each lock keeps one bit, released (`0x1016DE20`: a plank slot when it's not enabled or not on), which the restore (`0x1016D600`) applies only when set: a slot the player nails isn't saved (known-bugs #148).

**Turned once** [V]: the reset reads the initial frame from the object as it stands, and the init turns it to an open sight from there (section 4), so the object must stand at its initial transform when they run. The world's reinit makes sure of it: `0x632250` puts every object it initialises back at its initial transform (`0x62F470`: `zd_OBJ_GetInitTransform`, `0x633B70`, the copy at `+0x90` kept with control flag `0x80`) before its modifiers' init (vt+`0x1C`). Without it, a door whose init had opened it (a level's door that starts open, or one the save opens after a load) was opened again from its open sight at the next reinit: the leaf turned 180°, into the wall beside its frame, and its navigation link went with it (the Safe House and the supermarket's navlink warnings, the platform zombie's path to the ladder). `tools/check_door_rebirth.py` opens the Safe House's platform door, takes the subway to M02, dies there and checks the leaf after the rebirth.

### 11.5 Zombies

A zombie whose path crosses the door's navigation link while the door is closed bashes it ([../gameplay/zombies.md](../gameplay/zombies.md) 6.2: the path follower's `0x100A9900`, `DOOR_LOOP_1` / `_2` / `_END`). Each frame it sets the door's stored position (`+0x64C`) to its own and lands its hits (`0x101524B0`, `Rabbids/Gameplay/Doors/DoorStates.cpp`) [V]:

- **A metal, fake or locked door** (type ≠ 0, or the locks' needed damage `0x10152ED0` < 0): the hits add up in `+0x640`; past 7 the zombies are held off (`+0x688`) for 10 s (the update's timer, `+0x68C`, which then clears both): the path follower fails there and won't claim the link meanwhile. Each hit (the zombie's hit window, its puppet's signal list 1001; latched in `+0x65C`) plays Boom (item 6).
- **A wooden door**: once a frame (flag `0x400`, which the late update sets), the damage `+0x644` grows by the zombie's rate × dt (1, or `m_Evolve_DoorBreakCoeff` for an evolved zombie); each hit plays Boom through the first part (`m_breaking1PartTime` with the locks' strength) and Crac past it; each lock takes its share (`0x1016D1D0`: a nailed barricade's boards break in three stages, 11.1).
- **The shake** (`0x101563C0`, the end of Closed's update): the curve and the dust template by the damage's part (`m_Shake_Slight` and the first dust through the first part, `m_Shake_Heavy` and the second through the second); a hit starts a shake (flag `0x800`, the timer `+0x60C`, Shake, item 5, tracked) that moves the door along its sight, away from the stored position, by the curve from its initial position until the curve's last x (1 cm for the slight, 5 cm for the heavy in the Safe House's wooden doors), with a copy of the dust at its first move (`0x10155E20`: at the door, its sight the initial X reversed, applied and rendered). A door's first shake since its reset also latches `+0x61C` (a float, 1.0; the reset `0x10157FCC` clears it) and calls `slib::ai` vt+`0x150(object, 0xFF)` (`0xC33640` -> `0x5CD200`): the sound system makes the door's keyed propagation probe at once and parks it on the 5 s grace list for the door's sounds to find warm (`System::keyedWarm`, [formats/sound.md](../formats/sound.md), the keyed probes; `tools/check_sound_door_probe.py`). Moving's enter puts a shaken door back.
- **Giving way**: past `m_breaking1PartTime` + the locks' strength + `m_breaking2PartTime`, a door of type ≠ 1 is destroyed (`m_SmashDestroy`: event 8 → Destroyed) or bursts open: the open without an opener (`0x10156000`) turns it away from the stored position (then cleared), the smash flags and the enemies' hits (`+0x65D`), Explo (item 4), the third dust's copy. The path follower sees it open and plays `DOOR_LOOP_END`. **The burst hits the players in front of it** [V DLL, run 2026-10-15]: while the smash motion opens a burst door (`0x10154A90`, flag `0x80` with `+0x65D`, which only the zombies' burst sets), each frame before the turn its zone's body zones are queried and every object whose first AI instance is a `rabbids::HumanPuppet` (`0x10049530`, hash `0xFF9082F9`: the player's first-person puppet) gets a default body part and `0x10010780` to its modifier of rank 0: paf `0x8020`, the door-to-puppet offset, damage `m_damageToPlayerOnZombiSmashing` (5), no impulse, the door as sender, the door's position, weapon type −1; `+0x65D` is cleared after a hit, so it lands once. The player takes `0x8020` as a knock-back (behaviour `0x57`, `0x100E16D0`) and loses the damage. `door_burst_player`: the player at (−12.6, −14.278), 0.8 m in front of the bathroom door, the roamer bursts it at frame 2430: the paf on 2431, health 100 → 95.

**Opening a door into enemies** [V DLL, run 2026-10-15]: Opening's enter (`0x10155140`), for a rotating door with a zone, queries the body zones (class `0x13`, ID 13) its zone holds (`ZDE_OverlapSnPBvBvGetAllObj`, at most 8) and hits each object whose first AI instance is a `rabbids::BaseEnemy_Puppet` (`0x101512F0`, hash `0xCC47DB34`) on the side the leaf swings into ((puppet − door) · −direction · sight > 0): a default body part (`0x1001D380(0)`) and `0x10010780` to the object's modifier of rank 0 with paf `0x8020`, the offset from the door as its direction, damage 0, impulse 40, the door as sender, the puppet's position 1.2 m up and weapon type 6. A zombie takes it as a push (`0x10096850`: generic `0x80025`, the stagger back), so a door opened on a zombie that's bashing it, or standing behind it, knocks it away; the player's puppet is found too and isn't an enemy. `door_push_zombie`: the subway's roamer bashing the bathroom door `GPE_Door_WoodSafehouse($DAD)_0` (`DOOR_LOOP_1` from frame 2250), the player at (−12.2, −14.278) opens it with E at frame 2301: the paf on 2302, generic `0x80025`, and the zombie staggers back from (−14.43, −14.98) to (−16.88, −16.65) by frame 2400 while the door opens. The navigation link (`0x1014BA20` / `0x1014BA40`, [../gameplay/zombies.md](../gameplay/zombies.md) 6.2): type 1 with flag 1 while open, `0x200` with flag 2 while closed, flag 4 while the zombies are held off, one-way while a commode holds the door (`0x1014C760`).

### 11.6 Lockpick and keypad applications (2026-10-20)

[V DLL + data + runs, except T277.] `AppDoorPicking` (registration `0x102088F0`, vtable `0x1033D570`, object `2CD00BF1`) and `APPDigicode` (`0x1022F0B0`, `0x10342358`, object `6E0004DC`) now register as DRC applications 17 and 29. The existing manager owns their activation, display, input focus and close. Both use `HUD_DRC_SP`'s shipped FIRe elements.

- **Door callbacks:** `0x1016D660` checks quest item 504 for type 3; it does not consume it. Without the tool the use finishes with “Need Lockpick” and door sound 10. With it, entry action `0x1000001` enables the third-person reach; the keypad uses `0x100003D`. `0x1016D960` supplies the result/closed pointers and the lock's template or code. `0x1016C0C0` switches to exit action `0x1000002` / `0x100003E` when the application finishes; `0x1016E110` changes the locks only after the callback ends. Cancel returns without unlocking.
- **Lockpick:** `0x10207870` reads `m_templates[m_templateID].m_sequences`. The shipped nine templates have one or three pins, their angle tolerance, maximum feedback speed, feedback type and strength. Unfixed goals use the DLL's generator, ranges 28°, 60°, 90° (`1035A15C`), and its 0.5-radian separation loop. The PC update `0x10208600` draws (`0x10209350`) before input (`0x10207F80`) and validation (`0x102091C0`). Hold the mouse button and move around `(0.5,0.355)`, or use the left stick. Mouse/stick blend rises at 4.5/s and falls at 2/s; a pin needs more than one second inside its tolerance. Leaving it drains accumulated time. Each completed pin advances; the last succeeds and closes. Q/Escape cancels. `0x10207B00` drives kit items 1/3/4/5, parameters `0x6E/0x6F` and rumble. The older reflected 3D picker/slider models are not the PC update's path.
- **The picked-tier dots** [V DLL + exe + movie + runs, 2026-11-13]: the DLL draws nothing for them. Its per-frame `0x10209350` sends `updateLockPickEvent` with, for each pin, the goal as `"%.2f"` of `90 - centre × 180/π` (the ring's frame, clamped by the movie to 62..114, 33..147, 1..180), "active" (`"1"` for the current pin) and "complete" (`"1.0"` for the pins before it). HUD_DRC_APPLICATION's `hud.applications.lockpick.LockRing.update` goes to that frame (`gotoAndStop`), shows the ring graphic's second frame when active and sets `mc_complete._alpha` to 100 × complete. Each `mc_lock_ring_N` clip has 180 frames that move `mc_complete`, the green dot, along the ring's arc, a degree a frame (it lies within 9° of the pick's own ray from the pivot `(430,137)`, 125-290 px out, rings 3 to 1), so a done tier's dot sits at its goal's direction, within the pin's tolerance of where the pick was. Only tiers one and two of a three-pin lock ever show one (the last pick closes the application). **The exe's FIRe loses the dot after the first lock** (known-bugs.md #249): the property setter `0xAFDAE0` case 6 (`_alpha`) sets the node's `+0xDC` bit 0 like `_x`, and a PlaceObject move (`0xADE520`) of a node with that bit is dropped whole, so every later `gotoAndStop` (forward through `0xAE5DE0`, back through the rebuild `0xAE5E30` / `0xADDD80`, which keeps a kept sprite's matrix unless it is unscripted) leaves the dot where the first goto of the movie's life put it. The first lock of a session shows right dots; the next openings (another door, or the same after a cancel: new goals) keep the first one's. Ours reproduced it exactly (a replay of a real run's events through `zd_fire`: the second opening's tier-one dot 29 px from a fresh movie's). The maintainer's report is this: dots about four times in five in the wrong place. **Deviation 13** [I]: a script-set `_alpha` keeps the colour transform from later timeline changes and nothing else (`ZD_FIRE_ALPHA_LOCKS_PLACEMENT=1` is the exe's rule). Check: `lockpick`.
- **The stick** [V DLL `0x10207F80` + exe `0xBB4260` / `0xBB3830` / `0xBB7940` / `0xB82590`, runs; the maintainer's retail report 2026-11-14]: with the mouse not held (the controller's `+0x33AA` bit 0, the touch-held flag 0x10000) the pad's left stick is read through the exe's io interface (vt+`0x30`, `0xBB4260`) and turned into the vector `(x·l, 1 + (−y − 1)·l)`, l the stick's length; the pick's angle is that vector's angle from (0, 1) about −z (positive to the left; 0 straight down; up reads ±180° and clamps to the side the x sign picks), the pin counts "moving" past l > 0.25. **The stick the DLL gets has no per-axis dead zone**: the XInput pad's constructor (`0x567110`) sets 7849/32768 (left) and 8689/32768 (right), but the pad wrapper made when the device registers (`0xB82590`, the listener `0x552F00` calls; `0x5528F0` also calls it for a device already there) sets both sticks' dead zone to (0, 0) through the pad's vt+`0x74` (`0x568330`) and their saturation to (1, 1) through vt+`0x84` (`0x568370`), so an axis is sThumb / 32768 (`0x56E360` → `0x56F610`). The device layer (`0xBB7940`, its radial dead zone `0xDF731C` never set) only scales a vector longer than one to one, and then `0xBB4260` passes it through `0xBB3830` with the io interface's threshold t (`+4`: 0.1 from `0xBA0790` until the universe's reset sets it to `m_ControlTweaks_DeadZonesPercentage`, 0.015 in the data): a shorter vector reads 0, otherwise it is scaled by (length − t) / ((1 − t) · length), so its length starts from 0 at the threshold. That small radial rescaled threshold is the only dead zone, and the pick follows the stick from 1.5% out. The pick is a lever, not the stick's direction: to the left 0.1 gives 0.47°, 0.25 gives 4.3°, 0.4 gives 14.1°, 0.5 gives 25.5°, 0.75 gives 65.5° and a full stick 90°; nothing is remembered, and a stick at rest, or inside the threshold, is angle 0 (the default) at once with the mouse blend (`+0x1E8`, falling at 2/s) gone. The pointer branch is the one that eases (the blend rises at 4.5/s, falls at 2/s). **What was wrong before 2026-11-14** (the maintainer's retail report: the pick followed small deflections in retail and snapped to the centre in the port): the port took the constructor's per-axis dead zone, 0.2395, as final, so the first 24% of the stick on each axis read 0 (the pick jumped from 0 to 4° at its edge and nothing smaller could be made, and letting the stick ease back dropped it to 0 well before the centre), and it left out `0xBB3830`'s threshold and rescale. The DLL's formula was right and is unchanged; the earlier trace had stopped at the device's constructor. The same correction moves every stick the DLL reads (movement, look, the menus, the mounted gun, the aim scan; the look's calibration curves and the DLL's own tolerances are as before). Check: `lockpick` (twenty-three deflections against the formula, among them a sweep at 1, 3, 5, 10, 15, 20, 25, 30, 40, 60 and 100% and the release).
- **Keypad:** `0x1022D860` registers the twelve button rectangles using the clip offset `(213,120)` and 1280×720 conversion. `0x1022E2D0` handles mouse clicks, the menu stick's 3×4 selection grid and repeat, E/A selection, R validation and Q/Escape cancellation. `0x1022DFA0` uses menu-bank file 5 entries `EA/E9/DF` for its help text, separately from glyphs `5/1/4/30`. `0x1022E0C0` compares the four digits: wrong clears them and plays refusal; correct sets success, flips the LEDs and starts the exit. `0x1022D240` clears an entered number, or finishes when already empty. The object's kit supplies key/accept/refuse sounds.
- **Code assignment and saves:** `0x101BDFA0` first restores a door record (`0x10156330`). Unless that record has a nonnegative code it calls the exe's `MTH_IntRand(0,10000)` (`0x651780`) once, even for a door without a keypad. Any negative type-9 code receives that number; assignment immediately writes the door record (`0x10156B20`). Previously this generation branch was missing, leaving the Supermarket code at −1. The existing scanner reads the assigned code for its linked clue. Success uses the existing blocker bits and code save record. On the Supermarket's two-sided keypad, the open attempt precedes clearing the other keypad lock, so success offers OPEN rather than forcing the leaf open; this preserves `0x1016E110`'s ordering.

- **Script tests:** the application turns on with the DRC manager's event `0x20000`, seen as `0x80000` the next frame (`Test_EnterDoorPicking`, `0x10030A00`; a trigger's `m_door` is not read) and off with `0x40000` / `0x100000`. The M15 bunker vault door (`…MetalBunkerVault001`, camera `LD_CAM_Lockpick_Vent`) is a type-3 lock whose pick spawns the vent crawler (`SEQSAV_M15` sequence 5, objective 15.6). `Test_LockPickUnlockLevel` (`0x100315C0`) compares the application's `+0x234` / `+0x298`, which nothing sets: false for every call of the data ([flow/scripts.md](../gameplay/flow/scripts.md) 3, known-bugs #220). Check: `vault_vent_crawler`.

Checks: `lockpick` / `tools/check_lockpick.py` (the dots and the stick above); `door_minigames` / `tools/check_door_minigames.py` uses real Front Gates one- and three-pin locks, missing tool, cancellation, mouse holds, the Supermarket keypad's wrong/correct code, and a death save followed by a fresh-process continue. It reads the generated answers only to choose input; it never changes a pin or code. `--drc` reports pin, goal, the pick's angle, the pin's tolerance and the mouse blend (radians), and digit count/result; `--doors` reports assigned codes. `door_lockpick_view` and `door_keypad_view` render the actual UI. All saves/configuration are scratch.

[V exe + DLL] Initialization is zero: the AI modifier's instance allocator `0x704520` reads the registered class size, allocates it, calls `memset(instance, 0, size)`, and only then invokes the constructor. Both universe creation (`0x61E650`) and ordinary modifier creation (`0x7055B0` / `0x7062E0`) use it. `AppDoorPicking`'s constructor `0x10206F70` and PC update leave `+0x224` unchanged, so its feedback speed starts at zero; the initial mouse/stick interpolation words `+0x1E8/+0x1EC/+0x1F0` also start at zero. T277 now records only the invalid-template guard.

### 11.7 Subway keycard special-door gate (2026-10-20)

[V DLL/data] `M03M04_SafeHouseRoomToSUB` contains `GPE_Door_WoodCardLocker($DAD)_0`
(reflection `DAD01E66`) at (−10.252, 35.326, 50.348). Its type-7 lock requires badge
524 and sets `m_SpecialDoor1`. The accepted-card path (`0x1016D960`, `0x1016E110`)
correctly consumed the badge and switched the lock off; the subsequent opening guard
(`0x10153CD0`, also `0x10152680` for hacking) was refused by our unimplemented special gate.

[V exe] The engine interface's vtable is `0xC8FBA0`: slot +0x7C is `0x6DB3B0`, and
slot +0x80 at `0xC8FC20` points to `0xB84780`. That function always returns AL=1,
ignoring the door index. `ai::EngineInterface::specialDoorReady` now mirrors this PC
body, and both guards call it. This is not a bypass of the card, ordinary lock or streaming
checks. The special-door waiting text remains unreachable through this PC readiness gate.

[V run] `tools/check_subway_keycard.py` (`subway_keycard`) checks refusal without the
badge, acceptance with badge 524, the 90-degree open state and walking through the
collision at y=35.326. The original build accepted the badge but stayed in closed state 6;
the fixed build reaches open state 12 at frame 118 and the player reaches y=36.882.
Scratch save/config folders are used throughout.

### 11.8 The Nursery's hack door and the Revisit worlds (2026-11-14, a reported softlock)

[V data, DLL, run] `GPE_Door_PrepperDoor.obj` (`AFD0B96C`, `BrkLnNur_Topo_LD`, hinge (-159.768, 225.822, -4.349), the
leaf swinging toward -y; the corridor from the SAS1 airlock reaches it from +y) is the Nursery's only type-10 lock. Its
`ScannerPickable` (rank 3 of the door's AIs) is switched on in M12 by `SEQ_DIAL_Endure` sequence 8 once item 505 (the
medicine) is held, and before that `AI_Scan_PrepperAngry` ("It's jammed. Not my problem.") takes the scan; the hack is
the escape (objective 4): scanned, the lock arms (5 s, the Prepper's line, the horde's warning, `m_PrepperHack_trigTest` a
`Test_Timer` of 90 s), then opens by itself. The horde, the dialogues and the `GPE_DoorTeleport` bits are `M12_LD`'s
(`SEQ_DIAL_Endure`); the `REVISIT_NIGHT_Nursery…` states have `BrkLnNur_Revisit_LD` instead (`SEQ_Revisite_OuverturePorte`
activates another door's AI, `SEQ_Revisite_DestroyFloor` the falling floor) and no script that locks, unlocks or
re-arms this door: none of the data's `Exec_Lock` / `Exec_RealLock` / `Exec_UnlockAll` calls names it (the data holds 11
`Exec_Lock` and 20 `Exec_RealLock` calls, on the card-lock, bunker, swamp-fence and lift doors).

**What persists.** The door's record in map 3 (the Nursery; every Nursery state shares it through `GF+0xA8`, set by the
airlock's `m_TargetMapId` at the level change and by the state's `MapOverwriter`): the lock's release bit
(`0x1016DE20`: an enabled typed lock that's off, or any disabled one) and `m_InitialState`. The bit is written **when the hack is
armed** (`0x1016D120` clears the lock's enable and on bytes, calls `0x101BFB20`, sets them back: the door is saved
unlocked from the scan on, whatever happens to the player during the 95 s) and again when the hack ends (`0x10155610`'s
blocker mask changes on the door's update). The restore (`0x101BDFA0` -> `0x10156330` -> `0x1016D600`) disables a
released lock and switches it off. The opened/closed state is saved only while `D+0x680` is set; this door isn't a
streaming, synchro-loading or special door, so it is (the hack's end writes state 2, a later closing state 0), and a door
restored open is placed open at the init.

**Run** (`tools/check_door_revisit.py`, `door_revisit`; `ZD_DOOR_SAVE_TRACE=1` prints each record's reads and writes
with the map): scan and hack in `M12_NurserySAS1toNursery` (the writes: map 3, released `0x1`, at the arming and at the
end), mission 13, the Gas Station airlock (`level change: ADD19EB4, map 3, mode 5` into `REVISIT_NIGHT_NurserySAS1`), the
`DynLoading` into `…toNursery`: the door reads its record and comes up with the lock off, and E opens it. The same
through a bed's save (map 3's door record `unlockedBlockers` 1, the scan's `scannerPickables` state 2) and a fresh
process. Also unlocked, with every other route tried: the macro map's shortcut arrival (`…SASS`), a death during the
hack and the rebirth (the arming's record keeps it unlocked), a hack interrupted by an area change, the window's
asynchronous loads, and the user's own save of 2026-11-13 22:18 (map 3: `AFD0B96C` state 0, released 1, scan analysed;
a copy was read, nothing written). **A locked Nursery door in the Revisit could not be produced** by any of them, so no
code changed: if it shows up in play, `ZD_DOOR_SAVE_TRACE=1` on the window's launch names the map each door record is
read from and written to (a read "no record" for `AFD0B96C` in a map other than 3, or a write into another map, is the
cause); the red lamp: `VFX_DoorPrepper_LightRed01`'s sequences 1 (scanned and closed: red
flashing) and 2 (unlocked: green) both test true on an unlocked closed door whose scan was restored [I: here only 2
completed in every run, the lamp dark or dim red; the exe's order of the scan's restore and the sequencer's first frame isn't traced]. Retail check: in the real game, after the M12 escape and Save the Girl, does the
Nursery's hack door answer E ("OPEN", opens) or refuse ("Locked Door") from the SAS1 side?

**Second look (2026-11-14, the same report from the live window: the Nursery's hack door and the Gas Station's gate locked again).**

*The Section_LD lead is closed* [V data]. The 62 `rabbids::Section_LD` objects each have **one** path (`m_ListOfLD_Path` of one; the Revisit's id list is `[-1]` and the AI director's dataset id is -1 in every Revisit state, so one candidate and the seeded draw is always 0; the story worlds' lists are empty or `Choice` is 2 and choose none), and that path's `m_Objects` (zero or one) and random lists name 491 objects, **all spawners** (`SPW_*`, `LD_SPW_*`, `AI_ZombSpw_*`, `Spawn*`): no door, no lock, no scanner pickable (`tools/check_section_ld.py` asserts it from the data: none of the named objects has a `rabbids::Door`, `DoorBlocker` or `ScannerPickable` instance). Only the Circus's first section has a trigger list (`Exec_GaoControlFlagSet`). So a draw can only change which spawners a Revisit state switches on; run with `--local-second` 0, 7, 13, 21, 29, 37, 44, 53 on a copy of the user's save in `REVISIT_NIGHT_NurserySAS1toNursery` and `REVISIT_NIGHT_GasStationtoGasStationSAS1`, 4 to 6 and 9 to 15 objects switched on, the doors' listings and records identical and no door record written. The order against the door's restore doesn't matter either: the door's init is `0x101574C0` (the locks' init, then `0x101BDFA0` -> `0x10156330` -> `0x1016D600`, then `D+0x684`, all in the object's init), a section starts at its object's first apply.

*The gate* [V data]: `GPE_Door_MetalFence02.obj` (`AFD0DF97`, `BrkLnGS_Topo_LD`, at (-78.098, 103.794, 0.151); the maintainer stood 2.8 m west of it) has one type-7 lock ("OPEN", "Locked Door"). No `.ai`, `.reflx`, `.eve`, `.tre`, `.obj` or `.wor` of the data references it (the same scan for the Nursery's door finds only M12's `SEQ_*Endure` tests and the lamp's `Test_ObjectIsScannerAnalyzed`), so no script, flag or sequence locks or unlocks it: it is a key-card door (a code card or the hacking device of pad level 5, the M11 pickup `PFB_Pick_Quest_DRC_UpgradeHackDoor`, which turns its fail text into rank `0x4C`, "scan to hack") and the scan's `locksOff` (`0x101DB2D0` -> `0x10155F40`) is what opens it, for good through its record.

*What the user's own save says* [V file, read from a copy]. The file of 2026-11-14 02:04 against the copy the first investigation read (the file of 2026-11-13 22:18): the Nursery door's record, `AFD0B96C`, is **state 0, released 0** (was released 1) with its scan still analysed (state 2), which is exactly "locked, E says OPEN, and the scanner can't take it again" (an analysed pickable isn't offered and the hack's result runs only at the scan's end; `0x101E1350` and ours agree). Many other records went back to their first values in the same stretch: the padlock doors `AFD0A22A` (MetalRiot), `AFD099D1`, `AFD099B0` (released 3 -> 0, the opened ones closed), bits lost on `ADD1B348`, `AFD08F18`, `E42003C7`, `E4201CA1`, and the two digicode doors' **codes drawn again** (`AFD0A953` 4784 -> 2896, `AFD0A926` 9667 -> 6664). A code is drawn only when the door's init finds no record with a code (`0x101BDFA0`), and then the record is written at once with the locks as they come up: so during that session those doors' inits **read no record although the file had one**, in the right map (the new records are in maps 3, 4 and 10, not elsewhere), and later writes (a lock mask change, an open or close) put the default state over the saved one. The gate's record in this file is state 2, released 1, scan analysed: loaded by `--continue 0`, the gate comes up open and unlocked, as the Nursery door comes up locked, so the gate seen locked is not this file's, which is again a door that read no record.

*What could not be found* [V run]. With the 22:18 copy and with the 02:04 file, in headless runs (every state of the Gas Station and the Nursery Revisit, the airlocks, the macro-map style area changes, a death with its rebirth, a bed save and a fresh process, the door hacking device on the Gas Station's card doors, the first investigation's walk), every door read its record in the right map (the Revisit states' MapOverwriters give 4 and 3, the airlocks' level changes too), nothing wrote a default record, and the files written came out identical to the one read. The code is the DLL's: `0x10152090`'s write on a lock mask change, the closed and opened enters, `0x1016D120`, the read and the code draw all match the decompilation. So the miss is not in the door code's order and not in Section_LD; no headless route produced it, and the window's own path (the menu's Continue, the asynchronous loads, the save workers) was not run here (the third look below ran it: the asynchronous loads are where it comes from). **What would settle it**: the window's launch with `ZD_DOOR_SAVE_TRACE=1 ... 2> doors.txt` from the Continue to the doors (the stderr is big only at the loads), then the lines `door save read ... no record` of the doors the player knows he unlocked: a miss now says `(the game flow's map is 0: the resume map's)` when the map is the fallback, and `; a record in map N` when the key has one in another map; and the file of the session's end next to its start.

*One difference found and fixed*: the exe's `locksOff` (`0x10155F40`, which the door hacking device's scan, `Exec_UnlockAll`'s `0x10153CA0` and a key-card or digicode use end through) ends with the door's record write (`0x10155FC8` -> `0x101BFB20`); ours left the write to the update's mask comparison, which it makes anyway, so the saved record was the same except for a door whose update doesn't come before its state is left. It writes at once now (the trace shows two writes for a scanned card door, the second the update's: `door_revisit`, part 3).

**Third look (2026-11-14, the same report, the window's own path run: found and fixed).**

*The cause* [V run, V code]. The window commits a level state on its worker's schedule: the new objects are reset in one walk (`wor::Objects::levelInitStep`, `0x601CF0` -> `0x632250`, the model's vt+`0x10`) and their init (the model's vt+`0x14`: for a door `0x101574C0`, whose `0x101BDFA0` reads the record and restores the locks, `0x1016D600`) comes at the end of the commit (`levelInitFinish`, `0x6A2FC0` -> `0x6E9680`), in 5 ms slices with the frames' object passes between them (the exe's commit slices too, `0x60D9F0`: per object `0x6E9680`, then `0x63DB30(0x101)`; whether its pass, `0x602FE0`, keeps an object whose init hasn't come isn't traced). The host's pass kept an object out only until its reset (`initPending`), so a door reset and not yet initialised was applied: its first update (`0x10152090`) found its locks' mask different from the empty `D+0x684` and **wrote the door's record** (`0x101BFB20`) with the locks as the reset left them (released 0, every padlock, hack and card lock back on, no code), over the saved one; its init then read that record (the trace shows the write *before* the read, and the read returning `state 0 released 0 code -1`), found no code, and drew another (`door save write AFD0A953 map 3 ... code 301`). The headless mode commits in one step, with no pass between the reset and the init, which is why no headless route showed it (and why the earlier runs' every door read its record in the right map). The streaming loads (`REVISIT_NIGHT_NurserySAS1toNursery`, `...GasStationSAS1toGasStation`, which the player's walk makes while playing, the world not paused) and the airlocks' loads are both committed this way in the window; how many frames fall between a door's reset and the commit's end depends on the machine, not on the data (a state of a thousand objects takes several 5 ms slices on any of them).

*The evidence*. `ZOMBI --front-end-play ... --front-end-play-async` (the window's frames and loads) with the maintainer's backup of 2026-11-13 22:18 (`nov13saveafterchurch`, which the user's save folder holds again) continued, the Revisit Nursery and Gas Station entered by the airlocks' level change (`--front-end-play-area-change`): 18 door writes before their reads, 12 of them reverting a record the file held, the maintainer's damaged file again (the file of 2026-11-14 02:04, diffed against the backup with `tools/save_diff.py`): `AFD0B96C` released 1 -> 0; the digicodes `AFD0A953` (map 3) and `AFD0A926` (map 4) drawn again; the padlock doors `AFD099D1`, `AFD099B0`, `AFD0A22A` released 3 -> 0 and the opened ones closed again; the card gate `AFD0DF97` locked; `ADD1B348` 0x3f -> 0x3b and `AFD08F18` 0x3f -> 0x3e (a lock bit lost: the same write); map 10's `E42003C7` and `E4201CA1` are of the same kind (that state wasn't run here). The doors that reverted are the ones of the states the maintainer entered, and the next save (a bed, an autosave) wrote what the memory held. It also explains the gate: seen locked at the arrival (no record read, then the default written), unlocked again by the scan, whose record was saved. The records of doors the maintainer hadn't touched were the same before and after. Other records the objects write in their first update (a sequencer, a spawner, a pickup, a scanner pickable, a horde) went through the same window; the user's file shows no revert of those, but they were exposed to it.

*The fix*. An object the level's load resets isn't applied until the load's init ends (`initFinishPending`, `wor::Objects::initialise` -> `levelInitFinish`; the object pass and `objectActive` skip it), so no model updates, starts or saves before its init. The synchronous loads (the headless mode, `--front-end-play`) set and clear the flag in one call and are unchanged (`door_revisit`, `flow_session`, `streaming_safehouse_m02`, `wake_resume`, `play_start_commit`, `save_records`, `video_loading_async` identical). The same route after the fix: no write before a read, one write (a record of the Safe House, identical to the saved one), the file's records unchanged. `tools/check_door_async_load.py` (`door_async_load`) makes a save with the game's own tools (the hack door scanned and hacked, a bed's save in the Safe House: map 3's `AFD0B96C` released 1 and the digicode `AFD0A953` with its drawn code), continues it with the window's asynchronous loads, walks into the Revisit Nursery and its interior, back to the Safe House and sleeps, and asserts that no door saved its record before its init read it, that none read a miss where the save had a record and that the bed's file holds the records it was made with; it failed on the build before the fix (six doors saved before reading) and passes after.

*Other findings*. The resume map fallback of `SaveManager::currentMap()` (the game flow's map is 0: the resume map's) isn't the exe's: `0x101BCC80` returns no world while `GF+0xA8` is 0; the menu's Continue sets `GF+0xA8` from the save's resume state (`0x101AC6E0`, `0x101A0C70`), so the window doesn't need it and the fallback only serves the tools' direct starts. The save writers (`0x101BF100`: the profile serialised when the machine's state `0xD` is entered, the files written by the worker in order) and `profileRead` / `treeRead` are not involved: the file the maintainer's session wrote held what the memory held. `tools/save_diff.py BEFORE AFTER` prints the world records that differ between two saves (per map and collection, the doors in full); `--front-end-play-area-change FRAME,STATE,MAP` and `--front-end-play-bed FRAME,OBJECT` drive an area change and a bed's use in the window's frames. The maintainer's damaged file can't be repaired from the file alone; the backup holds the doors as the maintainer left them, and play after the fix keeps what it saves.


*The Church report of the same day (the audience still making noise, the Prepper talking by the ladder) was not this race* [V run]: the user's file (`nov13saveafterchurch`, the save folder's file byte for byte) was not damaged, and the asynchronous window route with the guard removed wrote no record over a church one; the cause was a sequencer record the port wrote in the wrong form (a sequencer saved by its sequences, `saves.md`, Sequencer records), which reproduces in a synchronous headless run.

## 12. Implementation and checks

The gamecode lives in `engine/src/Rabbids/Gameplay/Doors/Door*.{h,cpp}`:
`Door.cpp` owns the lifecycle, locks and movement and the script bindings;
`DoorStates.cpp` the state machine and the bash response; `DoorBlocker.cpp` the
blocker interactions and saves.
Commodes and hammer actions use the player's interaction behaviours and DRC
applications. World placement, COB/MOTION and sound-field bindings are described
in sections 8–10 and [world](../formats/world.md).

Targeted checks include `door_async_load` (the window's sliced loads keep the save's door records, 11.8), `player_door*`, `player_commode*`,
`player_barricade*`, `door_push_zombie`, `door_burst_player`,
`zombie_door_bash`, `subway_door_bash`, `safehouse_shutter_slide`,
`streaming_safehouse_m02`, `streaming_palace_kitchen`, `door_minigames`,
`subway_keycard`, `bunker_progression` and `door_bullets`.
`tools/check_door_attachments.py` and `tools/check_door_rebirth.py` check the
hierarchy and restored transforms. These checks exercise their named routes;
they do not prove every door configuration.

### Hammer pointer handback (2026-10-17)

[V] `APPMashing` closes through `0x1022F3A0` → `0x102ACD50`; modes 4/5 write the blocker result and finish. Its application deactivation uses `0x101CF350`, which toggles the keyboard's mouse hold through `0x10001BA0` / `0x100044E0` and restores action set 0. Independently, every player-controller update (`0x100F4380`) calls `0x10004500`: when the hold byte at keyboard +0x428 is set and the window is active, `SetCursorPos` puts the absolute pointer at the window rectangle's centre. These gamecode paths were already present.

The SDL host used relative mode without updating its absolute pointer. SDL explicitly allows that coordinate to move while captured and restores it when releasing capture. The host now warps the absolute pointer to the client-window centre each captured frame and before releasing capture. SDL's relative-mode warp updates the absolute coordinate without generating look motion. This applies to all consumers of the traced hold, including the hammer, rather than inserting a special interaction reset. The existing Win32-to-host bridge remains T155.

`player_barricade_remove_display` exercises the hold, application, camera and display transitions.

### Bunker Palace lift: collision and sound audit (2026-10-20)

[V EXE/data] `SEQ_TimerForLoading` (`ADD288E5`, `Buckingham_CommonBunker`)
owns the lift's temporary barrier, COB `ADD288F1`. Its authored modifier
flags are `4`: rendered, **not applied**. COB initialization `0x6B9D60` calls
`0x63EBC0`, which derives runtime apply/render bits 2/8 from authored bits
1/4. The host had retained the loader's unconditional runtime bits instead,
so this barrier blocked the open lift. Both scene collision instances and
live COB initialization now perform that derivation. The existing loading
sequence enables the barrier only when the lift switch starts loading.

[V data/run] The outer/inner approach sequences unlock the left leaf and
open both leaves after mission 6 objective 1. The right leaf's own sequence
also follows the left leaf's opening/closed state. `bunker_progression`
walks into the car, back out, then in again and checks both leaves' states.
Previously the first walk stopped at x=8.460; it now crosses x=10 on each
entry. The intermittent one-leaf symptom was not reproduced in this run.

**Needs retail — opening sound.** The left leaf's kit `ADD1BC01` names
`GPE_ElevatorA_Doors.snk` (`91D00860`), whose four entries are all null; the
right leaf has no kit. The ordinary door opening sound request
(`0x10155140`, item 2) consequently resolves no set (`0x1003A4C0`). The
approach/open/close sequences contain no separate sound request. No sound
has been substituted. Compare the first Bunker lift opening in retail; if
it sounds, identify whether that comes from another environmental source.


### M11 entrance bullet blocker (2026-11-05)

The opening door at `−160.690,75.015,−1.849` in
`M11_GasStationSAS2toGasStation` was moving correctly. The first firearm
query hit `AFD08644 PFB_GPE_Shelves($AFD)_0`, an initially disabled shelf
in the doorway, 1.47 m from the probe. Its COB and visual were off; its
MOTION wrappers incorrectly started applied. EXE `0x741160` binds a body
wrapper and calls `0x7403F0` with the modifier's apply bit and the owner's
vt+0x68 (`0x710B60`, runtime control 0x400). Body creation now copies that
state before applying its properties. Object-less static placements
also carry their initial composed apply state through the host's T22
load path. The later `0x7503F0` change gate and wake policy are unchanged.

`door_bullets` opens the real door, probes before/after and fires the
pistol: the closed door is the first hit; after opening, the first hit is
over 6 m away in the room. There is no shelf hit.

## 13. Open questions

Remaining engine/gamecode differences are T26–T29 and T84. Retail comparison
is still needed for sound-field binding order (known bug #37) and a case where
a lone player is still stuck when a door stops: none was found in the tested
Safe House configurations.

### Retail checks for a door that cannot be opened (2026-11-10)

The code and the data are traced (11.1a); these only the real game can settle:

1. **A hack door.** In M02's supermarket (the Prepper's door, between `SAS1` and `EXT`), before scanning it: the prompt should read "OPEN"; E should show "Scan for remote hack." for about 1.5 s with the door-handle rattle and leave the door shut. The nursery's hack door should say "Locked Door" instead.
2. **A card lock.** The Safe House's card-lock doors (the grid doors and the two plain wooden ones; the restroom's two) should offer "USE KEYCARD" and, on E, show "Keycard Required" with the rattle.
3. **The Safe House shutters** (type 10, no text): whether E on one does anything visible. Ours shows nothing.

### Retail checks for the lockpick (2026-11-13)

Both come from the maintainer's play of the port; the code and the data are traced (11.6), the retail game's own look is not:

1. **The dots.** Pick two doors one after the other in one session (the M04 Front Gates' fence is a three-pin lock; tiers one and two show a dot when picked): in retail the second door's dots are, per the exe's rule, where the first door's were; the port now puts them at the tier's goal (deviation 13). Say which the retail game does. If retail puts them right, the exe's `_alpha` rule above is not what its FIRe does and deviation 13 stays as the better reading; if retail shows them stale, deviation 13 is the maintainer's fix on top of it.
2. **The controller. Settled 2026-11-14 by the maintainer's retail play:** retail's pick follows small deflections and goes to the centre only when the stick is let go; the port's snap was its own (the per-axis dead zone the pad wrapper clears, 11.6 "The stick"), now fixed. Still worth a look in retail: hold the left stick left and ease it back toward the centre, slowly: the pick should follow as a lever (90° at full left, 65° at three quarters, 25° at half, 4° at a quarter, half a degree at a tenth), reaching 0 only at the threshold (1.5% of the stick).
