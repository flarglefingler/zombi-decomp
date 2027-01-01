# Loot: containers, bodies and the GamePad's loot screen

What the player searches: the lockers, cupboards, boxes, suitcases and medical boxes the levels place,
the Safe House's chest, and the zombies' bodies. Each is a `rabbids::AI_InteractiveObjectCallback`
(an AI instance on the object); its use opens it and hands it to the GamePad's inventory
application (`rabbids::AppInventory`, docs/gameplay/inventory.md 9), whose screen lists its items
for the player to take. Traced from `Rabbids.win32.f.dll`; the addresses are the DLL's. Code:
`engine/src/Rabbids/Gameplay/Loot/`, `Rabbids/Gameplay/Loot/LootSpawners.cpp`, `LootSpawners.h`, `Rabbids/Gameplay/Loot/LootSpawners.cpp`, `LootSpawners.h`, `Bunnies/BunnyActor/BunnyActorLoot.cpp`,
`UserInterface/GamePad/AppInventory/AppInventoryItems.cpp`, `UserInterface/GamePad/DrcManager/DRCManager.cpp`, `Gameplay/Loot/ItemsDropManager.cpp`,
`Gameplay/Loot/RessourcesManager.cpp`.

Status: the containers, their open and close, the bodies' loot and the handover to the inventory
(L1); the third-person use (L4: behaviour `0x34`'s camera and the walk-in's teleport, which keep the
use going while the screen is open); the loot screen's list, take, side switch and the chest's
put-in (L2); the save's records and the chest's dialogues (L3, 4.1); the zombies' random items (6.1);
the resources manager, its spawners and CCTV hubs (8).
The maintainer's case runs: the Safe House badge locker opens on E, the screen lists the badge (render
`loot_screen_badge`), E takes it, and the badge opens `GPE_Door_WoodCardLocker($DAD)` through the
key card lock (text `loot_badge_door`).

## 1. The class

`rabbids::AI_InteractiveObjectCallback`: hash `0x3788BB4A`, size `0x620`, registration
`0x10178970`, vtable `0x10333AF0`, base `rabbids::RessourceSpawner` (`0x6E9229B8`, size `0x58`,
registration `0x10239030`: `m_HUB` `+0x30`, an object reference, `m_WeaponAllowed` `+0x38`,
`m_Invisible` `+0x39`).

| Field | Offset | |
|---|---|---|
| `m_lootType` | `+0x58` | 1..13; 2 a zombie's body, 6 the Safe House's chest, 9 the previous survivor's body, 11 lockers and cupboards, 4 suitcases and red cases, 5 military boxes, 7 medical boxes, 8 trash containers |
| `m_lootPicto` | `+0x5C` | the screen's picture |
| `m_isRandomGenerated` | `+0x60` | the reset's draw |
| `m_enterCallback` | `+0x68` | a `rabbids::InteractiveCallback` (`0x270`): the open |
| `m_exitCallback` | `+0x2D8` | the close |
| `m_Text_Empty` | `+0x548` | "empty", a `StringStruct` |
| `m_Locks` | `+0x55C` | `rabbids::DoorBlocker`s (`0x448`): none in the data |
| `m_itemsToLoot` | `+0x56C` | `rabbids::ItemLootStruct` (`0xC`: `m_type`, `m_nbItem`, `m_randomPercent`) |
| `m_Save` | `+0x57C` | kept in the save's `lootInventories` |
| `m_animatedParts` | `+0x580` | `s_animatedPart` (`0x3C`: `m_obj`, `m_animationType`, `m_animationValue`, `m_animationDuration`, `m_animationProgress`, `m_initSight`, `m_initHorizon`, `m_initPosition`) |
| `m_DialogByMission` | `+0x590` | `DialogByMission` (`0x14`: `m_FromMission`, `m_FromObjective`, `m_TxdRank`) |
| `m_NoMoreDialogByMission` | `+0x5A0` | |
| (run time) | `+0x5A4` | the parts' motion: 0 still, 1 opening, 2 closing |
| | `+0x5A8` | open |
| | `+0x5AC` | the callbacks' bases follow the object |
| | `+0x5AD` | the empty text shown once |
| | `+0x5B0` | the dialogues' index |
| | `+0x5B4` | its sound helper; lists `+0x5F8` (untracked: the parts' sounds) and `+0x60C` (the search's) |

