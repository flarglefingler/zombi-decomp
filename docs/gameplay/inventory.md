# The inventory

Research for the player's inventory the original way: what it holds and where, how a level's start fills it (the new game, the rebirth), how a weapon is picked out of it and cycled with the wheel, how a shot and a reload count against it, how an item gets into it (the pickups, the scripts, the loot), the loot popup on the HUD's left, and the backpack the player opens with Tab (the weapon put away, the third-person kneel with the bag, the screen). The weapons themselves are [firearms.md](firearms.md) and [melee.md](melee.md); the save system and the game flow (missions, death and rebirth) are the game-flow spec's, and this one only says what the inventory reads and keeps of them. Sections:

1. Summary
2. The classes and their data
3. A level's start: the save's state loaded
4. The selection, the take-out and the wheel
5. What a shot and a reload count
6. Adding an item
7. The pickups
8. The loot popup
9. The backpack (Tab)
10. What the save keeps
11. Implementation plan
12. Retail checks and open questions

**Conventions** (as [firearms.md](firearms.md)): `0x10…` the DLL, others the exe; [V] read in code or data, [I] inferred. `PA+0x…` the player's actor (`rabbids::PlayableActor`), `Inv+0x…` its `rabbids::Inventory`, `App+0x…` the `rabbids::AppInventory` (the GamePad's inventory application, which holds the counts), `DRC+0x…` the `rabbids::DRCManager` (`Mng_DRC.obj`, the AI manager's `+0x5C`), `WE+0x…` a weapon (`rabbids::Weapon_Entity`), `PO+0x…` a `rabbids::PickableObject`. "The game flags" are the universe's `+0x10CC` flow's `+0x84`; its bit 6 is the versus and asymmetric modes', clear in the campaign, and every branch below is the campaign's.

## 1. Summary

- **Two objects hold the inventory.** `rabbids::Inventory` (`PlayerInventory.obj`'s copy, `PA+0xDB0`) knows the item types' pickups (112 {type, pickup prefab}) and keeps one live copy of a pickup per type it has held (its item instance: for a weapon, the weapon entity the player holds). **Every count lives in the GamePad's inventory application**, `rabbids::AppInventory` (`DRC_AppInventory.obj`, the DRC manager's application 12, `Inv+0x580`): 30 slots of {type, count, countMax} at `App+0x144`, the slots in use `App+0xD8` (30 by default, the save's `nb_slot`), the equipped slot `App+0x8EC` and the current type `App+0x8F0`. A weapon's slot counts the rounds in its clip (2).
- **A level's start loads the save's state** (the actor's init `0x100E2BD0` → `0x101BE380` → `0x101F9610`): the slots from the layout's items, the torch's battery from its item's count, then the current item taken out through behaviour `0x25`. A reborn survivor (`m_RebirthState`, its torches filled by `0x101BDDF0`) gets {503 the torch at **99**, **6 the bat**, **1 the Browning with 6**}, so the bat comes out and the pistol waits in its slot with 6 rounds (3).
- **The selection** (`0x100E6BE0`) takes the item's instance, makes its type current and **sets the clip from the slot's count**; the wheel (actions 23 and 30) runs behaviour `0x25`: down the previous gun, up the next melee weapon, from the equipped slot round the slots (4).
- **A shot takes one from the equipped slot** (`0x1024A2E0`), **the reserve is the slots' ammunition** (`0x1024A590` → `0x101F6CD0`, the first 12 slots without a backpack) and **the reload moves rounds from the ammunition stacks into the weapon's slot** (`0x1024A630` → `0x101F9240`): `PlayableActor::zd_Reserve` goes (5).
- **An item comes in** through `Inventory::Add` (`0x1024A110` / `0x1024A1C0` → `0x101F31E0`): a pickup, a script's `Exec_InventoryAddItem`, the loot. It fills the slots (`0x101F77A0`), makes the item's instance, **adds a line to the loot popup** (`0x1012D4C0`: `AddLogLootEvent`) and **takes a weapon out when nothing is equipped** (behaviour `0x25`) (6, 8).
- **A pickup** is a `rabbids::PickableObject` with an embedded `rabbids::InteractiveCallback` (`PO+0x1A8`, the prompt "PICK UP", E): before the use its begin check (`0x101697F0`) asks the inventory whether it fits, and when it doesn't shows `m_TextFull` ("INVENTORY IS FULL") for 1.5 s in place of the prompt; the use (`0x101698D0`) adds it, destroys the pickup, writes its save record, then runs the bound `m_PickedUpExecTriggers` at `+0x49C` (each 0x80 bytes through `0x102FE8D0`). The Safe House's four handgun ammunition boxes give 5 each (`PFB_Pick_Ammo_Handgun`, 20 a stack) (7).
- **The backpack** needs the backpack quest item (types 532–534, `DRC+0x6D9`): Tab (action 25) asks the DRC manager to open the inventory application (`0x102AE1D0` → `DRC+0x62B`); the player's behaviour `0x43` puts the weapon away, switches the camera to the third person, plays the third-person puppet's `BackPack_Search_Start` / `BackPack_Search` / `BackPack_Search_End` (330–332, the kneel) with `GPE_BackPack.obj` in its hand, and the inventory application drives `HUD_COMMANDER.feu` on FIRe's player 2 (the GamePad's screen) (9).

## 2. The classes and their data

### 2.1 `rabbids::Inventory` [V]

Hash `0xC8BAFFAE`, size `0x590`, registration `0x1024A8A0`, constructor `0x10249D80` (an `ai::Model`, not an Entity), vtable `0x10344B78`. The player's is `PlayerInventory.obj`'s AI (`PlayerInventory.reflx` `6D0025CE`), copied by the actor's init (`0x100E2BD0`: `m_BackPack_Inventory_Template` `PA+0x914`, duplicated when the actor is, `PA+0xDAC`, its instance `0x100D8D80` → `PA+0xDB0`).

| Field | Offset | What |
|---|---|---|
| `m_InventoryItemsTemplate` | `+0x30` | 112 × {`m_ItemType` +0, `m_ItemTemplate` +4: the pickup prefab}; `PlayerInventory.reflx` lists 67 (below), the rest type −1 |
| `m_InventoryItems` | `+0x570` (data `+0x574`, count `+0x578`, capacity `+0x57C`) | the item instances: {`m_ItemType` +0, `m_Item` +4: a reference to a live copy of the type's pickup prefab}; empty in the data |
| | `+0x580` | the inventory application (`0x1024A5F0`: the DRC manager's application 12, `0x102AAB80(0xC)`) |
| | `+0x584` | the GamePad's reload pick (firearms.md 6.2) |
| | `+0x58C` | the game player (`0x1024A5F0`; the add's `0x10199D90` and the save's `0x101BB530` need it) |

The templates (`m_ItemType` → pickup prefab, the first entry of a type wins in every lookup): 1 Handgun (`PFB_Pick_Weapon_Handgun`), 2 Shotgun, 3 Sniper, 4 Crossbow, 6 `PFB_Pick_Weapon_BaseballBat_0` (the cricket bat), 11 UMP45, 12 MP5, 13 Desert Eagle, 14 P226, 15 the double-barrelled shotgun, 16 Benelli M4, 17 Lee-Enfield, 18 Remington 770, 19 AK47, 20 SA80A2, 21 nailed bat, 22 shovel, 81 grenade, 82 molotov, 85 flare, 101 handgun ammunition (`PFB_Pick_Ammo_Handgun`), 102 shotgun, 103 sniper, 104 crossbow, 106 SMG, 107 assault rifle, 108 magnum, 109 carbine, 110 turret, 202 first-aid kit, 203 and 304 the small medikit, 204–208 food, 209 / 210 the power ups, 211–213 raven and rat food, 303 mine trap, 451–456 the weapon perks, **502 / 503 the torch (the flare's pickup)**, 504 lock pick kit, 505 the medicament, 507 auto-injector, 511 hammer, 516 lost mission items, 519 wood plank, 520 / 521 the Prepper pad (`GPE_DRC`), 522 USB key; types 7, 8, 83, 105, 302 have no prefab [V `inventory` dump of `6D0025CE`].

The instance of a type (`0x10249EC0(type, flag)`): already in the list, its index; else the first free entry (type −1) or a new one: the type's prefab (`0x1024A530`) duplicated (`OBJ_Duplicate`) and referenced. Before that lookup, type `0x209` (521, the workbench's Prepper Pad) calls the game player's `0x1019A820(2)` to set Pad level 2; type `0x208` (520) calls `0x1019A280(1)` to add one level, clamped to 0–5. `APPQuestItems::add` deliberately ignores `0x209` (`0x10210870`), so the item-instance branch is what enables the Pad. A pickup's **item instance** (`PO+0x4A8`, `0x10169600`) is made on demand from its `m_TemplateItem_Reference` (`OBJ_Duplicate`); for a weapon it's the `Weapon_Entity` the player holds (`0x100D9140` finds it on the object), its init filling the clip (firearms.md 2.2). The selection, the reserve and the counts reach the weapon through that chain [V `0x100E6BE0`, `0x10249EC0`, `0x10169600`].

### 2.2 `rabbids::AppInventory` [V]

Size `0xA10`, a `rabbids::DRCApplication` (constructor `0x101F2C60` over `0x101CE120`, vtables `0x1033C6A8` / `0x1033C754`), `DRC_AppInventory.obj` (`33004F28`, `DRC_AppInventory.reflx` `33004F2B`), the DRC manager's application type 12 (group 1). Its reset (vt+`0x14`, `0x101FF8C0`) empties everything:

| Field | Offset | Reset | What |
|---|---|---|---|
| slots | `+0x144`, 30 × `0x1C` | type −1, count 0, countMax 0 | {type +0, count +4, countMax +8, …+0x18 the slot's screen element}; a weapon's count is its clip's rounds, its countMax the clip's capacity |
| holsters | `*(+0x48C)`, `0x1C` each | (`+0x48C` → `+0x48C`'s own entries, 32 cleared at `+0x490`) | the versus mode's list; `m_NbHolster` |
| `m_NbSlot` | `+0xD8` | **30** | the slots in use: the save's `nb_slot` (`0x101F9610`), the backpack's size (`0x101F9E80`: `m_NbSlotLittleBackpack` 14, `_Medium` 16, `_Big` 20 for types 532 / 533 / 534) |
| `m_NbHolster` | `+0xDC` | **0** | nothing else writes it [V: no other store]: the holster paths are dead in the campaign |
| | `+0x138` | | empty slots (`0x101F91E0`, counted after every change) |
| hotkeys | `+0x894..+0x8A0`, `+0x8A4..`, `+0x8B4..` | −1, −1, 0 | the four quick slots (the save's `hotkeyAssignments`, 5 bits each; keys 1–4, the d-pad) |
| | `+0x8E8` | | the ammunition stack the transfer takes from (`0x101F6710`) |
| **equipped** | `+0x8EC` | −1 | the slot of the weapon in hand (`0x101FA450`, at the arming) |
| **current** | `+0x8F0`, `+0x8F4`, `+0x8F8` | −1, −1, 1 | the type picked, its slot (found on demand, `0x101F7030` → `0x101F6B20`), the search's direction |
| | `+0x90C` | 0 | the player's `Inventory` (`0x101F7F80`, `0x101F9610`) |
| | `+0x9C4` | 0 | [I] the screen open (`0x102AAC10`, `0x102ABDD0`) |
| **naked** | `+0x9DC` | 0 | `Exec_InventorySetNaked`; cleared with the bat and the torch given when a backpack item is added (`0x101F31E0`) |

`DRC+0x6D9` is **"has a backpack"** (`0x102AE950`): set when the quest items application (`DRC+0x284`, type 20) holds a backpack (532, 533 or 534 in its `+0xDC` list, `0x10210BE0`); `0x102AC010` is true with it (or in the versus modes). Without it the inventory works on its first 12 slots and Tab does nothing (9).

**Item types** [V `0x10053670`, `0x10053510`, `0x100E0630`, `0x101F8530`]: 0–`0x55` and `0x12E` / `0x12F` weapons (`0x100E0630`), of which 6, `0x15`, `0x16` the melee ones and `0x51`, `0x52`, `0x55`, `0x12E`, `0x12F` throwables counted per stack; 101–110 ammunition (weapon type → its ammunition, `0x10053670`: 1 and 14 → 101, 2 / 15 / 16 → 102, 3 / `0x54` → 103, 4 → 104, 10 → 110, 11 / 12 → 106, 13 → 108, 17 / 18 → 109, 19 / 20 → 107); 451–456 the perks; 502 / 503 the torch off / on, its count the battery; the quest items (`0x101F8530`: 451–456 aside, `0x1C3`–`0x1C8`, `0x1F8`–`0x218` but a few) go to the quest items application instead of a slot.

### 2.3 The DRC manager [V]

`rabbids::DRCManager` (hash `0x0931241A`, size `0x6E8`, registration `0x102AFF70`; `Mng_DRC.obj` `2CD000C0` in `_kit_interne`, the AI manager's `+0x5C`). `m_AvailableApplications` (`+0x40`: data `+0x44`, count `+0x48`, 0x10 each {`m_Object` +0, `m_Type` +8, `m_Group` +0xC}) lists 24: the inventory (12, group 1), the scanner (`APPAim`, 18), the quest items (20), the minimap (11), the macro map (24), the notebook (25), the workbench (26), … The application of a type: `0x102AAB80(type)` (the AI of the listed object), cached at `DRC+0x54 + type × 0x1C` (`0x102AABF0`). `m_useDRC` and `m_fullDRC` are 0 in the PC data. Its update and the application switching are the backpack's (9).

## 3. A level's start: the save's state loaded

### 3.1 Where [V]

The actor's init (`0x100E2BD0`), which the player's spawn runs:

```
Inv = the inventory template's copy (2.1); Inv 0x1024A5F0(player): Inv+0x58C = player, Inv+0x580 = the DRC manager's application 12
SetupPuppets when there's no puppet (0x100E47B0); the front kick (PA+0xE10/+0xE14/+0xE18)
0x101BE380: the save manager applies the current player state: the health, the kills, the play time, the character's look…,
    and when the actor has an Inventory, Inv 0x1024A7A0 → App 0x101F9610(the state's inventoryLayout +0xB90, its
    inventoryState.currentItem +0xBAC)   (the versus modes: +0x750 / +0x76C)
the Entity's placement (0x1025C850)
when the inventory has a Browning (0x1024A360(1)): behaviour 0x26 for it (0x100D85B0, 0x10105F60(1, 0)), whose enter makes 1
    the current type (0x1024A800(1, 1)) and, the pistol being the weapon in hand's slot, its HUD state (0x10051050)
```

`0x100E2BD0` is the actor's vt+`0x58` (it takes the placement's matrix), which the players list's `0x102DC6D0` runs when it places the player; until then `PA+0xDB0` is 0, so the GamePad applications whose readiness needs the actor's Inventory (the DRC manager's `0x102AB000`, the quest items' `0x10210C10`, the inventory's `0x101F7F80`) wait for the spawn and run **after the load**. That order sizes a reborn survivor's backpack: the load sets `nbSlot` to the rebirth state's 10, then the quest items' readiness restores the saved backpack (kept through the rebirth, 10) and `0x10211BA0` → `0x101F9E80` gives its 14 / 16 / 20. (Until 2026-10-15 the port made the Inventory when it created the actor, before the spawn, so the readiness ran first and the load's 10 stayed; deviations.md T71 (6).)

### 3.2 The load (`0x101F9610`) [V]

```
App+0x98 / +0xA0 / +0x90C: the game player, its pad, the Inventory (when not set)
layout without items: 0x101F7BF0 (the Inventory's instances' counts back into slots: none at a level's start)
else: nbSlot (+0xD8) = min(nb_slot, 30); the hotkeys from hotkeyAssignments (4 × 5 bits, 31 = −1)
      for slot i < the items' count: type, count; then
        the torch (502 / 503): countMax 99, count = min(count, 99); the actor's torch SetOn(type == 503) (0x100E2470), its
            battery (PA+0xEC0) = count, the GamePad's battery item (0x100E2650)
        an item without a prefab: count = min(count, countMax)
        a weapon: countMax = its instance's clip capacity (WE+0x4B0); count = it when negative or above
        anything else: countMax = the pickup's m_Pickable_CapacityMax when ammunition (101–110), or when not in 1..itself;
            count = countMax when negative or above
        the type's instance (Inv 0x10249EC0(type, 0))
current = currentItem when it's a weapon slot, else the first weapon slot (0x101F6910)
current < 30: behaviour 0x25 (mode 2, its type) started, unless the puppet's flag list 0x177C is live
otherwise: the first weapon slot's behaviour 0x25, the same way
the empty slots counted (0x101F91E0)
```

So the load is silent (no loot popup), and the weapon comes out through the same behaviour as the wheel's.

### 3.3 The states [V data: `rabbids_Universe.reflx` `2DD0068A`, `m_SaveManager[0]`]

- **The rebirth** (`m_RebirthState`, `0x101A03E0` → `0x101BB790`: the profile's state = it; firearms.md 2.3): `nb_slot` 10, `nb_holster` 6 (never read, 2.2), hotkeys all 31, items **[503 count 1 max 1, 6 count 1 max 1, 1 count 6 max −1]**, `currentItem` −1, health 100, `newCharacter` 1. Right after the copy (`0x101BAFB0`) `0x101BB790` calls **`0x101BDDF0`**: every item of the state's layout (`SM+0xB9C`, count `+0xBA0`, 0xC bytes each) that is a torch (`0x1F7` or `0x1F6`) gets count and countMax **99**; so the state saved and loaded is [503 count 99 max 99, …]. The load: the torch on with **a full battery (99)**, the bat in slot 1, the Browning in slot 2 with 6 of 13; −1 → the first weapon slot, slot 1: **the bat comes out**. Then behaviour `0x26` makes the pistol the current type. The tools' `--profile rebirth` fixture (deviations.md T71, T101) applies `0x101BDDF0` to the template the same way. (`0x101BDDF0` runs with the default profile's state too, bit 7's.)
- **The new game** (`m_DefaultProfile`): {10 slots, 6 holsters, [503 count 0]}, `currentItem` 0: no weapon, the torch on at 0, which M01's script refills (firearms.md 2.3).
- **Direct-start tools**: package 8 now supplies the universe's default profile even without `--profile`; its torch entry is type 503 with count 0, so the beam goes dark until M01's script refills it. `--profile rebirth` remains a test override (deviations.md T71).

## 4. The selection, the take-out and the wheel

### 4.1 The selection (`0x100E6BE0(type, dir)`) [V]

```
i = Inv 0x1024A360(type): the type's instance index (−1 none)
w = its pickup's (SCR_ObjRefResolve, 0x100D9000) item instance (0x10169600)'s Weapon_Entity (0x100D9140); t = type, or −1 without
Inv 0x1024A800(t, dir) → App 0x101FA470: current type +0x8F0 = t, its slot +0x8F4 = −1, +0x8F8 = dir
with w: unless the unlimited ammunition (off in retail) or an endless clip, WE+0x4B4 (the clip) = Inv 0x1024A570 → App
    0x101F7030: the current type's slot's count (+0x8F4 when it still holds the type, else 0x101F6B20(type, dir): from the
    equipped slot +0x8EC in the direction, skipping the duplicate throwable stacks 0x101F69E0; −1 not found)
    types 1..0x16: PA+0xDD0 = i, PA+0xDCC = w, the weapon's perks from the save (0x1019A240 → 0x10054460, 6 of them)
PA+0xDDC = i, PA+0xDD8 = w (the weapon selected, vt+0x1D4's second choice); the switch (0x100E6890, firearms.md 2.4)
```

The arming (the weapon's state 7, `0x10052CC0` …) makes the current slot the equipped one: `Inv 0x1024A7E0` → `App 0x101FA450(type)`: `+0x8EC` = `+0x8F4` when `+0x8F0` is the type [I: the arming's call site isn't traced; firearms.md 2.3 places it there].

### 4.2 Behaviour `0x25` (vtable `0x1031A938`, `0x14` bytes: `+8` aim afterwards, `+0xC` mode, `+0x10` type; priority 4, channels `0x11`, blocks `0x10`) [V]

```
make (0x100D8920; 0x1000E120): mode 0, type −1
enter 0x100F83A0: PA+0xDF8 = the weapon in use's WE+0x278; a type: the selection (0x100E6BE0(type, 1)); else mode 0:
    0x100E6B20 (the next melee weapon), mode 1: 0x100E6B80 (the previous gun); +8 = 0
update 0x10104290: done once the switch is over (0x100E6AC0: neither 49 nor 54 playing, 30 neither pending nor playing);
    with the aim wanted (0x100DC4B0) while 30 plays: +8 = 1, done; else running (aborted on abort)
stop 0x100F8F40: 1 with +8: the aim (0x32) started; 3 → 2
0x100E6B20 / 0x100E6B80: PA+0xDDC −1: the first weapon's index (0x1024A320), nothing without; then Inv 0x1024A3E0 /
    0x1024A4C0 → App 0x101F70A0 / 0x101F74B0: the type, then its instance's index; the selection with dir 1 / 0
App 0x101F70A0, the next melee weapon: nothing equipped: the first slot of 6, 0x15 or 0x16 among nbSlot + nbHolster; else from
    the equipped slot forward, wrapping, the first such slot (not the equipped one), the duplicate throwable stacks skipped
App 0x101F74B0, the previous gun: nothing equipped: the first non-melee weapon slot (0..0x56, 0x12E, 0x12F); else from the
    equipped slot backward, wrapping, the same
```

The wheel's input is firearms.md 2.4's (actions 23 and 30, their 0.3 s timers `PA+0xB88` / `PA+0xB90`, `CanDo(0x25)`): **wheel up (23): the next melee weapon; wheel down (30): the previous gun.** With the bat and the pistol: down the pistol, up the bat; with only the bat, up finds nothing (the equipped slot is skipped) and nothing happens.

The wheel reaches the actions through the exe's IO [V]: `Mng_Player`'s slots 106 / 107 (`MWUp` / `MWDn`) are the mouse masks 8 / 16 (DLL `0x10355000`), which IO reads off the wheel (`0x45F0F0`: 8 while this frame's move, DirectInput's `lZ` kept by the poll `0x45EEE0`, is up, 16 down; just pressed `0x45EF90` when it moved further that way than the last frame, just released `0x45F040` when it stopped). A notch is held one frame and changed on it, so it arms its timer once; the d-pad's up and down (the pad's groups 8 and 10) give the same actions.

```
the controller (0x100F1A90, after the push; not while action 5, the scope, is held):
    23 held and changed: PA+0xB88 = PA+0xB84 (m_SpoolableActions[1]'s delay, 0.3); else 30: PA+0xB90 = PA+0xB8C
    then, unless the inventory application's +0xA4 (a GamePad screen's), out of a crouch area (vt+0x134) and deep water
    (0x10273F60), with a timer running, CanDo(0x25, 0) and the puppet's flag list 0x177C not live: behaviour 0x25
    (mode 0 while +0xB88 runs, else mode 1) started resumable into a handle let go, that timer 0
the actor's update (0x100DB340, after the grab level): each running timer − dt, down to 0
```

### 4.3 Behaviour `0x26` (vtable `0x1031A8D0`) [V]

`0x100D85B0` makes it (`+8` 1, `+0xC` / `+0x10` −1); `0x10105F60(type, flag)` sets `+0xC` = type, `+0x10` = flag, `+8` = flag. Enter (`0x100F69E0`): for each of `+0xC`, `+0x10` that isn't −1, the type made current (`0x1024A800(type, 1)`) and, with its instance's weapon, `0x100E5740(type, 0, +8)`: the weapon in hand's slot's type being it, the weapon's HUD state (`0x10051050`); a gun (types 1–3, 10–20, `0x54`) stays; with `+8` the effects kit's sound `0x14`. Update `0x100FA8B0`: done once the switch is over. At a level's start (`0x100E2DB2`: pushed (1, 0), 2 for the Browning in the versus modes) it makes the Browning the current type, then type 0, since its second entry is the flag's 0 rather than −1: **the current type ends at 0 with no slot** (`0x1024A800(0, 1)`), which the next selection replaces [V `0x10105F60`, `0x100F69E0`].

## 5. What a shot and a reload count

- **The shot** (`WE 0x10058F90`, firearms.md 6.1): the clip − 1, and when it's its owner's weapon in use, `Inv 0x1024A2E0`: the equipped slot's count − 1 (when not 0); a throwable's stack emptied loses its hotkey (`0x101F9470`) [V].
- **The reserve** (`WE 0x100533F0` → `Inv 0x1024A590(WE+0x278)` → `App 0x101F6CD0(0x10053670(type))`): for ammunition types (101–110), with a backpack (`0x102AC010`) and not naked the sum of the counts of that type over the slots in use and the holsters; otherwise over **the first 12 slots** and the holsters; −1 for other types [V].
- **The transfer** (`WE 0x100560E0` → `Inv 0x1024A630(n)` → `App 0x101F9240(ammo type, n)`): the equipped slot's type's ammunition (`0x10053510`; nothing for a type without, e.g. none equipped), n rounds moved stack by stack from the ammunition (the first stack of the type in slot order, `0x101F6710`: among the slots in use and holsters with a backpack and dressed, the first 12 without; its search keeps the smallest count but stops at the first match) into the equipped slot's count; a stack emptied is cleared (type −1); then an emptied type's instance forgotten (`0x1024A6C0`) [V].

So a slot always follows its weapon's clip: the pistol holstered keeps its rounds in its slot, and the selection gives them back.

## 6. Adding an item

### 6.1 The entries [V]

- `Inv 0x1024A110(type, matrix, count, countMax, flag)` (the actor's pickup `0x100DC1D0`) and `0x1024A1C0(type, count, countMax, flag)` (the scripts, `Exec_InventoryAddItem` `0x10020C60`): countMax −1 or a weapon/ammunition type: the template's pickup's (a weapon's instance's clip capacity; else `m_Pickable_CapacityMax`); then `App 0x101F31E0(type, matrix, min(count, countMax), countMax)` and the type's instance (`0x10249EC0(type, flag)`).
- `Exec_InventoryAddItem` {`m_PlayerId`, `m_ItemType`, `m_Count`}: with the player's actor's Inventory, `0x1024A290(type, count)` (the fit, `App 0x101F8620`) then `0x1024A1C0(type, count, −1, 1)`.

### 6.2 The application's add (`0x101F31E0`) [V]

```
type −1 or 0x259: nothing
count > countMax: types 0x200: kept; above 0x56 or a throwable: count = countMax (a weapon keeps its rounds)
0x20B: the DRC manager's +0x6D4 = 5
naked, a quest item and a backpack (532–534): naked off, the bat (6, 1) and the torch (502, 99) added (0x101F76A0), 0x1019CB80
0x218: +0x9FC = 1
campaign: unless a map piece (0x218, 601..614): the loot popup's line (HUD 0x1012D4C0(text, 2, or 4 for a quest item, type, count))
not a quest item: App 0x101F77A0(type, count, countMax, 0, 1, matrix) — the slots (6.3), the rest dropped at the matrix;
    something added: the GamePad's notice (0x101CF150(1));
    a weapon (0x100E0630) with nothing equipped (+0x8EC −1) and the puppet's flag 0x177C not live: behaviour 0x25 (mode 2, type)
a quest item, not naked: the quest items application's add (0x10210870; a backpack: 0x10211BA0 sets nbSlot, 0x10211450),
    the GamePad's notice, an achievement for some, the screen's refresh
a backpack (not naked): 0x102DCA50(0), DRC 0x102AE950 (has a backpack)
the empty slots counted (0x101F91E0); ammunition of the weapon in hand's type: its HUD state (0x10053DB0)
```

### 6.3 The slots (`0x101F77A0(type, count, countMax, holsterFirst, flag, matrix)`) [V]

```
count < 0: 1; the torch: countMax 99, holster first; campaign ammunition (100..110): countMax = the pickup's m_Pickable_CapacityMax
holster first unless a backpack and not naked (0x102AC010): always without a backpack
holster first:   (1) the holsters' stacks of the type with room (0x101F4210: none, nbHolster 0)
                 (2) a new "holster" (0x101F6030): with no holsters, the first free slot among the first 12; a weapon with 0
                     rounds takes one too
                 (3) not naked: the slots' stacks of the type with room (0x101F42B0, among nbSlot), then (4) a new slot
                     among nbSlot (0x101F6140) — a weapon even with 0 rounds
backpack first: (1) the holsters' stacks; naked: (2) a new holster; else (3) the slots' stacks, (4) a new slot, then a new holster
the rest (count not placed): the item's instance made (0x10249EC0) when anything was placed or the count wasn't; left over:
    the matrix turned 30° about Z and the actor's vt+0x12C → 0x100DEC20(type, left, countMax, matrix): dropped at the feet
returns what was placed
```

So **without a backpack, a pickup takes a free slot among the first 12 before it tops up a stack**: 5 rounds of handgun ammunition with a stack of 9 in slot 2 and slot 3 free make a new stack of 5 in slot 3 [V: the order of `0x101F6030` and `0x101F42B0`]. The fit (`0x101F8620`) for ammunition: a free slot or a stack with room among the slots in use and holsters (not naked) or the first 12 (naked); otherwise a free slot; none: the GamePad's message `0x1A` and false.

## 7. The pickups

### 7.1 `rabbids::PickableObject` [V]

Hash `0xFBF0AB1A`, size `0x648`, registration `0x1016A100`, constructor `0x10168E60` (a `rabbids::Entity`, `0x1025AEA0`), vtable `0x103329A8` (its own: vt+`0x10` the reset `0x1016A0B0`, +`0x14` the init `0x10169EA0`, +`0x18` the start `0x10169E70`, +`0x48` `0x10169490`, +`0x50` `0x101693B0`, +`0xDC` `0x101694D0`, +`0xE4` the refresh `0x10169BB0`, +`0xE8` the destruction `0x10169B50`, +`0xEC` the use `0x101698D0`).

| Field | Offset | What |
|---|---|---|
| `m_PickUpCallback` | `+0x1A8` | a `rabbids::InteractiveCallback` (its prompt, its use) |
| `m_TextFull` | `+0x418` | the full message |
| `m_Save` | `+0x42C` | remembered by the save once picked (`0x101BE310` at the init: already picked → destroyed at the start) |
| `m_MustBeScannedToBePickable` | `+0x42D` | |
| `m_Pickable_InventoryType` | `+0x430` | the item type |
| `m_Pickable_CapacityCount` / `_CapacityMax` | `+0x434` / `+0x438` | how many it gives, a stack's size |
| `m_Pickable_FireFrameItem`, `m_Pickable_Text`, `m_Pickable_HealRatio` / `_HealProba` | `+0x43C`, `+0x440`, `+0x444` / `+0x448` | |
| `m_TemplateItem_Reference` | `+0x450` | the item's template (a weapon entity), its instance `+0x4A8` (`0x10169600`) |
| `m_Pickable_Offset`, `m_PickedUpExecTriggers` | `+0x458`, `+0x498` | the latter is bound on init and run after a successful pickup (`0x101698D0`) |

Values: `Pick_Ammo_Handgun.reflx` (`5AD03F81`): type 101, count **15**, max 20, `m_Save` 1; its callback: `m_Text` `InteractiveText.obj` entry 2 ("PICK UP"), `m_InteractionDuration` 0.5, `m_AllowedAngle` 30, `m_Range` 2.5, `m_PositionGlobal` (0, 0, 0.1). The Safe House's handgun ammunition (`SafeHouse_Common`) gives **5** a box: `PFB_Pick_Ammo_Handgun($DAD)_2` at (−10.25, 37.12, 50.35) in the subway, `_3` at (−46.11, −37.40, 63.88) upstairs, `_4` at (13.43, −12.30, 55.50) on the floor by a plank, `_5` at (−48.88, −11.41, 58.78) on the desk by the start [V data]. `Pick_Weapon_BaseballBat_1.reflx` (`88D003C4`): type 6, the entity `WPN_BaseballBat_Entity`.

**The level's pickups queue their spawns** [V `0x10169EA0`, `0x1025CAA0`, `0x102A71F0`]. A pickup is an Entity, and its init starts with the Entity's (`0x1025CAA0`), which takes an applied object out of the world and asks the entity manager for its spawn (`0x102A70E0`, [zombies.md](zombies.md) 3.2), in the level's init order with the doors'. The manager spends 5 a frame (2 a make, 1 a callback), so the spawners' zombies, which ask after the level's init, come later the more pickups the level has: the Safe House subway's 22 pickups put the first zombie (the hanging man, `zombie_spawn`) at frame 27 rather than 16, and every random draw after shifts with it (the zombies' looks). Since package 1 the class is registered (the inventory's item instances are its copies), so the engine's queue does the same.

### 7.2 Its life [V]

```
reset (vt+0x10, 0x1016A0B0): the Entity's; not picked (+0x641), +0x640 cleared; a copy (the object's vt+0x84: +0x18 & 0x10000000)
    never saved (m_Save 0)
init (vt+0x14, 0x10169EA0): the Entity's (its spawn queued, 7.1); the callback's object and AI modifier (0x1015E270) and its
    reset (vt+0x10), its use ending the interaction (+0x308, behaviour 0x35), its delegates: +0x330 the begin check
    (0x101697F0), +0x340 the use (0x102F643D → vt+0xEC); the callback's text copied (+0x628); the item instance released;
    the bat (type 6) with the players list: only the visual of the player's reward variant rendered (0x102DC9D0(1):
    Ubisoft's services; +0x63C); m_Save: picked already (the save, 0x101BE310) → +0x641; the highlight (0x10169690: the
    first visual's material animation instances, one per .mat entry, and their layers in groups 0x33 (+0x4B8 / +0x5A8)
    and 0x34 (+0x508 / +0x5D0); +0x620..+0x622 cleared)
start (vt+0x18, 0x10169E70): the Entity's; picked already: destroyed (vt+0xE8); else the highlight (0x10169C50): group 0x33's
    layers on (MATANIM_SetInt 0x10000001), 0x34's as they are
update (vt+0x48, 0x10169490): the Entity's; not picked: the callback's update (vt+0x48: its registration, the selection)
vt+0x50 (0x101693B0): the Entity's command resolved; not picked: the refresh (vt+0xE4, 0x10169BB0): the callback's base at
    the object's position (+0x3D0), enabled (+0x249) unless m_MustBeScannedToBePickable and its ScannerPickable's scan
    (+0xC8) isn't 2 or 5 (0x101E05B0), the highlight's group 0x34 on while the callback is offered (0x1015DAA0: a user and
    the HUD's active text empty, or its prompt shown); the bat: its reward variant switched when it changed
the begin check (0x101697F0): with a user whose actor's inventory has no room (PA 0x100DCF60 → Inv 0x1024A290(type,
    count)): m_TextFull (its rank −1: InteractiveText.obj's 0x24, "INVENTORY IS FULL") shown for 1.5 s in place of the
    prompt (0x1015DF70, the user set for it and cleared), no use
the use (vt+0xEC, 0x101698D0): the pickup's sound (its kit's item 1, +0x78); with the callback's user: map items
    (0x1C3..0x1C8) an objective's notice (0x102E1280(0x21)); the fit again: in the campaign the pickup (PA 0x100DC1D0 →
    Inv 0x1024A110(type, its matrix, count, max, 1): the loot line comes from the add, 6.2), destroyed (vt+0xE8: the game
    manager's 0x102893A0, the callback disabled and hidden, OBJ_DestroyRequest), m_Save remembered (0x101BFCA0), the
    picked triggers run (0x102FE8D0), with +0x640 the objectives' 0x102C4D80; true. (The versus modes: 0x100E1B10, and
    when it refuses, the loot line "INVENTORY IS FULL", text bank 8 entry 0x1AC.) No room or no user: the prompt hidden
    (the callback's vt+0x58(0)); false
```

So in the campaign a full inventory never reaches the use: the prompt turns into "INVENTORY IS FULL" for 1.5 s.

**The highlight** [V data]: a pickup's materials append the weapons' library `VFX_Weapons_Generic_Shaders.mat` (`06D1009A`) to their material animation instance (its layers: 14 / 15 the blood, 1 / 2 the rain, then **51 `_Pickable`**, **52 `_Highlighted`**, 53 `_ScanVisibility`, all inactive). Group 51 (`0x33`), on from the start until the pickup goes, is the idle shimmer: a SplashRabbids additive layer (blend 3, alpha 0.35, self-illumination 0.2) of `VFX_Gradient_Vrt_05_DA` scaled 0.3 and scrolling up 0.5 a second (and turning 0.7 rad/s) through `VFX_Distortion_TVGlitch_01_4x4_D`, refracting the scene behind by 0.03. Group 52 (`0x34`), on while the callback is offered (the prompt shown, or a user with the HUD's active text empty), is the grab highlight: `VFX_TEST_WhiteSquare_D`, additive white at alpha 0.1, self-illumination 1: the box turns pale. Group 53 (the scanner's) is never looked up (`0x10169690` keeps 0x33's and 0x34's only).

**In the engine** (deviations.md T73): a level object's visuals are the scene's static draws, which have no material animation instance; a level visual with an instance registered draws through the run-time items instead (the instance's active layers, `k3d::VisualModifier::zd_DrawnAsItem`), its scene draw hidden, and a destroyed level object's scene draws stay hidden (`wor::Objects::placements`). Renders `inventory_pickup_highlight` (the desk box offered: pale) and `inventory_pickup_gone` (the same view after E: gone).

## 8. The loot popup [V]

The HUD's loot log (`hud+0xA0` its lines {element, row, id, ratio, kind} of 0x14, count `+0xA4`; `+0xBC` the next id; `+0xC4` the timer; `+0xCC` shown; `+0xCE`; `+0xD0` the alpha), on FIRe's player 4 (HUD.feu's `MessageLoot`: `logLootAdder`, `logLootRemover`, `displaylogLoot`):

```
0x1012D4C0(text, kind, type, count)   (nothing with the flow's +0xF4)
    kind 8: level up; kind 10: replaces the line of kind 10 (RemoveLogLootEvent)
    a type: text = its name (0x10289010: the scanner application's, APPAim (DRC_AppScanner.obj, the DRC manager's 18):
        m_scannedItems {m_InventoryItemType, m_oasisRank} (0x101DACA0), else the scanner pickable type its
        m_matchupScannerInventory pairs it with (0x101D56A0) and that one's m_scannedEntities entry (0x101DB050); the rank
        in the players list's m_LocalizationMenuBank, file 0, sub-entry 0 (0x101DB0E0); "UNKNOWN SCANNED ITEM !!!"
        without; 0x1FB with the quest items' application holding it: file 1 entry 0x1A; types 133..135 first 0x102B1310)
    not shown yet: DisplayLogLootEvent("1")
    every line one row down (row + 1, ratio 0)
    AddLogLootEvent("logLootLine_<id>", "<kind>", text, "<count>", "<level up>") (0x1012D210: the count 1 for a level up)
    and its element (0x101252B0 "logLootLine_<id>", made and shown); the line {element, row 0, id, 0, kind} appended; the
    id + 1 (0 past 100); the timer 0, +0xCE 1, +0xD0 1, the container's (dps_logloot_container) alpha 1
the HUD's update (0x10130020): each line's element updated (vt+0x10) after the crosshairs; then, after the active text,
    while the timer ≥ 0: each line with row < 4: ratio + 0.1 (at most 1), the element's position (vt+4) (0, (row + ratio) ×
    50) and its frame round((row + ratio) × 0.25 × 45) (to send when it changed); at y 34, with +0xCE, DisplayLogLootEvent("2");
    row 4: RemoveLogLootEvent, the line dropped; the timer + dt; from 8 s, the container's alpha − 0.02 a frame and at 0
    the log emptied (0x1012E070: DisplayLogLootEvent("0"), every line removed)
```

The element's vt+`4` is its position (`0x10125500`, `hud_element.h`). **The "2" is never sent**: y steps by 5 from a whole row (the ratio by 0.1 in floats: 0.1, 0.2, …, 0.70000005), so it's never 34 (known-bugs.md). A new line slides from y 0 to 50 over 10 frames, the older ones one row further down; the fifth line pushes the first to row 4, which goes the next frame; 8 s after the last line the container fades over 50 frames and the log is emptied (`0x1012E070`: `DisplayLogLootEvent("0")`, each line's `RemoveLogLootEvent` from the last, its element deleted, the id 0, the timer −1, `+0xCC` and `+0xCE` cleared). The line's text is the item's name from the scanner application's list (101 "Handgun Ammo": "Handgun Ammo x5" on screen).

## 9. The backpack (Tab)

Traced so far; the package's own trace completes it. Four parts, in this order: the backpack item (9.1), Tab and the GamePad applications' switch (9.2), the player's behaviour `0x43` with the third-person kneel (9.3), the screen (9.4).

**9.1 The backpack item** (the quest items' application, `rabbids::APPQuestItems`, `DRC_AppQuestItems.obj`, the DRC manager's 20) [V]: its add (`0x10210870`, when its `+0x1A4` is set) of a backpack (0x214 little, 0x215 medium, 0x216 big) takes it only when it's bigger than the one held (`0x10210AD0` < `0x10210B00(type)`): its entry (`+0x178`, one of the 0x13 {type, count} at `+0xDC`) = {type, 1}, then `0x10211BA0`: the inventory application's slots in use (`0x101F9E80`: `+0xD8` = `m_NbSlotLittleBackpack` / `_Medium` / `_Big`, `App+0xE0` / `+0xE4` / `+0xE8`: 14, 16, 20), the players list's `0x102DCDC0(0, 1 or 2)` (−1 without one), the player's actor's `0x100E35F0`; and `0x10211450`: `initQuestItemEvent` on FIRe's player 2 (the backpack's "%d", 1 to 3, + 3 with the game player's `+1000`). Its test `0x10210BE0(type)`: the type among the 0x13 entries; its fit `0x10210D10`: fewer than 18 held (`+0x1A8`). **"Has a backpack"** (`DRC+0x6D9`, `0x102AE950`): the application holds 0x214, 0x215 or 0x216; set again after the inventory application's add (`0x101F3684`) and by `0x102ACE00`. With it the inventory application works backpack first over all its slots in use (`0x102AC010`, 6.3, 5). The application takes items only once ready (`+0x1A4`, cleared by its reset `0x102122A0`): its update (vt+`0x1C`, `0x10211C50`, which the DRC manager runs for its present applications, `0x102AD010`) asks vt+`0x80` (`0x10210C10`): the base's test (`0x101CF0B0`), the game player's actor with an inventory (`PA+0xDB0`) and **the HUD's GamePad part** (`hud+0xD8`, made by the HUD's init `0x1012F690` (`0x10128A30`, 0xEC bytes) when its `+0xDD` is set, which the game flow's set-up (`0x1019E370`) copies from the game players' `+0x25`; a game player takes its `+0x25` with its device from the players list's pending entries, `+0x10EC`, when it's made, `0x102D92C0` [V]; on PC the game flow's start of a session queues player 0's, with the flag 1 (`0x1019CDE0` → `0x102DC630(0, pad, 1, 1)` [V], mirrored since the flow's package 3), so `+0xDD` is set); then `initQuestItemEvent`, `0x102110E0(1)`, the save's quest items (`0x101BE550`), `0x102119D0`, the slots (`0x10211BA0`) and its elements shown. So on PC too the GamePad's HUD part exists (it hosts `HUD_COMMANDER` on FIRe's player 2), and the backpack's package starts there.

**What makes it run** [V]: the applications' objects aren't applied (their control flags `0xC51`, without the apply bit 4): the DRC manager drives them. Its init (vt+`0x48`, `0x102AB360`, from the AI manager's init `0x10284DB0`, which runs every manager's vt+`0x48`) sets each listed application's manager (`+0x94`) and fills its table (`+0x54`, 0x21 entries of 0x1C: the instance, present, `m_Group`, a name, `m_Type`, a group-1 index) by type (`0x102AA660`, in the order 11, 17, 16, 21, 22, 31, 26, 28, 29, 30, 10, 24, 25, 27, 19, 32, then 12, 7, 18, 20, 23); `0x102AABF0(type)` reads it, `+0x284` is the quest items'. Its update (vt+`0x4C`, `0x102ACE00`, from the AI manager's update after the sound manager's) waits for its readiness (`0x102AB000`: one game player, its actor with an inventory, the HUD's GamePad part, its controller; then the current application none, the asked one 12), then runs the backpack (`0x102AE950`), the Prepper pad (`+0x6DA`, `0x102AE9B0`: the quest items hold 0x208 or 0x209), the screens' requests (`0x102AEA00`), the call buttons (`0x102AE350`), the switch (`0x102AD010`), `0x102AD320`, the jamming (`0x102AE7A0`), the tutorials' states (`0x102AE110`) and Tab (`0x102AE1D0`). The inventory application's readiness (`0x101F7F80`) wants the same and its puppet, and makes its screen's elements once.

**Mirrored** (4a, `rabbids/drc/drc_application.cpp`, `rabbids/drc/app_quest_items.cpp`, `rabbids/managers/drc_manager.cpp`, `rabbids/hud/hud_drc.cpp`; deviations.md T77): `rabbids::DRCApplication` (`0xFB2A1704`, the base, general for every application: its vtable 0x10339450's slots with their base bodies, its manager, on state, readiness, phases, the manager's part `0x101CF790`), `rabbids::APPQuestItems` (its entries, readiness, add, counts, fit, the backpack and the slots in use), the HUD's GamePad part (its elements), the DRC manager's table, readiness, backpack, Prepper pad and switch, the inventory application's quest branch (its add `0x101F31E0` into the quest items' application, `countOf` `0x101F6E30` from it, the fit `0x101F8620`, the slots in use `0x101F9E80`, the letter's timer counted down by its update). Check: `inventory_quest_items` (no profile, `--seq`, mission 1's objective 1 activated by `--mission`: the Prepper pad, 520, given on frame 30 completes the objective (the mission manager's item count, `0x102E8240`) and fires `SEQ_Default_TUTO_PrepperPad` on frame 32; the little backpack, 532, on frame 60 takes the slots in use to 14 with "has a backpack"; 3 handgun rounds on frame 90 go onto slot 0's stack of 15, backpack first, where without a backpack they take a new slot).

**9.2 Tab and the switch** [V]:

- **Tab** is action 25 (`Inventory`, mask `0x2000000`, condition `+0x90`). The DRC manager's input (`0x102AE1D0`) with `DRC+0x6D9`: player 0's actor (`0x102DB320(0)` → vt+`0x12C`) must allow it (vt+`0xCC`); through the game player's input (`DRC+0x5BC` → `+0x34`, its pad not −1, the game flow's sequence check `0x10288D60`): action 5 (the scope) held: nothing; else action 25 held and changed (vt+`0x1C`, vt+`0x20`) → `DRC+0x62B` = 1 (open the inventory).
- **The DRC manager's update** (`0x102AEA00`) turns `+0x62B` into the current application (`+0x658` = `+0x650`, 12) and its screen state; `0x102ABDD0` (the inventory shown: the current application 12 with its `+0x9C4` clear, or `+0x62B` / `+0x62A` with `+0x650` 12) is what the player's behaviour waits on.
- **The switch** (`0x102AD010`, from the update): the other active applications switched off (vt+`0x70(0)`), the current one on (vt+`0x70(1)`), and for an application of group 1 (the inventory's) `0x102AC4F0`: the player's actor's vt+`0x12C(4, 0, 0, −1, 0)`, its effects kit's sound 9 at the object `0x100DF330(4)`, then (unless application 0x18 with `+0x6C1`) **behaviour `0x43`** (`0x102A9C40`: the table's, else a new one with vtable `0x1031A55C`) started directly (`CanDo(0x43, 1)`, `0x10253F60`) into `DRC+0x66C`; when `0x43` already runs, its `0x10105E30`. Every active application's update (vt+`0x1C` with the frame's time, after `0x101CF790`).
**The PC's keys and the controller's sets** [V]: the controller has four action sets (`+0x250`: 0 the gameplay's, 1 the menus', 3 the GamePad applications'; `0x10196A90` sets it, `0x1000A7B0` tells whether an action's group is the current set, an action of `0x1xx` being of group 1). Tab's slot drives action 25 (group 0) and `0x11A` (group 1), Q's `0x119`. The base's on and off (`0x101CF350`) set 3 on, 0 off (but for the minimap, 19, 7 and 18); the manager's part of the update (`0x101CF790`) sets 1 and the GamePad's screen on (the game player's `+0x26`, `0x1019A8E0(1)`) once a group-1 application has been on for a second (before that, and for the minimap, 19, 7, 18, the screen off). (The sniper, 7, selects set 1 itself at its opening and 0 at its closing, [firearms.md](firearms.md) 8.8.) So Tab opens the inventory in the gameplay's set, and in the menus' set, a second later, Tab or Q (`0x10007220(0x11A / 0x119, 1)`) or Escape closes it (`0x102AD320` → `0x102AA5F0`), as does a fall (the actor's fall reference 5 cm or more above its object). The applications open only with the Prepper pad's level not 0 (the game player's `+0x45C`, `0x102AA510`; 0 in a new game until M01's `LD_MissionObj_SEQ_M01` sequence 4 or 5 runs `ExecDRCUpgrade` with 2 once the pad is held), behaviour `0x43` allowed (`CanDo(0x43, 0)`), the crouch (`0x46`) not running, not in water deeper than 1 m and not naked (`0x102AA490`). The inventory application's on and off (`0x101F9ED0`) post its events (`+0x6E0`'s `0x800` entering, `0x1000` exiting, seen a frame later as `0x200` / `0x400`, which `Test_EnterInventory` / `Test_ExitInventory` read), set the actor's weapon flag 2 on, clear it off, and off with nothing equipped start behaviour `0x25` (mode 0).

**The mouse held or let go** [V]: the keyboard input (`DAT_1035C184`, made by `0x10001250` with its `+0x428` set) holds the system cursor at the centre of the game's window: every update of the player controller (`0x100F4380`) first runs `0x10004500`, which with `+0x428` and the game's window the active one (GetActiveWindow against lynutils::DisplayInterface vt+`0x44`) puts the cursor at its window rectangle's centre (SetCursorPos). The DRC manager's readiness sets `+0x428` (`0x102AB000`, `0x100044E0(1)`); each application's on and off (the base's `0x101CF350`, all but the minimap 11, `0x13`, the sniper 7 and the scanner 18) flips it (`0x100044E0(!0x10001BA0())`). So opening the backpack lets the mouse go, closing it holds it again; while the world is paused the controller doesn't update and nothing holds it. Mirrored (`PlayerManager::zd_MouseHeld`, `zd_MouseRecentre`; the SetCursorPos through `io::Interface::zd_CursorCentre`, deviations.md T155, which the viewer turns into its capture, T126). Check: `inventory_mouse_hold` (`--mouse`: held and centred from the start, let go on frame 203 with the inventory's opening, held and centred again on 354 with its closing, not centred through the pause from 504, centred again after it).

**Mirrored** (4b, `managers/drc_manager.cpp`, `drc/app_inventory.cpp`, `player/player_manager.cpp`, `behaviours/player/behaviour_backpack.cpp`; deviations.md T78): the requests (`0x102AEA00`'s campaign part), the switch's start of behaviour `0x43` with the manager's sound 9 at the camera (`0x102AC4F0`), the close by the keys and the fall (`0x102AD320`'s), Tab (`0x102AE1D0`), the events, the inventory application's on and off, the base's action sets and GamePad screen flag, the controller's sets in the player manager (its gameplay actions count only in set 0, its group-1 actions are kept), the Prepper pad's level (`ExecDRCUpgrade`, `0x1019A820`, the quest items' `0x10211820`), and behaviour `0x43` (9.3) as far as the first-person puppet goes. Check: `inventory_backpack` (`--profile rebirth`, the pad on frame 30, the little backpack on 40, `--drc --anim`): the level 2 on frame 93 (sequence 5); Tab on frame 201 opens the inventory on 203 (current 12, set 3, behaviour `0x43`, the entering event), the weapon's 49 `TakeIn`, then 330, 331; on frame 263 the set 1 and the screen on; Tab on frame 352 closes it (current 11, set 0, the exiting event), 332, behaviour `0x43` done on frame 398, the weapon's 30 `TakeOut`.

**9.3 The player's behaviour `0x43`** (vtable `0x1031A55C`; enter `0x100F6CC0`, update `0x100FADD0`, exit `0x100F8E00`; table: priority 4, channels `0x31`, blocks `0x32`) [V]:

```
enter: the weapon lowered (0x100E5A40(1)); +0xC, +0x10 = none
update: no DRC manager: failed
  0: once lowered (0x100E6D30): the camera's third person (0x10193610 with 0x100F5290's parameters: the actor's object), its
     limits (−1, 1, −1, 1) at +0x154; 330 BackPack_Search_Start; 1
     the inventory no longer shown (0x102ABDD0): 4
  1: the third-person puppet's (vt+0x94(2)) bag: the puppet's backpack object (vt+0x1B8: m_BackpackTemplate's copy,
     GPE_BackPack.obj) shown and linked to bone 0x9BD6CFAB, the Shape_Manager's region 8 off; the screen closed: 332 from
     where 330 is, 3; 330 done: 331 BackPack_Search (loops), 2
  2: the screen closed: 332 BackPack_Search_End, the camera's +0x1ED 0, 3
  3: 332 past 0.7: the camera back to the first person (0x101935F0(0)), the bag hidden and unlinked, region 8 on; 4
  4: done once the camera's blend is over (+0x38 == 0)
exit: the bag hidden and unlinked; aborted: the DRC manager's close (0x102ACC00); the weapon raised (0x100E5870(1)); the
    camera's first person; not aborted: the puppet looks along its object's sight
```

**The kneel is the third-person puppet's.** The first-person kit's 330–332 are `FPS_ACT_W00_WaitInteraction`; `HumanThirdActionKit.ack` (`A8D0007D`) has `MC1_ACT_W00_Bag_Bg` / `_Cy` / `_End`. The survivor's first-person puppet has no slave (`m_SlavePuppetTemplate` 0) but a `m_BackpackTemplate` (`GPE_BackPack.obj`); the third-person puppet is made by SetupPuppets (`0x100E47B0`) when the views manager's cameras (`0x102DF700`) ask for the third person (a view whose camera mode isn't the first person's): the characters manager's third-person survivor (`0x102DB3C0` → `0x102BC930(…, 2)`) [V, the switch's details for the package]. Mirrored (a4b, [player.md](../player.md), The swap): from Tab, the camera's custom third person makes the actor's puppet the third person's, which plays the kneel's 330–332 (`inventory_backpack`); the custom camera's view (a5: `GPE_Camera.obj`'s `CAM_GPE_Inventory_1`..`4`, the one picked whose view of the puppet is clear; [../player.md](../player.md) Camera), the bag (a6: the third-person puppet's `GPE_BackPack.obj` copy shown and linked to its bone `0x9BD6CFAB` from state 1, the outfit's backpack part off; hidden, unlinked and the part back at 332 past 0.7, or at the exit; `rabbids/behaviours/player/behaviour_backpack.cpp`). Render `inventory_backpack_open`: the screen over the kneel.

**9.4 The screen on PC** is `HUD_COMMANDER.feu` (`5AD02BAB`) on FIRe's player 2: its classes `hud.commander.Loot`, `hud.shared.AllItems` (`AddBagItemEvent`, `RemoveBagItemEvent`), the quick slots (`setQuickSlotEvent`, `displayQuickslotsEvent`), `displayItemInfoEvent`, `setSlotPositionEvent`; the application's elements (`0x101F7F80`: the 30 slots' `bag_<n>` elements with `bagContent_`, `bagCount_`, `bagMax_`, `bagSelection_` and `AddBagItemEvent`, 32 `Loot<n>`, `dps_dragNdrop`, `dps_background_inventory`, `dps_trash`, `dps_inventory_empty_slots_number`, `dps_inventory_lootable_obj_txt`, `dps_lootable_backpack_title`, `dps_inv_loot_type`, `dps_inventory_backpack_type`, `dps_scrollbar`, `dps_loot_bottom_tab`, `dps_loot_top_tab`) and the DRC manager's (`dps_application_backpack`, `dps_application_backpack_all_items`, …). Player 2's screen is 2 (the `.fir`'s `m_viewportIndex`, the player's `+0x16`; on PC nothing changes it), and it shows in **the views manager's view 2**, below.

**How PC shows it** [V, 2026-10-15; the exe's display entries and the minimap's camera]: FIRe draws a player during a display entry's render when its screen equals the entry's index (`0x628900` → `0x480620`, −1 every entry). The entries come from the CAM views: `0x63BD40` goes over views 0..3, skips a view with flag `0x80`, and makes one with index `+0xC` = the view's; a view with `0x800` or `0x1000` renders into `RenderTargetID_DRCBuffer`, which on PC is 16×16 (`0x4ED980`) and is never shown (no PC path composes it on the TV). `0x480830` renders the entries in order, so a later view draws over view 0. **The GamePad's main view, view 2, gets a camera only from the minimap**: the minimap application (`rabbids::MiniMap`, application 11, the one the DRC manager turns on when nothing else is current) puts its own `CAM_BaseCamera` (`DRC_AppMiniMap.obj`'s second AI, `DRC_AppMiniMap_0.reflx`: `m_DisplayTarget` 1, `m_cameraContext` 2) in the game player's camera slot 1 at its start (vt+`0x18`, `0x101EDC20`) and at every on (vt+`0x70`, `0x101EBEF0`: the slot's camera kept at `+0x1E0` first; its off gives a kept one back and otherwise leaves its own). The layout (`0x102DFD80` → `0x102DFBE0`) puts that context-2 camera on screen 1: view 2, with the picture in picture (view 1) and the second view (view 3). While the game player's GamePad screen is off (`+0x26`) they're mode 0 (`0x80`: not shown). When `0x101CF790` turns `+0x26` on (`0x1019A8E0`, the backpack's first second over: Tab on frame 201, the application on at 203, **the screen on at 263**, after the kneel's start), the layout runs again: the main view's scale `+0x38` becomes 854/1280 (`0x102DFD80`), so `0x102DF7A0` (no GamePad pad on PC: io vt+`0x18` −1) gives view 2 the centred rectangle (0.1664, 0.1664, 0.6672, 0.6672) and mode 1, whose flags (`0x102E0040` with the manager's `+0x8C & 6` = 2 and no GamePad pad: `CAM_ViewFlagsSet(2, 0, 0x880)`) show it on the TV and whose masks (−1, −1) let no 3D item in (`0x47D820`): a 2D display of the FIRe players of screen 2 (1, 2 and 5). View 3 (the whole window, mode 1 with the HUD's gauges) is the same for STR's viewport 3, where the controller's pointer draws. The FIRe display is the window's size (`0x4C1620`) and the entry's projection (`0x4C0800`) puts a display pixel *p* at the rectangle's left + *p* × its width / the window's, scissored to it (`0x48CDA0`: each edge round(size × r + 0.5)): at 1280×720 HUD_COMMANDER's 854×480 stage shows **1:1 at (214, 120)**, not stretched over the window. The close request (Tab, Q, Esc, a fall; `0x102AA5F0`) and the switch clear `+0x26` (`0x1019A8E0(0)`), and the views go back to mode 0. **Mirrored**: the minimap's camera part in the DRC manager's minimap stand-in (`managers/drc_manager_minimap.cpp`; its start, its camera's placement and the rest of the minimap aren't, T77), the minimap's object loaded with the kit's (T10); the viewer draws each later view the TV shows (`viewer.cpp` `pcPlayerDisplays`) in its rectangle with its FIRe players (`render/metal/fire.mm`) and its STR viewport (`str.mm`), after view 0's HUD and text, where it had drawn player 2 over the whole window from the application's opening. zd_player `--displays` prints the views the TV shows. Check: `inventory_backpack_displays` (view 2 at (0.1664, 0.1664, 0.6672, 0.6672) and view 3 from frame 263 to 352); renders `inventory_backpack_open`, `inventory_screen_quickslot`, `inventory_screen_drop` (the screen centred at 2/3).

*Traced so far (4d):* the DLL's views manager (`DAT_10395FE4`, constructor `0x102DF130`) has four views (`+0x6C` .. `+0x78`, each {index 0..3, its screen, its camera, its game player, its mode}); the game player's cameras' screen (`+0x24`) picks them (`0x102DFBE0`): 0 view 0; 1 views 2 (the main), 1 and 3; 2 view 2 when the game player has its GamePad flag (`+0x25`). Each view's display mode (`0x102E0040`: the exe's `lynutils::DisplayInterface` vt+`0x18` on the view's `+0x16C` flags with `1 << index`, `CAM_ViewFlagsSet` 0x80 / 0x800 / 0x880 by the manager's `+0x8C`) follows the game player's GamePad screen flag (`+0x26`, `0x1019A370`): with it the main view's mode is 1, view 1's 5 (with the game manager's `0x10288C10`) and view 3's 1. The rects (`0x102DF440`, at each change of `+0x26`): the main views full, view 1 a picture in picture at (0.68, 0.68), 0.28 wide. In the exe a render display whose flags have `0xC0` renders into `RenderTargetID_DRCBuffer` (`0x4772B0`, the post-process's source then, `0x4B8BE0`, and its output `0x5A2DE0(flags >> 6 & 3 − 1)`), and FIRe draws a player during a display's render when its screen is that display's (`0x62A9A0` → `0x628900` → `0x480620`: `[render +0x12FC] + 0xC`). The later PC composition check found that FIRe player 2 overlays the TV view while the inventory application is open; the renderer's exact display-2 route remains [I] (T81).

*Since mirrored* (2026-10-08): the views manager itself, rabbids::ViewportManager ([player.md](../player.md), Camera, The views); on PC the inventory moves no view; the renderer composes FIRe player 2 over the view as traced for the PC display path (deviations.md T81). From the above, the starting points: the views manager's assignment `0x102DFBE0` (by the cameras' `+0x24`) and layout `0x102DF440` (by the game player's `+0x26`; view 1 the picture in picture); the display modes `0x102E0040`, whose tail, with the manager's `+0x8C & 6`, gives `CAM_ViewFlagsSet` (202, `[0x1035C308] + 0x328`) on the view index the pairs (0x800, 0x80) when the exe's interface `DAT_1035C2FC` vt+`0x18` returns ≥ 0, (0, 0x880) otherwise, and (0x80, 0x800) without `+0x8C & 6`, ORs `1 << index` (& 0xF) into the mask it hands `DAT_10397C8C`'s display call, and adds 0x10000 / 0x20000 by the game manager's (`DAT_1038D7B4 + 0x44`) `0x10288CB0` / `0x10288C60`; in the exe `0x4772B0` (`RenderTargetID_DRCBuffer` for a display with flags `0xC0`), the render loop over the display entries `0x480830`, and FIRe's per-display players (`0x62A9A0` → `0x628900` → `0x480620`). For display 1 (the scope's): the cameras' screen 1 picks views 2, 1 and 3 (`0x102DFBE0`), view 1 is the picture in picture (`0x102DF440`) and its mode is 5 under the GamePad flag; which display each view renders to was open at that audit stage. Retail on PC (the user's observation, the Remington 770's scope): the zoomed view full screen with the scope's vignette, lines and centre chevron, the TV HUD on top, no x2 / x4 buttons: the GamePad's displays drawn over the main view. The backpack screen's renders now exercise that composition.

*The screen's model* [V]: the application's readiness (`0x101F7F80`) makes, once, a bag item per slot (`0x10129C90`: `AddBagItemEvent("bag_<n>", "bagContent_<n>", "bagCount_<n>", "bagMax_<n>", "bagSelection_<n>", "0")` on player 2, then the item, 0x94 bytes, `0x101259B0`: the slot's clip with its content (the item's icon frame, `0x10125D40`), count, maximum and selection parts), one per loot entry (`Loot<n>`, hidden) and the dragged item (`dps_dragNdrop`), waits 10 more calls, then makes the movie's other elements and is ready (the letter's timer 0). Its update (`0x101FFB30`) lays the slots out in two rows of the slot size (`0x101FCC40`) and sends their state every frame (`0x101F4790`): `setSlotPositionEvent("0")`; while the application is on or asked for (`0x102ABF60`), each slot in use shown with its item's icon, frame 2, its place (((x + 0.329) − 0.0088) × 684, ((0.4 + y) − 0.0088) × 384) and size (0.0995 × 684), its selection on the selected slot (`+0x878`; the application's notice 8 the first time), its count and maximum by type (a gun: its rounds and its ammunition's count, green when full, red when empty; ammunition: the count, green when full; a torch: its battery over 99, orange or red by the actor's `m_flashLight_BatterieMinToOrange` / `…MinToBlink`; another item with a maximum above 1: count and maximum), hidden otherwise; the quick slots' `setQuickSlotEvent("bag_<n>", 24 / 25 / 35 / 36)` when a hotkey changes ("10" clears an old one); the loot entries and the dragged item hidden; the trash hidden; the DRC manager's `dps_application_backpack` shown, at (0, 0), its frame 3, the backpack type's frame by the backpack (11 big, 10 medium, 1 little). The application's notices are its manager's sounds (`0x101CF150`: the manager's sound helper's item at the game player's camera; the inventory's add plays 1, a refused add 0x1A). The DRC manager makes its own elements at its init (`dps_application_backpack`, `…_all_items`, `dps_quest_items`, …, `0x102AB360`) and shows the current application's (`0x102AF880`). On PC the controller's touch is never pressed (`0x10196270` runs for the GamePad's device type only): no drag and drop (`0x101FD700`), no touch zones (`0x101F39A0`); the screen's keys (`0x101FA990`) are read in the menus' action set: the selection by the stick action `0x110`, 1–4 (`0x115`–`0x118`) the quick slots, R (`0x101`) drops the selected item, E (`0x103`) uses or takes it out, T (`0x106`) and the item's information (`displayItemInfoEvent`).

**Mirrored** (4d's first part, `drc/app_inventory_screen.cpp`, `hud/hud_bag_item.cpp`, `managers/drc_manager.cpp`; T77): the elements, the layout, the slots' state and the quick slots' events, the backpack's elements, the notices; the engine's `MTH_FloatBlend` (744). Check: `inventory_backpack` with `--hud` (`zd_player --hud` prints an event to a GamePad movie only when it differs from that event's last to that player). The PC viewer now composes FIRe player 2 over the view (above).

*The screen's keys* [V] (`0x101FA990`, each update with a controller; the controller's tests inline: the pad's slot, the game flow's sequence check `0x10288D60`, the set's mask, the action's group being the set, the binding's held vt+`0x1C` and changed vt+`0x20`). While the application is on (the menus' set 1):
- **The selection** (`+0x878`): the stick action `0x110`, whose binding is the Xbox table's group 17, the left stick with the menus' keys over it (`0x10004EA0` → `0x10004860` in set 1: `0x111` up W, `0x112` down S, `0x114` right D, `0x113` left A); past 0.8 long and with the timer (`+0x87C`, blended toward 50 by 3 × dt each update, `MTH_FloatBlend`) past 20: a column right or left (x past ±0.7: ±2), else the top row from the bottom one (y past 0.7 on an odd slot: −1) or the bottom from the top (y past −0.7 on an even one: +1); kept within the slots in use (−2 past the last, +2 below 0), the timer back to 0. So a held key moves once, then every 11 updates or so.
- **The quick slots** (for a weapon, 0..`0x55`, `0x12E`, `0x12F`, or a medicine, `0x101F8960`: `0xC9`..`0xD0`, `0xD3`..`0xD5`): 1 and 2 (`0x115`, `0x116`) make the selected slot quick slot 1 / 2, no other quick slot keeping it, and the slot it held blinks (`+0x8C4`) for the controller's vt+`0xA8` (`0x10005740`: 0.35 s), after which its icon is cleared (`setQuickSlotEvent("bag_<n>", "10")`); 3 and 4 (`0x117`, `0x118`) make it quick slot 3 / 4 and give a blinking slot back to quick slot 1 / 2: the GamePad's double presses (d-pad left twice, right twice, groups 24 and 23) start with a single one, which this undoes. On PC each key's first test (its binding's vt+`0x8` / vt+`0x10`) is false (`0x100051A0`, `0x1006DA10` for the keys' and the buttons' bindings); the second, held and changed, runs.
- **R** (`0x101`, the selected slot not empty) drops it: refused with the notice 6 for the bat (6), the pistol (1), the torches, the quest items (`0x101F8530`), a letter of Dee or a map piece (`0x218`, `0x259`..`0x266`) and the equipped slot; else the playable actor's `0x100DEA90(type, count, −1)` (its pickup made at the feet: `0x100DECD0`, from the puppet's DYN position a ray 2 m along its object's axis turned by 45° and by a random angle, `OBJ_DuplicatePosSet` where it hits), the instance forgotten when the type's count (`0x101F6E30`) is below 1 — read before the slot is emptied, so only an empty stack's type goes —, the slot emptied, the notice 2, the first quick slot holding it cleared.
- **E** (`0x103`, not looting): a weapon taken out (`0x101F8B30(selection, 1)`, below); another item: a medicine below full health (`0x101F8B30(selection, 0)`).
- **The information**: every update, `displayItemInfoEvent("1", icon, title, description, a, b, "PLACEHOLDER EXTRA")` on player 2 (`0x101F5F60`): the selected type's first `m_OasisItemInfos` entry (`+0x11C`, `rabbids::AppInventory::Oasis` {`m_Item`, `m_Title`, `m_Description`}, 84 in the data; `0x101F6FC0`), its texts from the application's own object's text file 1, sub-entry 0 (`0x10010D10`), its icon rank (`0x10125D40`); a weapon (its template's pickup's item has one) with its description formatted with the template weapon's four statistics (`0x10054750`, `0x10054950`, `0x10054E40`, `0x10054630`), 4 and `0x4D`; another item 11 and 33; no entry: icon 0, "PLACEHOLDER TITLE", "PLACEHOLDER DESCRIPTION", 0, 0.
- **The scrolling**, with the stick past 0.8: the columns shown (`+0x870` .. `+0x874`, seven) follow the selection's; past 14 slots in use the scroll bar's frame is 1 + 99 × (last − 6) / (columns − 7) (`+0x978`), and the slots' offset (`+0x984`) 68 × 0.92 × the first column / 684.
- Looting (a container, [loot.md](loot.md) 4): the loot list's side, its selection `+0x868`, E's take `0x101F8620`, T `0x106` switching the side `+0x9C5`, and on the slots' side of a chest E's put-in.

Whatever the state, the game's quick-slot keys (11..14: 1..4 in set 0, held and changed, the first one pressed) use their quick slot's slot (`0x101F8B30(slot, 1)`).

*The use* (`0x101F8B30(slot, forced)`) [V]: a weapon (1..4, 6..8, `0xB`..`0x16`, `0x53`, `0x54`, `0x12E`) or a throwable (`0x51`, `0x52`, `0x55`, `0x12F`): not the weapon in hand's type (a weapon), not in a crouch area (vt+`0x134`), on a ladder (vt+`0x138`) or in deep water (`0x10273F60`), a throwable not the equipped or the current slot, and, not forced, CanDo(`0x25`) (forced unless behaviour `0x2B` runs); then handled: unless the puppet's signal list `0x177C` is live, or (a weapon) the equipped slot holds the type, behaviour `0x25` (mode 2, the type) started resumably and the current slot and type set. So E on a weapon starts its switch, which the behaviours' manager weighs against the backpack's `0x43`: the screen closes and the weapon comes out. A torch (`0x1F6` / `0x1F7`): switched on or off (`0x100E2470`) and its type with it. Ammunition (101..104, 106..109; off only): with the weapon in hand of it (`0x100537A0`), the stack the reload takes from (`+0x8E8`) and the inventory's reload pick (`+0x584`). `0x130`: application 10 (`0x102AC5F0`, none listed on PC) unless current, one taken. A medicine (`0x101F61B0`): not at full health nor while behaviour `0x3D` runs; the health set (the actor's vt+`0xE0`, notified) to the health plus the maximum × `m_Pickable_HealRatio` (at most the maximum), or for `0xD3`..`0xD5` plus `m_Pickable_HealProba` at the random table's next value; the puppet's next item after the item played (the actor's vt+`0x9C` → `0x10274DB0`, vt+`0x90` → `0x10274F20`; `0x10274D00` plays it once the first ends): `0xC9`..`0xCB` item `0x82` then `0x25`, `0xCC` / `0xCE` `0x83` then `0x3C`, `0xCD` / `0xCF` / `0xD0` `0x84` then `0x3C`, `0xD3`..`0xD5` `0x83` then `0x3C` (`0x3B` for a negative heal), all of kit rank 1 for the second; the statistics' `0x102E1280`; then one taken (`0x101F9580`) and the quick slot moved to the next medicine without one (known-bugs.md #107). The power ups (`0xD1`, `0xD2`, `0xD6`): a game player with an actor (`0x102DB5C0`) gets `0x10108EF0` / `0x10108B30` / `0x10108C30`; one taken.

**Mirrored** (4d's second part, `drc/app_inventory_keys.cpp`, `drc/app_inventory_use.cpp`, `player/player_manager.cpp` (`menuStick`), `puppet/puppet_signals.cpp` (the next item); T77): the keys and the use above. Check: `inventory_keys` (`--profile rebirth`, the pad and the little backpack, 15 handgun rounds into slot 3; Tab on frame 201, set 1 on 263): D on frame 303 selects the pistol (its information, the statistics empty), 1 on 326 makes it quick slot 1 (`setQuickSlotEvent("bag_2", "24")`), S on 347 the ammunition, R on 370 drops it (slot 3 emptied, its instance kept), A on 391 the bat, 1 on 414 makes it quick slot 1 and the pistol's icon blinks until 435 (`"10"`), D then W select the pistol again, 2 on 501 makes it quick slot 2 (`"25"`), Tab on 522 closes the screen, and 2 in the game on 623 starts behaviour `0x25` with the pistol (equipped slot 2 on 664).

## 10. What the save keeps

What the inventory reads and writes of the player's state (`rabbids_save::PlayerState`): `inventoryLayout` (`rabbids_save::InventoryLayout`: `nb_slot`, `nb_holster`, `hotkeyAssignments`, `items` [{`type`, `count`, `countMax`}]) and `inventoryState.currentItem`; the quest items' `backPackItem` (`rabbids_save::QuestItemsState`); a picked pickup with `m_Save` (`0x101BFCA0`, read back at its init `0x101BE310`); and the Prepper pad's level, the player's `DRC_Level` (`rabbids_save::Player` `+0x23C`, an i32, the save manager's `+0xD3C`): the snapshot takes the game player's `+0x45C` (`0x101BFD50` → `0x1019A920`) and the actor's set-up gives it back (`0x101BE380` → `0x1019A420`, a plain store: the quest items' pad keeps its own count). It's outside the player state that a death's rebirth replaces (`0x101BAFB0` copies the state's `0xC4` bytes), so the reborn survivor keeps the pad, and with it the applications (`0x102AA510`), Tab and C; the quest items (`+0xBD0`, the backpack) are kept the same way, and their readiness after the new actor's load gives the reborn survivor the backpack's slots (3.1). [V; `tools/check_death.py`: a death, the rebirth, then a fresh process's Continue] The writing side (the save at a checkpoint) and the profiles' design are the game-flow spec's [I: the save's writer of the layout isn't traced here].

## 11. Implementation plan

Packages in order, each with its check, merged after `tools/regress.sh` (gamecode: `--texts`; the HUD and the backpack's screen: `--renders` too).

1. **The inventory and the loadout** (gamecode: `rabbids/inventory/`: `Inventory`, `AppInventory`'s slots without its screen, the DRC manager's application list; the actor's init; the selection `0x100E6BE0`; behaviours `0x25` (mode 2) and `0x26`; the shot's, the reserve's and the transfer's counts, retiring `PlayableActor::zd_Reserve`; the tools' save state (`--profile rebirth|new`, read from `rabbids_Universe.reflx`, deviations.md T71); `--give` over the inventory (its weapon and its ammunition loaded as a save state would be); the console's `give_item` through a tools hook (`zd_InventoryItemGive`, `Exec_InventoryAddItem`'s body), a hook the console's later `god` and `notarget` follow). Check: `inventory_rebirth` (a rebirth start in the Safe House: the bat out, the pistol's slot 6 of 13, the torch at 1); the existing `--give` cases' clips and reserves unchanged. **Done** (2026-10-08; `rabbids/inventory/inventory.cpp`, `rabbids/drc/app_inventory*.cpp`, `rabbids/managers/drc_manager.cpp`, `rabbids/gpe/pickable_object.cpp` (its values and its item instance), `behaviour_weapon_switch.cpp` (mode 2), `behaviour_weapon_current.cpp`, `playable_actor_inventory.cpp`; deviations.md T71). `inventory_rebirth` (the Safe House room, `--profile rebirth`): at the spawn 10 slots in use, {503 99/99, 6 −1/−1, 1 6/13} (until 2026-10-15 503 1/99: `0x101BDDF0`'s fill wasn't mirrored, 3.3), 7 empty; on frame 1 behaviour `0x25` (mode 2) takes the bat out (equipped slot 1, current type 6) and the torch is on at a full battery; on frame 53 behaviour `0x26` makes 1 current, then 0 (4.3). `inventory_give`: 15 handgun rounds into slot 0 (15/20); the Browning with 8 into slot 1, taken out at once since nothing was equipped (clip 8, reserve 15); 9 more rounds into a new slot 2 rather than onto slot 0's stack (holster first without a backpack, 6.3; reserve 24); the bat into slot 3 (1/−1). Every `--give` case (the reloads' clips and reserves included) is line for line what `PlayableActor::zd_Reserve` gave. The level's pickups now run as gamecode entities and queue their spawns (7.1), which moves what the entity manager spawns after them.
2. **The wheel** (behaviour `0x25` modes 0 and 1, `0x101F70A0`, `0x101F74B0`, `0x101F69E0`): `inventory_wheel` (rebirth; wheel down: the pistol, 1.083 s take-out, 6 rounds, `setAmmoEvent` "6 / 13"; two shots; wheel up: the bat; wheel down: the pistol again with 4). **Done** (2026-10-08; the exe's IO wheel masks in `engine/base/io/input.cpp`, the actor's `m_SpoolableActions`, the controller's `cycleControl` in `player_controller_weapon.cpp`; zd_player's and zd_viewer's scripts take `WheelUp` / `WheelDown`, the live viewer the mouse's wheel). `inventory_wheel` (`--profile rebirth`): the notch down on frame 60 starts behaviour `0x25` mode 1 at once, the Browning becomes current (slot 2), the bat's 49 `TakeIn` plays out, the Browning's 30 `TakeOut` runs from frame 102 at 0.8 (ratio 0.1538 every 10 frames: 65 frames, 1.083 s) and its arming makes slot 2 the equipped one with `setAmmoEvent("0.538462", "6", "13")`; the right mouse held from frame 161 ends the take-out into the aim (`0x25`'s `+8`); the two shots take the slot to 5 and 4; the notch up on frame 290 brings the bat back (slot 1); the notch down on frame 371 the Browning with its 4 (`setAmmoEvent("0.692308", "4", "13")`). `inventory_wheel_kept`: a notch on frame 40, while the load's take-out (behaviour `0x25` mode 2) still runs and `CanDo(0x25)` refuses, is kept by its 0.3 s timer and starts the switch on frame 53, as that take-out ends.
3. **The pickups and the loot popup** (`PickableObject`, its callback's prompt and use, the fit, the add's loot line and the HUD's loot log): `inventory_pickups` (the Safe House's four handgun ammunition boxes, + 5 each, with `--hud`: `AddLogLootEvent` per box, the rows, the fade at 8 s); render `inventory_loot_popup`. **Done** (2026-10-08; `gpe/pickable_object.cpp`, `hud/hud_loot_log.cpp`, `drc/app_aim.cpp` (the scanner application's names), `managers/game_manager_items.cpp`, the add's line in `drc/app_inventory_add.cpp`; the engine's text service now reads an entry's sub-entries, `txt/dialog_sdk.cpp`, deviations.md T36). `inventory_pickup` (`--profile rebirth`, at the desk box): "PICK UP" from frame 14, E on frame 30 starts behaviour `0x35`, whose use adds 5 rounds into a new slot 3 (holster first: 5/20) on frame 32 with `AddLogLootEvent("logLootLine_0", "2", "Handgun Ammo", "5", "0")`; the line slides to y 50 in 10 frames (frames 1, 2, 3, 5, …, 11); from frame 512 (8 s) the container's alpha falls 0.02 a frame and the log is emptied on frame 562. `inventory_pickup_floor`, `_subway`, `_upstairs`: the three others, each + 5 into slot 3 (the floor boxes asked for looking down). `inventory_pickup_full` (seven items fill the 10 slots): "INVENTORY IS FULL" as `displayActiveText2Event` from frame 31 to 121 (1.5 s), the box stays. `inventory_loot_log` (five items given over 40 frames): the rows, the first line removed at row 4, the fade and the clear. Render `inventory_loot_popup`: "Handgun Ammo x5" on the left, 20 frames after the pick.
4. **The backpack** (Tab, the DRC manager's switch for the inventory, behaviour `0x43`, the third-person puppet and its kneel, the bag, the camera; `HUD_COMMANDER`'s inventory on PC): `inventory_backpack` (Tab with a backpack: 0x43's states, 330 → 331, the camera's third person; Tab again: 332, back); render `inventory_backpack_open`. The trace (9) splits it into four, each with its check: **4a** the HUD's GamePad part (`hud+0xD8`, `0x10128A30`, which PC makes too), the DRC manager's updates of its present applications (`0x102AD010`) and the backpack item (the quest items' application's readiness and backpack, the slots in use, `DRC+0x6D9`; `give_item 532`: 14 slots, backpack first) — **done** (2026-10-08, 9.1's Mirrored; `inventory_quest_items`); **4b** Tab and the DRC manager's switch (`0x102AE1D0`, `0x102AEA00`, `0x102AD010`: the inventory application on, behaviour `0x43` started) — **done** (2026-10-08, 9.2's Mirrored; `inventory_backpack`); **4c** behaviour `0x43` with the third-person puppet (SetupPuppets' third person, the camera's `0x10193610` / `0x101935F0`, the bag on bone `0x9BD6CFAB`, 330–332) — **done** (2026-10-09, the puppet swap's a4b–a6: player.md The swap and Camera; `inventory_backpack`, render `inventory_backpack_open`); **4d** the screen (HUD_COMMANDER's inventory: `0x101F7F80`'s elements, the application's update `0x101FFB30`, and how the PC exe shows FIRe's player 2) — the elements and state **done** (2026-10-08, 9.4's first Mirrored), the keys and the use **done** (2026-10-08, 9.4's second Mirrored; `inventory_keys`); how the PC shows player 2 is the renderer's (Codex's: HUD_COMMANDER over view 0 while the application is current); the screen's renders **done** (2026-10-09: `inventory_backpack_open`, `inventory_screen_quickslot` (D to the pistol, 1: its badge and its information), `inventory_screen_drop` (S to the ammunition, R: the slot empty)).

## 12. Retail checks and open questions

- **A reborn survivor**: the bat out, the pistol in the backpack with 6 rounds, no spare; the torch full at the start (the template says 1, `0x101BDDF0` makes it 99, 3.3).
- **The wheel**: down takes the pistol out, up the bat; up does nothing with only the bat; the pistol keeps the rounds it had when put away.
- **Without a backpack**: Tab does nothing; a handgun ammunition box goes into a new slot rather than topping up a stack while one of the first 12 slots is free.
- **The loot popup**: a line per pickup on the left, the older lines moving down, gone after about 8 s.
- **The backpack on PC**: where the screen shows (the whole TV, a part of it), and the kneel in the third person.

## 13. The script methods [V]

`rabbids::AppInventory`'s registration (`0x101FFF00`) registers five methods with the class registrator (vt+`0x28`, the game flow's method table, [flow/scripts.md](flow/scripts.md) 2) for the level scripts' triggers on `DRC_AppInventory` (121 calls in the data, 62 in M01–M03). Each is `function(instance, params)`, the instance's body whatever the instance:

| Method | Body | Parameters | True when |
|---|---|---|---|
| `Test_IsItemInInventory` (109 calls) | `0x101F2B70` → `0x101FA800` | `OneParamItemID` (`0xD8912FA8`, 0xC, `0x10200670`): `ItemToCheck` +0, `QuantityAbove` +4, `inverse` +8 | the count (`0x101F6E30`, 6.1: the quest items' application's for a quest item) is above 0 when `QuantityAbove` is −1, else above `QuantityAbove`; `inverse` flips it. The data's field `48BDD0FE` isn't the struct's (left over) |
| `Test_LetterOfDee_JustPicked` (none) | `0x101F2BA0` → `0x101FA910` | none | `+0x9FC` > 0: the add of a letter (0x218) sets it to 1, the application's update (`0x101FFB30`) counts it down by the frame's time to 0 |
| `Test_HasWeaponInHand` (10) | `0x101F2B40` → `0x101FA7A0` | `m_Weapon` (`0x647302A8`, `0x101F2A60`) | the equipped slot (`+0x8EC`, not −1) holds `m_Weapon` (the slots' array read at that index) |
| `Test_HasObjectInHolsters` (1) | `0x101F2B10` → `0x101FA730` | `m_Object` (`0x07B5EABD`, `0x101F29E0`) | a holster (`+0x48C`, `m_NbHolster` of them) holds `m_Object`; never without holsters |
| `Test_EnterInventory` / `Test_ExitInventory` (`sharedLib::TriggerTest`, 4 / 1) | `0x1002E1F0` → `0x10030AB0`, `0x1002E2B0` → `0x10030BC0` | `m_Invert` (not read) | the DRC manager's `+0x6E0` bit 9 / 10: the inventory application turned on / off the frame before (9.2) |
| `Exec_InventoryAddItem` (`sharedLib::TriggerExec`, 6) | `0x1001B850` → `0x10020C60` | `m_PlayerId`, `m_ItemType`, `m_Count` (`0x88F6759F`) | the player's actor's inventory, when it fits (`0x1024A290`), the item added (`0x1024A1C0` with −1 and 1) |
| `ExecDRCUpgrade` (`sharedLib::TriggerExec`, 3) | `0x1001B190` → `0x1001E300` | `m_level` | game player 0's Prepper pad level set (`0x1019A820`: `+0x45C`, the quest items' Prepper pad given that count, `0x10211820`) |
| `Exec_InventorySetNaked` (1, M14) | `0x101F2AE0` → `0x101F6480` | `NakedParam` (`0x22239986`, 0xC): `isNaked` +0, `loot` +4 (an object) | sets `+0x9DC`; naked with a loot box: each slot's and holster's item (a weapon's slot first through the actor's `0x100E66C0`) emptied when it's the bat, the pistol or a torch (6, 1, 502, 503), else put into the box's container (`0x10093150`, its vt+`0x54`, the entry emptied when it takes it); then `0x101BFBD0`, nothing equipped, behaviour `0x27` started (the actor's table's, else a plain one, vtable `0x1031A904`); naked without a loot box: `+0x9DC` cleared again |

M01's scripts wait on them: the Prepper pad's (520) in `SEQ_Default_TUTO_PrepperPad` (the DRC manager's "interact with the GamePad" message) and in Bob's dialogue (`SEQ_Dialogue_M01`, ranks 2–10), the pistol (1) in `SEQ_Default_TUTO_BaCKPACK` (the backpack's tutorial 4.5 s after) and in hand in `SEQ_Default_TUTO_HANDGUN`, the bat in hand in `SEQ_Default_TUTO_BASEBALL_Mainhall`, the scanner's badge (523, inverse) in `SEQ_Default_TUTO_Scan`.

**Mirrored** (`rabbids/drc/app_inventory_methods.cpp`): the four tests, registered after the class (`library.cpp`); `sharedLib::TriggerTest`'s two inventory tests and `sharedLib::TriggerExec`'s item and level execs (`rabbids/scripts/trigger_test_inventory.cpp`, `trigger_exec_inventory.cpp`). `Exec_InventoryRemoveItem` (11, the later missions: the quest items' `0x10210F00` or the slot's `0x101F94C0` and the instance's `0x1024A710`) isn't yet. `Exec_InventorySetNaked` isn't (the loot boxes' containers aren't mirrored; its one use is M14's `SEQ_Zone1_1ereVague`): a trigger naming it stays unbound (deviations.md T75). Check: `inventory_script_tests` (the Safe House with `--seq`; the pistol given on frame 60 is taken out at once: `SEQ_Default_TUTO_HANDGUN` 0 completes on frame 62, `SEQ_Default_TUTO_BaCKPACK` 0 on frame 332, 4.5 s later).

**The items seen** [V] (the game player, `rabbids/player/player_items_seen.cpp`): `+0x50`, 0x70 slots of {the item, seen} by the item's slot (`0x1019A2E0`: the types' ranges packed, −1 past 0x267). `0x10199D90(item, notice)` marks the slot seen; the first time with the notice, outside the game flow's flag `0x40`, the players list's line for the item (`0x102DC330`: its {item, rank} table `+0x100C`, count `+0x1010`; the line through the dialogue manager's `0x10298830`, file 0) [I: not mirrored, the first pickup's line is a later item, plan.md 2]; a weapon (1..0x16) marks its ammunition (`0x10053670`) too, without the notice. Its callers: the instance's add (`0x10249EC0`, with its flag: [I] not wired yet), the save's restore (`0x1019A460`: the table cleared to {−1, 0}, then the save's list; the save package's), and `Exec_ForceItemHasBeenSeen` (`sharedLib::TriggerExec`, `0x1001B6A0` → `0x1001FDC0`, {`m_Item`}: game player 0, without the notice; 16 calls in M00–M03, ammunition 101..110, 202..208, 303). Its readers (`0x1019A210`): the macro map's and the CCTV's screens, `0x102C3740`, `0x102C4B30`, `0x10178170` [I: what they show isn't traced].
