# Loot: containers, bodies and the GamePad's loot screen

What the player searches: the lockers, cupboards, boxes, suitcases and medical boxes the levels place,
the Safe House's chest, and the zombies' bodies. Each is a `rabbids::AI_InteractiveObjectCallback`
(an AI instance on the object); its use opens it and hands it to the GamePad's inventory
application (`rabbids::AppInventory`, docs/gameplay/inventory.md 9), whose screen lists its items
for the player to take. Traced from `Rabbids.win32.f.dll`; the addresses are the DLL's. Code:
`engine/src/gamecode/rabbids/gpe/loot/`, `gpe/ressource_spawner.*`, `bunny/bunny_actor_loot.cpp`,
`drc/app_inventory_loot.cpp`, `managers/drc_manager.cpp`.

Status: the containers, their open and close, the bodies' loot and the handover to the inventory
(L1); the third-person use (L4: behaviour `0x34`'s camera and the walk-in's teleport, which keep the
use going while the screen is open); the loot screen's list, take, side switch and the chest's
put-in (L2); the save's records and the chest's dialogues (L3, 4.1). Still to come: the screen's
texts (deviations.md T93).
The user's case runs: the Safe House badge locker opens on E, the screen lists the badge (render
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
  for the resources manager; else with `m_isRandomGenerated` each item is drawn: one step of the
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
actor at once with `m_Reach_Teleport` (at `m_Reach_Waypoint`'s frame, or the point less its height
facing against the direction). The exit (`0x100FA480`) asks the first person back and raises the
weapon.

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
begin (`0x10097C80`: the bag `0x214`, then each entry given and taken out), and the use is refused.

### 6.1 The items' drop

`rabbids::ItemsDropManager` (`MNG_ItemsDrop.obj` in `_kit_interne`; hash `0x7F91DAD7`, size `0x290`,
registration `0x102CB8F0`, constructor `0x102C99D0`, vtable `0x1034C8C8`;
`rabbids/managers/items_drop_manager.cpp`) puts random items into the zombies' bodies. Its reset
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

**The simulation** (`0x102CB020`, each update): a need with `m_SimulateProba`, its curve and
`m_NbZombies` fills `m_Probas` with that count's probabilities, then clears both (an editor's aid: the
data asks for none).

**The data** (`MNG_ItemsDrop.reflx`): the health's need 0.5 medicines and food, 0.3 ammunition, 0.1
throwing weapons, 0.1 traps; the ammunition's 0.15, 0.6, 0.1, 0.15; the undefined 0.25, 0.4, 0.15, 0.2
(the shooting weapons 0 in each); `m_NbMaxItemsbyZombie` 1 (the class's 2). `zd_player --drops` prints
the registrations, the decisions and the items given. Check: `zombie_items_drop`
(`tools/check_items_drop.py`: a bed save's seen types (1, 6, 101) continued in the Palace, whose seven
zombies register; at frame 359 the ammunition's need deals `101:2` to the special zombie and `101:6` to
another).

## 7. Checks

`zd_player --loot NAME` prints each container's state and the inventory's looting. The badge
locker: `zd_player <Data> --wog M01M02_SafeHouseRoomSASS --loot CasierHaut --interact --give-item 532,1
--teleport 0.5,4.318,-20.2,60.932,-90` with an input of 60 idle frames, 6 with E, 300 idle: its enter callback enabled once the
backpack is given; E starts behaviour `0x34`, the drawer opens (parts 1, then open), the inventory
loots it with the entry `523:1/1`; about a second later the first-person action ends, the drawer
closes and the looting ends (L4). The bodies: in `zombie_finish`'s level the corpses placed dead
apply their loot at once, the roaming zombie's stays off while it lives.