The data holds 162 instances (a survey of every `.reflx`): 70 of type 11, 36 of type 5, 24 of
type 4, 20 of type 8, 6 of type 7, one each of 1, 6, 10, 13, and the two bodies'
(`Zombie_Actor_Loot` on `Zombie_Actor.obj`, every zombie's, and `GruntV2_Actor_0`). 113 name a CCTV
hub (`m_HUB`). None has locks; one has dialogues (the chest). Their parts are of types 0, 2 and 4.
The script methods: `Exec_AddItem` (`0x10177800`: `{m_item, m_quantity}`, the add when the quantity
is positive) and `Exec_NoDialogByMission` (`0x10177850`).

The keycard in M02 is in the Safe House: `GPE_Loot2_CasierHaut_Base($DAD)` (in the prefab
`PFB_GPE_CasierHaut01($DAD)` of `SafeHouse_Common.wor`, type 11, `m_Save`) holds item 523, the badge
`GPE_Door_WoodCardLocker($DAD)` asks for (lock type 7). Its enter callback plays `0x1000025` with the
custom camera's action set 200 (BigBoxLoot) at `Loot_Position_Badge_Office.obj`, its exit
`0x1000026`; its drawer `GPE_Loot2_CasierHaut_Tiroir($DAD)` slides 0.1 m along its sight in 0.5 s.

## 2. Reset, init, update

- **Reset** (vt+`0x10`, `0x10178660`): the base's (`0x10238FB0`: the object's apply rank 0x10), its
  `+0x54` 1, `InteractiveApplyOff_CB` on the modifier's apply-off event `0x15FFFF` (both callbacks
  off, `0x101779B0`); both callbacks on the object, reset, with their delegates (2.1), disabled; the
  locks reset; the parts still and closed, `+0x5AC` set, the dialogues' index 0. With a hub
  (`0x10238F60`: `m_HUB`'s object has a `rabbids::HUB_CCTV`, hash `0xA121FC52`) the items are emptied
  for the resources manager (8: which never fills them, known bug #193); else with `m_isRandomGenerated` each item is drawn: one step of the
  gamecode's generator (`DAT_1035C010`), kept when `(s >> 8 ^ s) % 100 < m_randomPercent`; item
  `0x219` is always removed.
- **Init** (vt+`0x14`, `0x10178540`): the locks reset; with `m_Save`, the save's record of the
  object (`0x101BE180`: the items, `0x10178170`, and the dialogues' index), and an empty container
  of type 1, 3, 4, 5, 7, 8 or 13 then shown open (`0x10177E90`); the empty text's latch cleared.
- **Start** (vt+`0x18`, `0x101784E0`): the sound helper on the object, `+0x5F8` untracked.
- **Update** (vt+`0x48`, `0x10176DC0`): the exit callback enabled while still, open and with items
  (or the chest); the enter callback while still and closed, for a body or with a backpack
  (`0x102AC010`: the DRC manager's `+0x6D9`); both callbacks' updates; with `+0x5AC` their bases at
  the object (position, sight); the locks; the parts (5). vt+`0x50` (`0x10176D80`): the locks'
  late update.

Items: vt+`0x58` the entries (`0x10177910`), vt+`0x5C` their counts' sum, vt+`0x60` the screen's
entries (`0x101778F0`: the chest's at least 30), vt+`0x6C` the typed entries, vt+`0x68` the clear,
vt+`0x54` the add (`0x10177000`: to the type's entry, removed at 0, past the type's
`m_Pickable_CapacityCount` from the inventory (`0x1024A450`, 100 without) the rest a new entry; else
a new entry, 100%), `0x10178060` the remove (a bolt `0x68` also out of the body, `0x100985A0`),
`0x10177100` the chest's put-in (ammunition 100..110 tops up its stacks first; at most 30 typed).

### 2.1 The callbacks' delegates

| Delegate | Address | |
|---|---|---|
| test | `0x101774D0` | a body only: within 0.5 m of the player's height, unless either is in water deeper than 0.1 |
| last test | `0x101779D0` | a body only: nothing (query mask `0x800`) from 0.5 m above the body to the player |
| begin | `0x10177B70` | 3 |
| activation | `0x10177D70` | the open, 4 |
| end | `0x10178400` | the exit's activation unless closing |
| exit's activation | `0x10177610` | the close |

## 3. The begin check

A container that isn't a body begins. A body (`0x10049490`: its object's `rabbids::BunnyActor`):
with a backpack and the body or the player in water deeper than 0.1, the enter's action becomes
`0x1000027`, the exit's saved one `0x1000028`, the camera's action set `0x2C0`, no walk to the point.
John Doe (the fake player zombie, `+0xE79`) with items: everything handed over (`0x10097C80`), the
prompt off (`0x1015E130`), refused. A jammer (`+0x478`) needing her "booh" (`+0xCC4`) before her
death is finished (`+0xCC1`): searched (`+0xCC2`), refused. Then with items and a backpack it begins;
else the player's puppet plays item `0x37`, and the first time the empty text shows 1.5 s
(`0x1015DF70`); refused, the callback's `m_Angle` set to 0, its use ended, the object's scanner tag
marked (`0x101E0720`).

## 4. Open, looting, close

- **Open** (`0x10177D70`, when still): item 2 on `+0x5F8`; the search's sound (item `0x38` when the
  user is in water deeper than 0.1, else `0x34` on `+0x60C`, or a body's own, `0x1008D8E0` into its
  puppet's `+0xA70`); the parts opening; the DRC manager's `0x102AC8C0`: with the inventory present,
  `dps_application_backpack` and `dps_application_backpack_all_items` shown, the inventory looting
  the container (`0x101FA320`: the loot's side `+0x9C5`, its selection and columns, the container's
  reference `+0x9C8`, `+0x9C4`, the 32 loot entries emptied), the inventory asked and the open asked.
  Then a body's `0x10099060` and the next dialogue by mission (`0x10178420`), once.
- **The looting** (the inventory's update, `0x101FD4B0`): the container gone or the player grabbed or
  punched closes it (`0x102ACC70(0, 0)`). That close has no container, so it doesn't start the exit
  (`0x10177710`): the screen goes, the kneel stays until the attack itself ends the interaction. A
  grab's paired action (`0x3D`) displaces it; a punch's paf starts the player's third-person hit,
  behaviour 7 (`0x100E16D0` with a third-person puppet, [melee.md](melee.md) 7.2), whose channels meet
  the interaction's at the same priority, so the interaction is aborted and its callback's end runs
  the exit (`loot_body_punched`; with the first-person 8, which we started for every hit, the kneel
  stayed with no screen and nothing ended it). Else its entries are copied into `+0x490` with their
  maximum (a weapon's clip capacity, another's `m_Pickable_CapacityMax`).
- **The screen** (`0x101F4790`, the keys `0x101FA990`, `0x10200800`): the loot side first (`+0x9C5`
  set by the start); `setSlotPositionEvent` "1" on the loot side, "2" on the slots' side of a chest,
  "0" else. On the loot side the slots are hidden and the loot entries shown in their places (the
  bag items `Loot<n>`: an empty one at frame 2 with no content, a held one with its type; the
  selected one with the notice 8; the count for the counted types or a maximum of 2 or more); the
  stick moves the loot selection (`+0x868`, its timer `+0x86C`) onto held entries (any in a chest),
  E (`0x103`) takes the selected entry (refused with the notice 6 unless it fits, `0x101F8620`; added,
  `0x101F3720`; the container's entry out, what didn't fit put back; the notice `0x2A`; the entry
  cleared, the selection back by one), and T (`0x106`) switches the side (the notice 3). On the slots'
  side of a chest E puts the selected slot in (`0x10177100`; not the bat, the pistol or a torch).
  `0x10200800` while looting: the backpack element at frame 1 (loot side) or 2, the loot type at the
  container's `m_lootPicto`, the backpack type's frame, the tabs hidden, the alphas (0.8 for a full
  chest or a full inventory).
- **Close** by the exit's use or the enter's end (`0x10177610`): with items or the chest, item 1 on
  `+0x5F8` and the parts closing; the search's sound stopped; the DRC manager's `0x102ACC70(this, 1)`
  (the close asked). Then with `m_Save` the items written to the save (`0x101BFBD0`).
- **Close by the inventory** (the DRC manager's close, `0x102AA5F0` → `0x101FA320(0)` →
  `0x10177710`): the same close (an empty one only marks the scanner tag), then the exit callback's
  use by the game player (`0x10161CC0`), whose animation plays the close.

The use itself is behaviour `0x34` (docs/player.md, Interactions): its first update uses the template
(the open) and asks for the enter's generic action; it ends when that action has played, and its
end closes the container. The containers' callbacks have the third-person view
(`m_needToUseThirdPersonView`): the enter (`0x100F8520`) lowers the weapon and asks the camera's third
person by the template's camera fields (`m_CameraMode` −1: `m_CameraModeDefault`, 0 attached, 5 the
custom camera with `m_CameraActionDefault` and `m_CameraPivotDefault`; 4: `m_CameraPivot` followed,
the badge locker's `Loot_Position_Badge_Office`; 5 the custom camera with `m_CameraAction`), so the
views swap the actor's puppet to the third person's, which plays the generic action (the badge
locker's `0x1000025`: action 281, a loop until the close). The walk-in (`vt+0xA0`: 1.5 s) places the
actor at once with `m_Reach_Teleport`. A waypoint supplies its frame. Without one,
`0x101049C0` builds a frame at the callback point less its height, facing against its direction,
then calls the active puppet's vt+`0x138` with the resolved action:

- `HumanPuppetFPS` (`0x10076000`) uses action `0x151` for loot actions `0x151/0x152`
  and `0x123..0x125`; `HumanPuppetThird` (`0x1007EBA0`) uses `0x102` for
  `0x102/0x103` and `0x123..0x125`.
- Both sample bone `0x9BD6CFAB` at item 0, time 0 (`0x10273050`). The translation's
  length supplies the approach distance. The target faces horizontally from the puppet's
  current position toward the callback point, then moves back by that distance. Other
  actions move back one target-Y unit (`0xE8`: 0.3333); a zero horizontal direction keeps
  the original target-Y offset. `0x102FF6F0` builds the axes; `0x10300440` copies only
  their rotation.
- The teleport checks its path with a radius-0.3 sphere from the actor's position plus 1 m
  in Z, then checks the ground with a radius-0.2 sphere swept down 2 m from the adjusted
  target plus 1 m. Both use context/world 0, mask `0x1002`, one hit (`0x10064DA0`).
  The first hit limits travel; the ground hit places the feet at target Z + 1 minus
  (hit distance + 0.2).

The shipped `Zombie_Actor_Loot.reflx` (`0x44D052AF`) requests teleport, position and orientation
alignment, generic `0x1000008` and third-person camera action 700. The body callback itself
remains the DLL's object-position target (`0x10098800`, `0x1009A930`); a full ragdoll supplies
only the bone's height correction (`0x100986E0`), with the object following the hips
(`0x102806F0`). The missing puppet adjustment previously put the player directly at the
callback point facing the corpse's axis, rather than approaching from the player's side.
The exit (`0x100FA480`) asks the first person back and raises the weapon.

2026-10-18: the adjustment and teleport sweeps are mirrored. Build verification only at the
user's request; live corpse looting from opposite sides and ordinary container placement
remain to be checked. The walk without `m_Reach_Teleport` (the steering toward the point or the waypoint, the look's pitch, the orientation's slerp, the arrival tests; 2026-11-12, OT-0402) is `BehaviourInteraction::walkIn`; no shipped loot callback uses it (all 164 teleport: its users are the lockpick locks and the removal barricades, gpe/doors.md 7.2). The matrix kept at `0x1000008`'s start and the 6-frame re-placement counter (`0x100F6900`, `0x100E0770`, `PlayableActor::interactionFrameUpdate` (T328)), the aim's reset (`0x100F68A0`, `HumanPuppetFPS::pitchEase`) and `m_CameraViewControlledLimits` are mirrored too.

### 4.1 The save and the dialogues (L3)

- **The items** (`m_Save`): the close (`0x10177610`) writes the container's entries, every one's
  {type, count} (`0x10178310`), into the current map's world's `lootInventories` record of its object
  (`0x101BFBD0` → `0x101B74A0(+8)`: the world's list at `+0x8`, a record made on first use; the key is
  the object's vt+`0x60`). The serialised record is `rabbids_save::LootInventory` (`0xE1DB1987`,
  registration `0x101CA8B0`): `aiRef` `+0`, `inventory` `+4` (a `rabbids_save::InventoryContent`,
  `items` [{`type`, `count`}]). The init (`0x10178540` → `0x101BE180`) looks the object up in the
  current map's world only (`0x101BCC80`, none made) and, when found, replaces the entries
  (`0x10178170(record, 4, 0, 0)`: no player filter, weapons kept, 100% each, `m_isRandomGenerated`
  cleared); an empty container of the open-shown types is then shown open. Without a record the reset's
  draw stays. The close returns before the write while the DRC manager isn't ready (`+0x5C`).
- **The dialogues** (`m_DialogByMission`, `DialogByMission` `0xD34FF57B`, registration `0x10178E60`:
  `m_FromMission` `+0`, `m_FromObjective` `+8`, both `data::EnumRef`, `m_TxdRank` `+0x10`). At the
  open, unless `m_NoMoreDialogByMission` (`+0x5A0`, which the reset clears and the open then sets),
  `0x10178420`: while the index (`+0x5B0`) is below the entries, `0x101B1B70(list, the object's vt+0xC
  (unused), 0)` picks the last entry whose mission (`0x102E6B40`) is active (`+0x24`) or validated
  (`+0x25`) and whose objective is none or (`0x102E6DC0`) active (`+0x38`) or validated (`+0x39`); the
  first entry also counts when its mission is none. When one is picked at or past the index, the line of
  the **index's** entry (not the pick's) plays on the object (`0x10298830(object, 0, 0, m_TxdRank, −1,
  0)`), the index goes up by one and is written to the save, `m_Save` or not (`0x101BFAF0` →
  `0x101B73F0(+0xC8)`: `rabbids_save::DialogByMission` `0x5EE16FA9`, registration `0x101CA4E0`:
  `aiRef`, `index` a u32). The init restores the index (`0x10178150`). So the chest speaks its lines in
  order, one per open, as far as the missions have reached.
- **The data**: only the Safe House chest has dialogues (`GPE_SafeChest_BaseNew_0`, `m_Save`, 87
  entries: missions 1 to 16; entry 16 is mission 1's objective 1, the rest name no objective). It is in
  the kit world `_kit_interne.wor`'s prefab group `PFB_GPE_SafeChest_New.igr`, which our Safe House
  loads don't instantiate yet (T93 (4)).

Check: `tools/check_saves.py`'s last case takes the badge from the Safe House locker, sleeps, and
continues in a new process: the save holds the locker's empty `lootInventories` record (`0xDAD02071`)
and the locker stays empty.

## 5. The animated parts

`0x10177E90` (the open's start): opening, each part's progress 0 and its object's sight, X axis and
position kept. Each update (`0x10176DC0`): ratio = progress / duration; below 1 the part is placed
at the ratio (`0x10177250`; closing at 1 − ratio), at 1 a closing part is put back (`0x10177F70`);
progress += dt; once none moves, still, open when it was opening. The placement: the value times the
ratio (degrees for the turns, ×π/180): type 0 the sight turned about the kept X axis, 1 the X axis
about the sight, 2 the sight about the current banking (`0x101792D0`, `rotateCW`'s computation;
set with the up axis, vt+`0x30` / vt+`0x28`); 3, 4, 5 moved from the kept position along the X axis,
sight or banking (vt+`0x1C`).

## 6. Bodies

Every zombie's object (`Zombie_Actor.obj`) carries `Zombie_Actor_Loot` (type 2, picto 6, enter
`0x1000008`, exit `0x1000009`, camera action set 700). The spawner gives it its items: with
`m_ItemPolicy` 1 or 2 each of `m_Items` but −1 and `0x219` (`0x1023CF20`, `0x10095380`). A crossbow
bolt that stays in a zombie adds one round `0x68` (`0x10260BAF`). The bunny keeps its container
(`+0xE5C`, `0x10093150`) and each update (`0x1009A930`'s loot part) sets its callbacks' bases (the
object's position, or the finishing blow's point for John Doe; the sight; `+0x5AC` cleared), and,
unless it's the doctor, applies its AI modifier only on a body that may be searched: dead, its
puppet in category 2 or 1, not a jammer whose death isn't handled, `+0xE8B` clear, the second
callback's timed text over. A fully ragdolled body's point rises to its bone `0x1630ABF4`'s height.
The finishing blow isn't offered while the body's loot is in use.

The previous survivor's zombie (`rabbids::PlayerZombieSpawner`, `0x102373B0`) makes its body's loot
type 9 with the saved inventory (`0x10178170(items, player 0, the fake, the identity's flag)`: the
entries replaced, 100% each, `m_isRandomGenerated` cleared; with the flag a weapon becomes its
ammunition, `0x10053670`, kept only with a count). John Doe (the fake) hands everything over at the
begin (`0x10097C80`: the bag `0x214`, then each entry given through the actor's inventory (with the notice: an unseen item speaks, [flow/dialogues.md](flow/dialogues.md) 8.3) and taken out; between the bag and the entries the dialogue manager is told to skip rank `0x8F` once, the pistol's remark), and the use is refused.

### 6.1 The items' drop

`rabbids::ItemsDropManager` (`MNG_ItemsDrop.obj` in `_kit_interne`; hash `0x7F91DAD7`, size `0x290`,
registration `0x102CB8F0`, constructor `0x102C99D0`, vtable `0x1034C8C8`;
`Rabbids/Gameplay/Loot/ItemsDropManager.cpp`) puts random items into the zombies' bodies. Its reset
(`0x102CB690`) makes it the AI manager's `+0xA0` (its destructor `0x102C9CA0` clears it), empties its
lists and asks for the seen types again. It has no save of its own: its vtable's save entries are
empty, and what it deals is in the bodies' loot.

**Registration** (`0x102C9F40`, from the zombie's start `0x1009B4D0` after its explosive's zone): a
zombie that isn't a previous survivor's with `m_ItemPolicy` 0 (its spawner gave it nothing), or any
with 2 (its spawner's items and the drop's), while the manager exists. A body with a loot container
(`0x10093150`) goes into the special zombies' list (`+0x22C`; `0x10054120`: explosive, jammer,
armoured, spitter, screamer or super) or the others' (`+0x21C`); the timer (`+0x280`) restarts, and a
body that's kept (`m_KeepCadaver`) is counted (`+0x284`).

**The seen types**: at the first update after a reset (`0x102CB0F0`, `+0x288`), the types the game
player has seen ([inventory.md](inventory.md) 13, `0x102C4B30` → `0x1019A210`) among the weapons
1..`0x16`, the throwing weapons `0x51`..`0x55`, the ammunition `0x65`..`0x6E`, the medicines and food
`0xC9`..`0xD6` and `0x12D`..`0x130` (`+0x270`). Only those drop, until the next reset (a level's load).
A profile's come from its `weaponProgression`, restored before the level's set-up: a profile without
one (a new game's) drops nothing in its first level.

**The decision**: the timer counts each update; five seconds after the last registration, with the game
player's actor and inventory and a zombie registered, the need (`+0x40`, `0x102CAD20`) is decided and
its data (`m_Need_HP_Data`, `m_Need_Ammo_Data`, `m_Undefined_Data`) dealt when its curve exists; the
timer restarts. Then (or without a player) the lists empty and the kept bodies' count is 0. The need:
- 0, the health, when the health over its maximum (`0x10255200(0)`, `0x10255240(0)`) is below
  `m_HealthRatio_Min_Need_Health` (0.3) and the inventory holds no medicine or food (`0xCA`..`0xD6`);
- 1, the ammunition, when the inventory holds a gun (1..`0x55` but 4 and 6) and every gun's rounds (its
  slots' counts, `0x101F6DD0`) and ammunition (`0x101F6CD0`) are at most max(`m_NbAmmoMin` 4, its
  pickup's `m_Pickable_CapacityCount` × `m_AmmonRatio_Min_Need_Ammo`, 0.5 in the data, truncated); a
  gun whose pickup doesn't resolve isn't asked;
- else 2. The guns are those of the inventory's first n entries, n being how many entries have a type
  in 0..`0x21A` (`0x1024A3A0`): known-bugs.md #151.

**The deal** (`0x102CA290`):
- The zombies' count n' = n + (int)(kept bodies × `m_CorpseRatio`) − kept bodies. The probabilities of
  0..`m_NbMaxItemsbyZombie` × n' items (`0x102CAB40`): each the mean of `m_ProbaCurve` at its interval's
  two ends (the second at most 1), over their sum. The random table's next value (`DAT_10397CA0`) picks
  the count: the first whose cumulated probability passes it. None for 0.
- Each item's category by `m_CategoryProba` (medicines and food, ammunition, shooting weapons, throwing
  weapons, traps) over their sum, one table value each: a category whose `m_NbMaxItemsBySpawn` (above
  0; the defaults 2 medicines, 1 shooting weapon, the others −1) is reached leaves, the rest over what's
  left.
- Each item's type from its category's list (`m_*_TypeProba`, `rabbids::WeightedItem` {`m_ItemType`,
  `m_Weight`, `m_Quantity`}): the weights with a held gun's ammunition (its first entry) ×
  `m_CurrentWeaponsFactor` (3) and the types not seen 0 (`0x102C9FD0`), over their sum (`0x102CA150`,
  whose SSE loop adds eight at a time); one table value takes the weights off until it's at most 0. An
  ammunition's quantity is `m_AmmoQuantity_Curve` at the next table value, in percent of the type's
  `m_Pickable_CapacityMax` (`0x102CB3E0`), truncated, its low byte, at least 1; another type's is its
  `m_Quantity`. A value past every weight (all 0: nothing of the category seen) gives nothing.
- The giving: the special zombies first, one item each in their order (vt+`0x54`); then, while items
  remain, a list (both: the table's next value below 0.5 the special one) and an entry of it by the
  generator (`DAT_1035C010`) modulo its size: its loot takes the next item, and leaves the list once it
  holds `m_NbMaxItemsbyZombie` items or more (vt+`0x5C`); an entry whose object or loot is gone leaves it
  as a miss. More than 20 misses, no zombie left or no item left ends it. The cap is tested after the
  add: known-bugs.md #150.
- In the code `0x102CA290` is `ItemsDropManager::deal`, cut at these seams into `itemCountDraw` (the
  count), `categoriesDraw` (the categories), `dropsDraw` (the types and quantities), `dropsToSpecial`
  and `dropsToRandom` (the giving), called in that order (the cut makes the compiler repeat one
  comparison of the categories' sum, `0.0 < sum`; no arithmetic changes).

**The simulation** (`0x102CB020`, each update): a need with `m_SimulateProba`, its curve and
`m_NbZombies` fills `m_Probas` with that count's probabilities, then clears both (an editor's aid: the
data asks for none).

**The data** (`MNG_ItemsDrop.reflx`): the health's need 0.5 medicines and food, 0.3 ammunition, 0.1
throwing weapons, 0.1 traps; the ammunition's 0.15, 0.6, 0.1, 0.15; the undefined 0.25, 0.4, 0.15, 0.2
(the shooting weapons 0 in each); `m_NbMaxItemsbyZombie` 1 (the class's 2). `ZOMBI --headless --drops` prints
the registrations, the decisions and the items given. Check: `zombie_items_drop`
(`tools/check_items_drop.py`: a bed save's seen types (1, 6, 101) continued in the Palace, whose seven
zombies register; at frame 359 the ammunition's need deals `101:2` to the special zombie and `101:6` to
another).

## 7. Checks

`ZOMBI --headless --loot NAME` prints each container's state and the inventory's looting. The badge
locker: `ZOMBI --headless <Data> --wog M01M02_SafeHouseRoomSASS --loot CasierHaut --interact --give-item 532,1
--teleport 0.5,4.318,-20.2,60.932,-90` with an input of 60 idle frames, 6 with E, 300 idle: its enter callback enabled once the
backpack is given; E starts behaviour `0x34`, the drawer opens (parts 1, then open), the inventory
loots it with the entry `523:1/1`; about a second later the first-person action ends, the drawer
closes and the looting ends (L4). The bodies: in `zombie_finish`'s level the corpses placed dead
apply their loot at once, the roaming zombie's stays off while it lives.

## 8. The resources manager

`rabbids::RessourcesManager` (`Mng_Ressources.obj` in `_kit_interne`; hash `0xECB09E84`, size `0x130`,
registration `0x102C5270`, constructor `0x102C2A70`, vtable `0x1034BEA0`, base `rabbids::AIMng`;
`Rabbids/Gameplay/Loot/RessourcesManager.cpp`) deals the resources of the maps: the weapons the player has
lost and a share of ammunition, throwing weapons, medipacks and traps for each map; it keeps them in the
profile and hands each map's to its resource spawners when the map is played. Its reset (`0x102C4CF0`)
makes it the AI manager's `+0x9C` (its destructor `0x102C2E00` clears it), gives its object apply rank
`0xF`, empties its spawners and hubs, clears *delivered* (`+0xC9`) and the map (`+0x11C`, −1), and
restores its lists from the profile (`0x101BE570` → `0x102C4F70`); its init (`0x102C31A0`) clears
*delivered* again.

**The data** (the shipped `Mng_Ressources.reflx`; stale fields the class doesn't have are skipped):

| Field | Offset | |
|---|---|---|
| `m_global_cat_distribution` | `+0x30` | `categories_distribution` (`0x102C55C0`): `m_cat_ammo` 30, `m_cat_throwing` 20, `m_cat_medipack` 30, `m_cat_traps` 20 (percent of a map's count) |
| `m_global_distribution` | `+0x40` | `sub_categories_distribution` (`0x102C59F0`): `m_ammo` (8), `m_throwing` (2), `m_medipack` (7), `m_traps` (3), each a list of `ress_global_entry` {`name` +0, `percent` +4, `qty` +8 (the deal's count), `itemType` +0xC} |
| `m_weapon_by_map` | `+0x80` | `weapon_map` {`mapId`, `itemType`, `area`}: read, used nowhere |
| `m_HUB_Maps_Binding` | `+0x90` | `HUB_Maps_Binding` {`m_area` +0, `m_mapId` +4, `hasBeenScanned` +0xC}: 16, the macro map's areas of maps 2..10 (map 5, the supermarket: areas 1 and 2) |
| `m_AmmoQuantity_Curve` | `+0xA0` | `RessourcesManager_AmmoQty.crv` |
| `m_timeToDisplayCCTV_Log` | `+0xA8` | not in the data; read nowhere |
| `m_local_qty_range` | `+0xAC` | `ressource_local_setup` {`mapId` +0, `qty_min` +8, `qty_max` +0xC}: 10 maps (6, 4, 3, 7, 5, 8, 2, 9, 1, 10), each 5..10 |
| `m_debug_mode`, `m_debug_localMap` | `+0xBC`, `+0xC0` | read nowhere |

**The deal.** The lost weapons (`0x102C3F60`): the weapons' list (`+0xFC`) emptied; false without the
macro map (the DRC manager's application 24, `0x102AAE70`) or without the Safe House chest
(`GPE_SafeChest_BaseNew.obj`, `0x51113D51`, the engine interface's vt+`0x18`, with its loot container
`0x10093150`). The chest is a member of `_kit_interne`'s prefab group `PFB_GPE_SafeChest_New.igr`, in world
space at the Safe House: the kit world is every map's, so the chest is loaded everywhere. Each weapon 1..0x16
the game player has seen (`0x1019A090`) is lost when it's not in the chest's record of map 1 (`0x102C4AB0` →
`0x101C0E70`), not the L9A1 (1), the bat (6) or 10, the player's actor has an inventory, none of the
inventory's item instances is of the type (`0x1024A3A0(t, t)`), and the previous survivor's zombie of the
current map (`0x101BCD00`, its items at `+0x18`, their count's byte `+0x1C`) doesn't carry it. The list is
shuffled (`0x102C2180`: Visual C++'s `std::random_shuffle` on the C runtime's `rand()`, `0x102C2FE0`; the game thread's one generator, which starts after the 0x24C2 draws of the exe's post chain table, T335), and
each weapon given a random area among the bindings' that the macro map has visited (`0x10214990`:
`MTH_IntRand(0, their count)`). True. A dropped gun keeps its instance unless its slot's count was 0 (the
drop forgets it only then, inventory.md 7.3), so it isn't lost while the survivor lives.

The local items (`0x102C3EB0`): the items' list (`+0x10C`) emptied; for each entry of
`m_local_qty_range` in order, the categories' counts cleared (`0x102C4E60`), a count `q =
MTH_IntRand(qty_min, qty_max)` (the engine's `r % |max − min| + min`: 5..9), shared (`0x102C3740`) and
made into items (`0x102C4480`, categories 0 to 3). True. The share, each category in turn: the entries
whose type the player has seen (`0x1019A210`); `n = floorf((float)(u32)(percent × q) × 0.01f + 0.5f)`
(the product through a double, the floor by SSE); one item at a time while `n > 0` and some entry is seen:
`p` = the random table's next value × 100, truncated; the seen entries' percents taken off `p` going round
from the first until `p ≤ 0`, the last one's count + 1 (entry 0's when `p` starts at 0 or below). The
items: each entry's count gives as many {qty, type, map, area}: an ammunition's quantity the type's
template pickup's `m_Pickable_CapacityMax` (`0x102CB3E0`) as a float times the curve at the random table's
next value, times 0.01, truncated, at most that capacity and at least 1; the other categories' 1; a random
area of the map's bindings (`0x102C4310`, `MTH_IntRand(0, their count)`). Maps 1 and 8 have no binding:
their items keep the area word the stack had (known bug #194).

**The update** (`0x102C31B0`). A new map (the game flow's `+0xA8`): the profile's scanned areas restored
(`0x101BE5A0` → `0x102C4EF0`). With the game manager and its gauges shown (`0x10288C10`): after a death
(`+0x128`) nothing until a frame that changes the map with the flow's load mode (`+0xDC`) 2, the rebirth;
else the delay (`+0x120`) counted down (`MTH_FloatMin(dt, delay)`), then, with the game player, the CCTV
log (`+0x124`): while above 0, counted down and shown each frame (the HUD's `0x1012E9A0`:
`displayCCTVLogEvent("1", the menu bank's text 0x82)`, "New intel.<br>Check your CCTV Monitors."); at 0
hidden (`displayCCTVLogEvent("0", "")`) and set to −1. With the game player's actor's inventory: dealt
(`+0xC8`) and not delivered with spawners and hubs listed, the map's resources delivered (`0x102C3410`) and
*delivered* set; not dealt, dealt (the lost weapons, then the local items, their results ANDed: the local
deal runs each time) and the profile's list written (`0x101C0100`). So before the first deal of a profile
the update deals once the player has an inventory, and again each frame while the chest is missing.

**The delivery** (`0x102C3410`, the map's areas from the bindings). Each area in turn: its spawners that
allow weapons (`0x102C49E0`, `m_WeaponAllowed`) emptied (vt+`0x68`), and each lost weapon of the area given
to one of them at the gamecode generator's draw (`(s >> 8 ^ s) % their count`; vt+`0x54(type, 1)`, which a
full spawner refuses). Then each area in turn: its spawners shuffled (`rand()`), and each item of the area,
in the list's order (the first of a later map ends the area), given to the next spawner not full (vt+`0x64`),
going round (vt+`0x54(type, qty)`, the type appended to the spawner's `+0x3C`); the next spawner and the
count of full ones met carry on from item to item and area to area, and an item is skipped once every
spawner has been found full (unless one is a container, `+0x54` 1). A resource spawner (`rabbids::
RessourceSpawner`, registration `0x10239030`, `AI_RessourceSpawner` objects; `Rabbids/Gameplay/Loot/LootSpawners.cpp`)
registers at its init (`0x10238F10` → `0x102C4C20`, with its hub's map and area when the hub is listed);
its add (`0x10238CE0`) copies the type's template pickup (`0x1024A530`, `OBJ_Duplicate`) at its matrix,
applies the pickup's `m_Pickable_Offset` (`0x10169DB0`: moved by its translation, its axes those of the
offset), gives it the count and the manager's mark (`+0x640`), renders it unless `m_Invisible`, applies it,
lifts it 5 mm, and counts it (`+0x4C`); full at one. A CCTV hub (`rabbids::HUB_CCTV`, registration
`0x10251710`, `Rabbids/Gameplay/Loot/LootSpawners.cpp`: `m_mapId` `+0x30`, `m_area` `+0x38`, `m_areaTitle`,
`m_alreadyScanned` `+0x40`) registers at its start (`0x102515E0` → `0x102C4B70`: the spawners that name it
take its map and area). The loot containers derive from the spawner but have their own init
(`0x10178540`): they never register, and a container whose hub is loaded is emptied at its reset (2) and
stays empty (known bug #193).

**Taken** (`0x102C4D80(type, count)`, from a marked pickup's use and a hub container's remove): on the
macro map's current place (`+0x7B0`), a weapon (1..0x55) of that type and area out of the weapons, or an
item of that type, area and quantity out of the items. The copies are the area's (lost at an area change);
the manager's reset on the next load hands out what the lists still hold.

**The hubs.** A hub's update (`0x10251620`): not scanned yet, or `m_alreadyScanned`: when its object's
`rabbids::ScannerPickable` is analysed (`0x1001B0F0`, `0x101E0570`) or `m_alreadyScanned`, scanned
(`+0x41`), the manager's binding of its area scanned (`0x102C5DB0`, the profile's scanned areas written,
`0x101C0130`), its record written (`0x101C0220`: the current world's `+0x98` list, made on first use),
`m_alreadyScanned` cleared. Its init (`0x10251600`) reads the record (`0x101BE770`). The record isn't a
reflected field: it lasts while the profile is in memory (not across a continue). `0x102C4420` counts the
scanned bindings for the macro map.

**Death and reroll.** The death (`0x101A03E0`, after the previous survivor's zombie and the quest items
lost) calls `0x102C3140(4, 2, 1)`: dealt again (both deals, the profile's list), the log's delay 4 s and time
2 s, and the wait for the rebirth's map. `Exec_RessourcesManager_Reroll` (`0x102C2A40` → `0x102C3090`,
`rerollParam` {`displayHUDMessage`}, nine calls: the Safe House's `LD_Seq_Reroll activation` at missions'
milestones, M10, M14, the Nightmare's grating with no message): with its parameters, dealt again, no delay, no
wait, the log 6 s with the message, else 0 (hidden at once).

**The save.** The profile's `ressourceDistribution` (`rabbids_save::RessourceDistribution`, Profile
`+0x298` = the save manager's `+0xD90`, registration `0x101C7840`: `ressourceDistribution` +0, a list of
`rabbids_save::Ressource` (`0x101C7730`: `qty`, `ressourceType`, `mapId`, `areaId`, u32s), and
`deeLettersUnlocked` +0x10, the notebook's) and `HUBStatus` (`rabbids_save::ScannedHUB`, `+0x2AC` = `+0xDA4`,
`0x101C78F0`: `scannedHub`, packed i32s). The capture (`0x102C5C90`, at each deal and the snapshot
`0x101C0020`) writes the weapons as {1, type, their `+4`, area}, then the items; the restore (`0x102C4F70`,
the manager's reset) takes a type 0 or above 0x55 for an item, else a weapon, sets *dealt* when there's any,
and sorts each list by its map (`0x102C22E0`, `0x102C21E0`: Visual C++'s `std::sort`, unstable). The scanned
areas: `0x102C5C10` / `0x102C4EF0`. So a continue hands out the saved deal with no new one, and a death
deals again with whatever the player then holds.

`ZOMBI --headless --ressources` prints the deals, the resources taken, the areas scanned and each item a spawner
gets, and the lists (weapons `type@area`, each map's items `type:qty@area`, the scanned areas, the macro
map's place) when they change. Not mirrored: T161. Checks: `ressources_save` (`tools/check_ressources.py`:
a Safe House bed save's 21 handgun rounds' items saved; continued in the supermarket, restored without a
deal, map 5's two handed to its spawners; the known L9A1 made a Magnum: the death deals it lost to area 1),
`ressources_deliver` (the supermarket: dealt at boot frame 22, `AI_RessourceSpawner($EFD)_1` and `_4` given
`101:1` and `101:2` at 23, the second picked up at 64: `101:2 taken`, map 5's list down to `101:1@1`),
`ressources_death_log` (a death in the Safe House: dealt again at 123; after the rebirth the log from 1894 to
2014, hidden at 2015), `ressources_hub_scanned` (M02: the park's hub analysed at 992, area 1 scanned).

Regression (worktree build against main's `a34963a2` built beside it): of the 359 text cases 74 differ, 35 by
the count of the level's running instances only (the spawners and hubs now run) and 39 by the deals' draws
(the random table and the engine's generator they take: the zombies' looks and voices, a drop's and a throw's
draws, the backpack kneel's camera, the Nightmare's reroll; with the deal switched off they're identical to
the run without the manager); the mission items' package changes none; new cases: the four above and
`inventory_lost_items`. Of the 174 renders 20 differ: 10 by the deals' draws (`grenade_blast`,
`flare_burning`, `throwable_grenade_release`, `safehouse_collision_dynamic`, `survivor_body_far` / `_spawn`,
the four `weather_*`), 10 by the chest now drawn by the CCTV desk at the Safe House start's right edge
(`bat_raised`, `bat_blood`, `bat_arms_blood`, `hud_health_hit`, `hunter_shells`, `safehouse_play`,
`spit_on_cam_move`, the three `throwable_*_hand`).

### Corpse attachments [V, 2026-11-07]

Removing a type-104 loot entry calls `BunnyActor::boltLootRemove(count)` (`0x10178060` → `0x100985A0`). Each retained round destroys the first resolving projectile (`CharacterVFX`, `0x10268A90`) and decrements the actor’s bolt count. Expired references remain until the effects’ ordinary clear. A partial stack reduction (`0x101F9550`) does not run this removal path.

A hanging corpse’s fatal cutting head hit (`0x10096850`) disables the constraint’s MOTION, restores the search callbacks’ saved generics, hides/releases the rope object, clears the puppet’s neck follower and stops its current generic before invoking death callbacks. `corpse_attachments` checks a real crossbow shot followed by a backpack drag and the subway hanging corpse’s head cut. Headless `--corpse-attachments` reports live/rendered bolt counts and rope visibility; `--opaf` accepts an optional final body-part index for an exact hit.

### The supermarket's hanged corpse: cut, scare, loot [V, 2026-11-10]

A live report (2026-11-10): the player cut M02's hanged zombie down (head off, rope released), ran up at once and looted it; the corpse played its scare, the player stayed in the loot animation (`0x8 [3C 34 18s]`: the walk `0x18` suspended under the interaction `0x34`) and the loot screen never came up. **Not reproduced** (the checks below pass; 9 holds the second hunt with real bullets, and `ZD_LOOT_TRACE`); what was traced and measured:

- **The corpse.** `Spawn_Mission_Hanged.obj` (`EFD0331E`, `BrickLane_CommonSupermarket.wor`): `Stance` 2, `m_Ragdoll` 1, `Animation` `0x100022`, `m_Constraint` `GPE_cable_pendu`, `m_KeepCadaver` 1, `m_ItemPolicy` 2, items 101 x3 and 208 x1. Its `m_SciptedPhasesList` (two phases with a `Test_PivotInBV` trigger and the wait animations `0x100022`, `0x100024`) is **ignored**: `0x100994A0` copies the list only with `m_ScriptedPhase` set, and it is 0 here, so the one phase is the stance's (dead stance: health 0 at the spawn, `+0xE8A`, never counts its death clock: `keep` 1). It hangs dead from its first frame, like the subway's.
- **The scare.** `LD_ZDE_WakeHunged.obj` (`EFD03F83`, `MBrkLnSM_M02_HackSMcams_LD.wor`, a zone at (195.40, 193.11, 2.68)): `Test_PivotInBV` mode 0, key object 0 (the first player's puppet), state 0 (the entering edge) starts `Exec_PlayAnimation(Spawn_Mission_Hanged) {m_Anim = 0x100024}`, i.e. behaviour `0x51` (priority 6, channels `0x16`, blocked `0x10`) on the actor (`0x1023CC20`): the generic plays until it ends, about 3 s. The zone holds (194.5, 191.5) and (193.5, 192.2) and not (194.5, 190.0) or (192.0, 192.2). The sequencer completes once. A hit while it runs makes no cut (the paf arrives, the reaction waits behind the priority-6 behaviour), and a paf in the first seconds after the spawn isn't dispatched.
- **The loot flow** (DLL, matches ours): begin `0x10177B70` (refusals end before the actor's behaviour starts: `0x1015E300` asks the begin first), the actor's behaviour `0x34` (`0x101049C0`): state 0 places the player (teleport), calls the template's use `0x1015E380`, whose activation `0x10177D70` opens the container (`partsState` 0 only; `DAT_1038D7B4 + 0x5C` is the AI manager's pointer to the DRC manager, so without one it returns before the screen: ours tests it, 2026-11-10) and asks the DRC manager's inventory open `0x102AC8C0`; state 1 waits on the generic action (`0x1025BEA0`): a loop until the screen's close (`0x102ACC70` → `0x10177710` → the exit callback's use `0x10161CC0` → its own `0x34`), so what the behaviour waits on is the screen's close; nothing else ends it. Without a screen nothing closes it: the player stays kneeling. `0x10096850`'s head cut sets the callbacks' *saved* generics (`vt+0xFC`) `0x1000008` / `0x1000009`; the rope's take (`0x100994A0`) set `0x1000027` / `0x1000028` first, which we don't mirror (the hanging corpse is searched with `0x1000008`; T93).
- **What was tried** (headless, `--opaf` head cut at 4 to 8 s, player teleported or walking into the zone at the cut or up to 0.6 s before/after, E at every frame from the prompt's first (0.33 s after the cut) to 9 s, 1 to 150 frames long, mashed, with W / Shift+W held and the walk suspended, aiming with a pistol or the crossbow, scanner open, GamePad levels 2, 4 and 6, the bodies of 40 local seconds (Chav and Trader, female; one Trader male), idle variations on, a long wait (31 s) before the close): in every run the container opened and the screen showed (`loot inventory looting 1 count 2`), Tab closed it and the player's behaviours returned to `[3C 12]`. Also checked: a forced loot-modifier apply-off during the use (T93 (6): the screen and the close still work), a first-person loot as a diagnostic (the third-person view skipped: the first-person generic ends by itself after 1.4 s and the screen closes), the subway's hanged man and a dead-spawner cadaver looted the same way.
- **Check:** `hanged_loot` (`tools/check_hanged_loot.py`): the cut, the scare, E at once, walking in, from outside the zone (the scare starts as the interaction does), taking the items; each ends with Tab and `[3C 12]`. `ZOMBI --headless --corpse-behaviours` prints each dead actor's behaviour list and brain state.
- **Retail checks / what the report needs:** the HUD line (or a log) at the stall; the weapon that cut the head and whether it was a bolt or a shot; whether the GamePad was scanning or showing a screen; whether the player was walking (`[3C 34 18s]` says the walk was suspended); whether Tab or Esc did anything; the time from the cut to E.

## 9. The loot trace and the second hunt for the hanged corpse's stall [2026-11-10]

**`ZD_LOOT_TRACE=1`** (AI_InteractiveObjectCallback.h; docs/engine.md, debug variables) prints, to stdout, each step of a loot with
`f=<frame> t=<game clock> dt=<ms> wall=<s>`: `loot prompt SHOWN/HIDDEN`, `loot begin asked / ACCEPTED / REFUSED`,
`interaction 0x34 ENTER / walk-in / state 0 / waiting (every 0.5 s) / DONE / EXIT / ABORTS`, `loot activation ... ->
the container opens and the screen is asked | NO open and NO screen: the parts aren't still`, `inventory looting
STARTS / ENDS (-> the container is closed by the game player | NO close of the container: the exit callback never
starts)`, `drc loot screen open request made / open request taken / open request DROPPED / requests held back: the
world's pause is on / state change / close(...)`, `carousel closes application N: key 0x119 .. key 0x11A .. escape ..
not-still .. (fall reference, feet z)`, `loot list: the container is GONE / the player is GRABBED or PUNCHED`,
`loot callbacks of K: enter a -> b, exit c -> d`, and `body K at x,y,z: lootable (alive decaying down serum-busy
jammer-ok) ragdoll-full loot-in-use modifier-applied` whenever a body's state changes. To catch the failure in the
window: `ZD_LOOT_TRACE=1 engine/build/ZOMBI.app/Contents/MacOS/ZOMBI > ~/Desktop/loot-trace.txt` from a terminal at the
repo root, play to the stall (shoot the hanged zombie, loot it), quit, send the file.

**The real shot, not an injected paf.** `check_hanged_loot` (the last case, `real_shots`) fires a real Browning bullet
(`RMB` to aim, `LMB`) at the hanged man's head from outside the zone (194.564, 189.4; with the mouse's 4 x -18 counts of
pitch the bullet's impact is at z 4.57..4.77 and the paf's body part is the head: `gore cut 07C159A2`, the rope's
constraint off, `rope 0`), runs in and presses E, at 60 and 30 fps (33 ms frames) and shot-to-E delays of 0 to 0.8 s;
the trace shows each step and the checks require them all (prompt, begin accepted, behaviour 0x34, activation, the
request taken, the application on, the close with the exit callback's use, `DONE`), and no `REFUSED / DROPPED / GONE /
GRABBED / PUNCHED / NO close`. The same from the maintainer's own spot (194.256, 192.111, the pitch about 4 x -56) and
about 100 variations in all (60, 30 and 20 fps; the shot-to-E delay 0 to 1 s; the run-in 0.25 to 1 s; mashed E): all
open the screen. A bat swing at the body (it hit nothing from there), the loot of the still-hanging body (the prompt is up from the spawn: the walk-in
places the player at the floor and the screen opens), and a crawler next to it (`Spawn_Mission_02CrawlerCold`, which
kills the headless player) were tried too. **Still not reproduced.** What the real shot showed: a pistol bullet at the
hanged body hits the leg (`060DF401`, `wound channel` region 2) or the chest (`530EC1CB`, region 4) at z 3.5..4.4 and
cuts nothing, the rope stays; only a bullet at about z 4.5..4.8 (the head) cuts and releases it (the body then falls
in 0.35 s, slides up to 1.4 m for 3 s, its callback point at the hips' height, 4 m while it hangs fully ragdolled).

**What the DLL says can leave the player kneeling with no screen** (the symptom's mechanism, each step [V] in the
DLL, none seen in a run yet): the activation `0x10177D70` asks the screen (`0x102AC8C0`: `0x101FA320(container)`,
the manager's open request `+0x62B`) and the player's behaviour 0x34 then waits for the exit callback's use. The
only things that end that wait are the screen's close (`0x102ACC70` / `0x102AA5F0` → `0x101FA320(0)` →
`0x10177710` → the exit's use) or the behaviour's abort. `0x101FA320(0)` starts the exit **only when the application
is on (`+0xA4`)**. [Corrected 2026-11-14: the application is on in the same update that takes the request: `0x102ACE00`
runs `0x102AEA00` (the request taken, the current application set), then `0x102AD010`, whose second loop turns the
application on (`vt+0x70(1)` sets `+0xA4` at once) and which ends with `0x102AD320`, the close test. The window this
paragraph described, a close with the application still off, is the one frame between the activation (the behaviour,
later in the frame) and the next frame's request: no key or fall test runs in it. The traces agree: `request taken`
and `app on 1` in the same update.] A close by a key or the fall test in the update after the request therefore does
start the exit. The container's own `partsState` (`+0x5A4`)
is the other gate (the activation skips the open and the screen while it isn't 0 and still answers success):
only the callback's update (`0x10176DC0`, while its modifier applies) brings it back to 0, so a body whose loot
modifier is applied off between the activation and that update (the body's lootable test, `0x1009A930`) leaves
it at 1. `InteractiveApplyOff_CB` (`0x10176830` → `0x101779B0`: both callbacks' enable bytes cleared) is hooked
since 2026-11-11 (OT-0339, T93 (6)), so a body whose loot modifier stops applying has its callbacks disabled at
once: in `loot_body_punched` the 39 loot modifiers that go off at 0.067 s clear their callbacks, and the
interaction prompt's first sample of frame 0 reads "" where it read "LOOT" (the body's own update enables it again
the same frame). Every one of these
paths is traced by `ZD_LOOT_TRACE`; none printed in the runs above.

### Status [2026-11-10]

Parked. The maintainer hit the stall twice on a live build (always this corpse, `[3C 34]`, health 75, bat in hand, frames of 30 ms); with the trace build it didn't happen in the first run, and it usually happens while the machine is under load. Not reproduced headless at 20, 30 and 60 fps with real bullets. Untested: one long hitch frame (a dt of 200-500 ms) on the frame of the shot, of the open request, or of the first frame after it (the 'close before the app is on' window above, the fall test's `fallReference - feet z`, a timed state that a long dt skips). To settle it: capture a `ZD_LOOT_TRACE=1` run when it happens (the `interaction 0x34 waiting` lines show the stuck state), or add a test-only hitch option to the headless run and sweep it.

**2026-11-11: the prompt flickers while the cut body falls; not the stall.** After the skeleton's two matrix buffers
were mirrored (gore.md 7.2; bisected to merge `2f3a4f39`) the `hanged_loot` case "from outside the zone" (the player 2.1 m from the body, at the
edge of the prompt's reach) stopped opening the screen: its E at frame 381 found no prompt. The body lands and slides
for about a second after the cut, and `BunnyActor::lootRefresh` (`update1`, before the frame's animation update)
reads the loot callback's point through the skeleton's *older* buffer, so the callback's point lags the body by an
update: the prompt is up at 381, down at 382, up at 383 and down again at 399 (`ZD_LOOT_TRACE`: `loot prompt SHOWN` /
`HIDDEN`). An E in a frame the prompt is down (or the frame it comes up) takes nothing: no `loot begin` is asked,
so no behaviour `0x34` starts: it is not the live report's stall (a begin that was accepted but whose screen never
opened). Every E at 384 or later (a single press, 3 frames; a mash) begins, opens the screen and closes it
(`loot begin ACCEPTED`, `interaction 0x34 DONE`), and the check presses at 384 now. The lag is the exe's by the
trace in gore.md 7.2; a retail check: the prompt's flicker beside a just-cut hanged body at the edge of the reach.

### The lift teleport [2026-11-11]

A live report (Ravens Flat): the player rode the lift, two shaft zombies fell into the car and were killed, one corpse was looted in the car, the player walked out, killed another zombie outside, and looting that one put the player back in the car, at the first corpse, whose doors then closed with the player in it. Not the loot's own target: the walk-in's point was the second body's (`ZD_LOOT_TRACE`: `interaction walk-in: from ... to ...` is right) and no script moves the player (`tools/level_scripts.py`: the only `Exec_Teleport` of Ravens Flat moves a blip). The cause is the **puppet swap** every third-person view makes (the backpack's too: Tab alone reproduces it): the swap places the puppet it brings out at the actor with `Puppet::placeObject` → `OBJ_PosSetCut` (`0x6D0730`, which sets the matrix through `0x62F880(m, 1, 1)`, keeping a child's local in its father's space). In the car the player's puppets are the car's children (the DYN's ground report on the COB with flag `0x20000`, physics.md 2.4); the third person's, parked after the first loot, kept the car as father with its local in the car, and the engine's `OBJ_PosSetCut` wrote only the world translation: the next object pass put the puppet back at its stale local, and the actor, which follows its puppet, came with it. Fixed (`OBJ_PosSetCut` through `posSet`); `dyn_lift_puppets` (`tools/check_lift_puppets.py`: ride the lift, open the backpack in the car, walk out, open it again: the player stays in the hall; before the fix the puppet came out at the car, 5.9 m away, the frame after the second Tab). Also seen while looking: a body killed in the car is a child of the car (the zombie's puppet grounded on it) and stays one; its callback point is its object's, which follows the car. `--zitem NAME,TYPE,COUNT` (a test switch, docs/engine.md) gives a spawner's next zombie an item so a check can loot its body.


## 10. The loot screen dropped by an attack slot, and the kneel that stays [2026-11-14]

The report (user, 2026-11-14, the 2026-11-10 build `396eeb88`, the supermarket `M02_SupermarketEXTtoSupermarketIN`, feet
194.50 192.24 2.18, `behaviour: 0x8 [3C 34 18s]`, 34 fps, health 100, the pistol in hand): after E on the hanged corpse
the inventory never shows and the player stays in the loot kneel with no way out; the camera is in front of the
survivor's face. Every stall has had that camera.

**What the screenshot says** [V, 2026-11-14]. (1) **The camera is not the cause, it is the 2 s mark.** The loot's camera
is the custom camera's action set 700 (`CAM_PlayableActorCamera::customSet`, several actions); the shipped view is
behind and above the survivor, and a view blocked within 0.3 of its way for more than 2 s swings to another action
(`customPick`, `0x101936C0`, 0x101945F0's tail; `ZD_LOOT_TRACE` prints `custom camera: blocked ... action a -> b`). The
survivor kneels against the butcher's tiled wall, so the front action is the one left clear: it shows after a stall
of a couple of seconds, behind an open screen it would be hidden. (2) **The HUD is the idle one**: the minimap's
picture in picture (bottom right, with the level selector and its button) is drawn and the call buttons are not,
where a loot in its first second (a render of the hanged corpse's loot 0.6 s after E, taken for this note) shows the call
buttons ("Backpack", "Pad Upgrade") and no picture in picture. So the DRC manager's current application is the minimap, not the inventory
(`current_` 11): the screen was never requested, or it was dropped. (3) The screen needs a full second even when
nothing goes wrong: the application's display flag (`0x101CF790`) turns on once the application has been on for 1 s
(`onTime_ <= 1.0`, unless another group-1 application was just turned off), so the first second of a loot shows the
kneel, the minimap's picture in picture gone and the call buttons: the screen "pops up" at +1 s, after the open
request, and a drop before that is a screen that never appeared.

**The mechanism** [V, DLL; reproduced]. `AppInventory::lootList` (`0x101FD4B0`, each update while looting) closes the
screen with `0x102ACC70(0, 0)` when the container is gone **or the player's grabber (`+0xE50`) or puncher (`+0xE54`) is
set**, and that call passes no container, so the container is not closed and the exit callback never starts (`0x102ACC70`:
`close` asked, `0x10177710` only with a container). The slots are taken when a zombie *begins* an attack (the prepare
states: `0x100B8350` the puncher's, `0x100B8030` the grabber's; given back at the prepare's end, a miss or the blow's
end, `0x100B2BB0` / `0x100B2AC0`, mirrored in `BunnyControllerStates.cpp`), about a second before the blow lands. The close sets `close_`, the next update's request makes the minimap current, the switch turns
the inventory application off, and `AppInventory::activeSet(false)` (`0x101F9ED0`) clears the looting (`+0x9C4`) and
nothing else. The player's use (behaviour `0x34`, `0x101049C0`) waits on its generic action `0x1000008`, a loop that only
the exit callback's use ends, so the kneel's end is the attack itself: the blow's paf starts the third-person hit
(behaviour 7), whose channels meet the use's, and the use is aborted (`loot_body_punched`). **If the blow never
lands the kneel never ends**, and while it lasts the backpack (Tab) doesn't start either (the closing Tab of the check below, 25 s into the kneel,
starts no `0x43`): no screen, no way out, health untouched. A holder that gives its slot back without hitting: killed after its prepare
began (the bat or a shot from the window of a second the screen's drop leaves, a burn, a trap, another zombie), its
prepare ended with the blow out of reach or a miss (`0x100B5620`, `0x100B8640`: the slot given back, the zombie goes on
to another prepare, which takes it again), or lost its target. Every one of these is in the DLL as in ours: this is the
exe's own soft lock (known bug 257), not a defect of the port's loot code, and nothing in the DLL times it out.

**Reproduced** (`tools/check_loot_slot_stall.py`, regress `loot_slot_stall`): the hanged corpse's head cut at 6 s, the
cold crawler woken (`--zapply Spawn_Mission_02CrawlerCold`), E at 6.9 s: the crawler's prepare takes the puncher slot at
8.18 s (`loot list: the player is PUNCHED`, `drc ... puncher 8AD01D7A/1189 alive 1`), its blow would land at 9.17 s
(the hit aborts the kneel at frame 551); `--zpaf` kills it at 8.3 s or 8.6 s and the kneel is still waiting at 34 s with
`looting 0`, `current 11`, `puncher -`, and the closing Tab does nothing (kill at 8.9 s or later: the blow lands first,
no stall). The check also holds the guard below.

**What was ruled out** (each traced in the DLL, then run): the open request is not lost to the world's pause (`0x102AEA00`
returns early only while `WOR_PauseIsActive(0, 0)`, which nothing sets in play) nor to `mayOpen` (`held` is true while
looting); the close in the first frame (the old text of 9) does not exist; the activation's `partsState` gate needs the
callback to have been enabled with the state 0 at its last update, and nothing changes the state between the begin and
the activation; the container is not gone (the reference resolves until the object is destroyed, and the hanged corpse
keeps its cadaver); a frame time sweep (about 220 headless runs: `--dt-jitter SEED,MIN,MAX`, 8 to 275 ms frames, 60/45/30/20 fps, E at
2.6 to 11 s, W held, mashed E, the head cut at 3 to 6 s or none, starts from 36 places around the cut corpse and 96
around the uncut one): every loot whose begin was accepted opened the screen and closed with Tab, with no zombie
attacking; the sectors keep the corpse active at the maintainer's spot (`--object-activity`);
the walk-in's teleport places the player at 1.0 m from the callback point (it can't produce the report's 0.5 to 0.65 m from the corpse, which
is a player placed there by something else, or a corpse that lay elsewhere).

**The guard** (a deviation, deviations.md 14, on by default in co-op builds including solo play): `ZD_LOOT_STALL_GUARD=1` makes `AppInventory::activeSet(false)`
close the container (`lootEndAs(true)`, `0x101FA320(0)` as it runs with the application on) when the application goes
off with the looting and its reference still set. The container's close then starts the exit callback's use (the
third-person `0x1000009`), the kneel ends a frame later with the screen gone, and the zombie's blow, if it comes, finds
a standing player. For body and water searches, BehaviourInteraction also ends the use after three seconds without a live loot
screen. Time spent in the inventory does not count. This covers a missing container or a screen that never opened.
Set `ZD_LOOT_STALL_GUARD=0` to reproduce the original stall. The retail check: whether the Wii U / PC game stalls the same way (a zombie that begins its attack while the
screen is open, then dies or misses).

**Diagnostics for a live stall** (`ZD_LOOT_TRACE=1`, [engine.md](../engine.md) debug variables): the lines now say who
holds the slots (`puncher <key>/<serial> alive 0|1 grabber ...` on every `drc ...` line, and a `drc the zombie that
holds the attack slot` line when the list closes), `inventory goes off while looting: ...` when the application goes off
with the container still open, and `custom camera: blocked ... action a -> b` when the loot camera swings. Run from a
terminal at the repo root, `ZD_LOOT_TRACE=1 engine/build/ZOMBI.app/Contents/MacOS/ZOMBI > ~/Desktop/loot-trace.txt`, play
to the stall, quit, send the file: the stall reads (1) `loot begin ACCEPTED`, `interaction 0x34 ENTER`, `loot
activation ... -> the container opens and the screen is asked` and `drc loot screen open request made`, then (2) either
`loot list: the player is PUNCHED` or `GRABBED` with the holder and its `alive` flag (the DLL's case), or `the
container is GONE`, or no `open request taken` at all (a lost request), and (3) `interaction 0x34 waiting` every half
second with `looting 0` and the `drc` line's `current 11`.

**Also fixed here**: `tools/check_hanged_loot.py` named the corpse's body by a constant (`Chav_Third_Z_F_Reg.obj`) that the
spawner's draw of the gamecode's random table stopped giving after the 2026-11-13 merges (it is `Chav_Third_Z_M_Fat.obj`
now), so `--opaf` found no target and the check failed with "the head was not cut" on main; it reads the body from a
probe run now.
