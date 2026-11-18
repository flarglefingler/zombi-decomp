# The workbench

The workbench's weapon upgrades: the perk kits the survivor finds (the fire power, firing speed, clip capacity and precision upgrades), the Safe House's and the shelters' workbenches where one is fitted to a weapon, the GamePad's workbench application ("My Workbench"), what an upgrade changes on the weapon, and the save of the upgrades. Conventions as [flow.md](flow.md): `0x10…` the DLL, [V] read in the DLL or the data, [I] inferred; `WE+0x…` a `rabbids::Weapon_Entity`. The inventory and the GamePad's framework are [inventory.md](inventory.md); the pad's other upgrades (its level, the device, the decipher) [pad_upgrades.md](pad_upgrades.md); the weapons [firearms.md](firearms.md); the score's event 5 for a perk kit found [score.md](score.md).

## 1. Summary

The kits are items `0x1C3` (451, fire power), `0x1C4` (firing speed), `0x1C7` (clip capacity) and `0x1C8` (precision); `0x1C5` (scope) and `0x1C6` (silencer) exist as items and perks, but no workbench offers them. A kit found goes to the quest items application and scores the event 5 (50 points). A weapon carries six perks (`rabbids::WeaponPerkForUpdagrade`), each with a "can have" and an "on" bit; the game player keeps a weapon type's six bits (saved with the weapon progression), and every weapon instance takes them.

## 2. The perks on the weapons [V]

**`rabbids::WeaponPerkForUpdagrade`** (hash `0x7C578117`, `0x98` bytes, registration `0x1005A850`), a weapon's `m_MyWeaponPerk` at `WE+0x3D4`: `m_DEBUG_ForceUpgrade` (`+0x3D4`, every perk on), and per perk its `m_<perk>_DisplayNameForWorkBench` (a text the statistics keep), `m_<perk>_CanHave`, `m_PerkUpgrade_<perk>_IsOnWeapon` and `m_<perk>_NameFake` (`rabbids::FakeName`, hash `0x9D325A18`, `0x1005A630`: `m_IsActivate`, `m_Original_Name`, `m_WithPerk_Name`, `m_BonusPerk_Name`), at `+0x3D8` (fire power), `+0x3F4` (firing speed), `+0x410` (clip capacity), `+0x42C` (precision), `+0x448` (scope); the silencer has only its can-have (`+0x464`) and on (`+0x468`). Perk indices: 0 fire power, 1 firing speed, 2 clip capacity, 3 precision, 4 scope, 5 silencer (the game player's bits, the save's `perkType`).

**The setters**: `0x10054460(perk, on)` sets the perk's bit when the weapon can have it (7: every one it can have), then runs the pass, whatever; `0x100543C0(perk, on)` sets the bit whatever the weapon can have, then the pass. `0x100545C0(perk)`: the weapon can have it (any other index true). `0x10054CB0(perk)`: the perk counts: 0, 1: can have and (on or forced); 2, 3 the same, but a weapon that can't have one answers for the next (the jump table's cases fall through: 2 into 3, 3 into 4); 4, 5: can have, or forced; 7: forced, or 0..3 on and 4, 5 can be had. Its only caller asks 1 (the shot's speed).

**The pass** (`0x10054F80`), the runtime values from the data by the perks (a perk applies when the weapon can have it and it's on or forced):

| Perk | Value | With the perk | Without |
|---|---|---|---|
| fire power | the attack's damage (`+0x1D4`) and the penetration (`+0x6B8`) | `m_Damage_Normal_Perk` (`+0x1D8`), `m_Projectile_PenetratingPowerPerk` (`+0x274`) | the init's copy of `m_Damage_Normal` (`+0x1EC`), `m_Projectile_PenetratingPower` |
| firing speed | the attack's timer (`+0x1B0`): the shot's length, the fire rate | `m_ShootAnimTimer_BeforeSkip_WithPerk` (`+0x1B4`) | the init's copy (`+0x1E8`) |
| precision | the opening angles (`+0x5D0`, `+0x5D4`) and the crosshair's frames (`+0x600`, `+0x5FC`) | `_Perk` (`+0x294`, `+0x29C`), `_WithPerk` (`+0x230`, `+0x22C`) | the data's |
| clip capacity | the capacity (`+0x4B0`) | `m_Projectile_ClipCapacity_Perk` (`+0x258`) | `m_Projectile_ClipCapacity` |
| scope | `m_DRC_HaveAimApplication` (`+0x286`) | whether the weapon can have the scope (on or not) | |
| silencer | the shot's stimuli (`+0x694`) | none, for a weapon that can have it (on or not) or forced | `m_ListStimulus_AtShoot` (`0x1004FF40`) |

So the scope's and the silencer's are fixed by the weapon: the Remington 770 and the crossbow have the GamePad's scope, the SA80A2 (whose data says it has the aim application) doesn't once the pass has run; the P226 and the MP5 SD shoot without a stimulus.

**The other readers**: the shot's animation speed (behaviour `0x20`'s enter, `0x1025E4C0`): `m_Firing_AnimationSpeed` (`+0x1B8`) when `0x10054CB0(1)`, else 1; the weapon puppet's shot action (`0x10055620`) at `m_Firing_AnimationSpeed` with the firing speed perk (can have, and on or forced; `0x102735D0`); a continuous gun's loop (`0x100550F0`) item 1 instead of 0 with it (can have and on, or forced); the pellets' dispersion (`0x100576E0`): `m_Dispersion_Factor_WithPerk` (`+0x2B0`) for the shotguns (types 2, `0xF`, `0x10`) with the precision perk on, or any weapon forced.

**Who sets the bits**: a weapon instance's init (`0x10059B80`: the attack's copies `0x1004D570`, the data's values, the pass, the clip full; then with a game player, `0x102DB660`'s first live one, each perk it can have of a type 1..`0x16` as the player's bit says, `0x1019A240` → `0x100543C0`: so a weapon made with the capacity perk starts with the data's clip); the selection (`0x100E6BE0`: after the clip from its slot, the six as the game player's bits say, `0x10054460`); the game player's bit set (`0x10199E40`: also on the type's template pickup's item instance, `0x10054460(perk, 1)`); the workbench (5).

**The thirteen guns** [V data]: every one can have the fire power and the precision perks; the firing speed all but the crossbow; the clip capacity all but the double-barrelled shotgun and the crossbow; the scope the Remington 770 and the crossbow (on in the data); the silencer the P226 (on in the data) and the MP5. Fake names are active for the double-barrelled shotgun's precision, the Model 870's firing speed and precision, the Benelli's precision, the Lee-Enfield's and the Remington's firing speed. The L9A1: damage 77 → 88, timer 0.30 → 0.24 s, angles 1° + 2° → 0.75° + 1.75°, the clip 13 → 16.

## 3. The workbench [V]

**`rabbids::GPE_Workbench`** (hash `0x4FD4462F`, size `0x2A8`, registration `0x1017EAA0` over `rabbids::AIBasic`, constructor `0x1017EA60`, vtable `0x10334648`): `AI_Workbench.obj`, in `SafeHouse_Common` and the three shelters' worlds. Its one field, `m_UseWorkbenchCallback` (`+0x30`, a `rabbids::InteractiveCallback`: [player.md](../player.md), Interactions), is the Safe House's: the third person, the camera's mode 4 with `LD_IA_Workbench_CamPosition` (`DAD02DDC`) as its pivot, the walk-in to `POS_Workbench` (`DAD02DD6`) with its teleport, the allowed angle 45°, the place (0, 0, 0.4), the prompt `InteractiveText.obj`'s rank 8 ("ACTIVATE") and the animation `0x1000035`.

**Not there from the load.** `AI_Workbench`'s modifier has the flags 4 (bit 0 off: not applied from the load, `0x63EBC0`), so the bench offers nothing until `LD_Seq_COmmon`'s sequence 3 ('ACTIVE Workbench', `SafeHouse_Common`): mission 1's objective 7 ("Equip BOB", the Prepper pad, item 532) validated (`Test_MissionObjectiveIsValidated`), it applies the AI (`Exec_MdfActive` {on, type 69, rank 0}) and sets the object's control flag (`Exec_GaoControlFlagSet`, mode 1). `SEQ_SafeHouse_Revisit` sets the flag again on a return.

**Its life.** The init (`0x1017E9C0`): on (`+0x2A1`); the callback's modifier the bench's, its object, its reset; the delegates: the begin check (`0x1017E910`), the activation (`0x1017E960`) and the end (`0x1017E930`). The update (`rabbids::AIBasic`'s `0x10251910`): `0x1017E8A0`, the callback's update and its prompt shown while the bench is on; while a use waits (`+0x2A0` 0), the workbench application's close asked (its `+0x17A`, read through `0x102AABF0(0x1A)`): the generic action `0x1000041`; then `0x101832C0`, the callback's base position the object's and the callback enabled.

**A use.** E at the prompt: the begin check plays the generic action `0x100003F` (the third-person action kit's `0x17B`, `Workbench_Enter.act`: two items, the second looping: the survivor bent over the bench) and answers yes. The activation: `+0x2A0` 0; with the DRC manager's inventory application (`0x102AABF0(0xC)`; none, nothing), the action again, the bench off (`+0x2A1` 0: no prompt) and the DRC manager's `0x102ACB50`: the workbench application (26) made the current one when it isn't of group 0, or nothing is current, or the current one isn't of group 0; the quest items' application handed to it (`+0xE8` = the manager's `+0x284`), then switched on (vt+`0x70`(1), 4). Its close asked (Q, Escape, the close button, or no weapon to show), the bench's update plays `0x1000041` (`0x17D`, `Workbench_Exit.act`), whose end ends the use: the end (`0x1017E930`): `+0x2A0` 1, the manager's `0x102ACDE0` (nothing current when it was the workbench), the bench on again.

## 4. The GamePad's application [V]

**`rabbids::APPWorkbench`** (hash `0x9C4969FC`, size `0x320`, registration `0x10222B70` over `rabbids::DRCApplication`, constructors `0x1021D930` / `0x1021DCA0`, vtable `0x103411C0`): `DRC_AppWorkbench.obj` (`6E00030B`, in `_kit_PC_weapons`), the DRC manager's application 26, of group 0, "My Workbench" (`0x1021E6D0`). Its `m_weaponObjectList` (`+0xD8`) names the thirteen guns' `WPN_*_Entity` objects. On PC its screen is FIRe's player 1, `HUD_DRC_APPLICATION`'s `mc_workbench` (the manager's `dps_workbench`, `+0x684`): the weapons' carousel at the top (`dps_carousel_weapon`), the current weapon's statistics, the four kits at the bottom, a popup (`dps_workbench_popup`, `_content`, `_yes`, `_no`, `dps_workbench_text`), the frame (`dps_workbench_frame`) and four remove buttons (`dps_workbench_remove_button_1`..`4`), which the update hides every frame: an upgrade is never taken off.

**The readiness** (`0x1021EEE0`): the base's, the game player's actor with its inventory, the HUD's GamePad part; the popup's five elements made once, the buttons' elements, the inventory application (`+0xEC`); every listed object's `Weapon_Entity` (`0x100D9140`) remade (`0x10053FF0`) and kept (`+0x128`), the ones the game player has seen (`0x1019A210`) or holds (`0x101F7B80`: a slot or a holster of its type) listed (`+0x118`); the carousel's thirteen icons (`0x1021E0D0`), its strip's and the fade's elements (`dps_carousel_weapon`, `dps_fade_screen`).

**The on** (`0x1021FA00`): the health bar hidden, FIRe player 1's element of the manager's `+0x630` hidden (known bug #211), the close and both refreshes cleared, the current weapon the first; the weapons listed again (seen or held), each with its four perks' states in the order fire power, firing speed, precision, clip capacity: 3 (on) when the game player's bit says so (and the weapon's bit set, `0x10054460(perk, 1)`), else 1 (available) when the weapon can have it (`0x100545C0`; the bit cleared), else 2 (can't). No weapon: the close asked at once. Else the buttons' zones (`0x1021ECA0`, the frame's on the 684 × 384 layout, the remove buttons' on the 854 × 480), the kits (`0x1021F2F0`) and their lines, the fitting's refresh (`0x10222420`), the statistics (`0x10220200`), the frame shown, the manager's elements (`0x102AF880`), `dps_workbench` at frame 1, the carousel's zone (0.3, 0.18)–(0.7, 0.27), the popup's elements at their first frames and hidden, and the popup's zone the whole screen. **The off**: the kits' and buttons' zones freed, the close asked, the health bar and the `+0x630` element shown, the carousel's and popup's zones freed.

**The kits** (`0x1021F2F0`): four, in the order fire power (`0x1C3`), firing speed (`0x1C4`), precision (`0x1C8`), clip capacity (`0x1C7`): the index 1..4, the icon (`0x1021E840`: 1, 4, `0x10`, `0xD`), the count the quest items' application holds (`0x10210B30`), available when the current weapon's state of its perk is 1 or 4 and the survivor holds the weapon, and a zone (`0x1021E5D0`: x 0.531..0.571, 0.581..0.621, 0.632..0.672, 0.682..0.722, y 0.65..0.719 of the screen).

**The events** (FIRe player 1, the numbers `"%d"`):

| Event | Arguments |
|---|---|
| `setWeaponStatsEvent` (`0x10220200`) | the current weapon's name (the menu bank's file 0, `0x1021EA60`), its picture (`0x1021E8B0`, + 13 when not held), then for the fire power, the firing speed, the precision and the clip capacity: its state (1 available, 2 can't, 3 on, 4 being fitted), its figure now (`0x10054AC0`) and with the perk (`0x10059530`); then the scope's and the silencer's yes or no (16) |
| `setAvailablePerkInInventoryEvent` (`0x1021F7D0`) | a kit's index, its icon, its state (2 the selected one, else 1 available or 0), its count and its name (the menu bank's file 7, entries `0xD`, `0xE`, `0xF`, `0x10`) (5) |
| `CarouselSetIconEvent` (`0x1021F8B0`) | the seven weapons around the strip's one (their table's texts by type, `0x1021EBC0`; "0" for the sides with fewer than two weapons) and the title (8) |

**The update** (`0x102225A0`): the base's, the icons (`0x10221740`: E "Use" when the selected kit has a count and is available, Q "Close", C and V with two weapons or more), the buttons' elements; on and no close asked: the remove buttons hidden, the kits' input (`0x102217C0`), the carousel's update (`0x10220960`) and input (`0x102212B0`), the popup's elements (shown while it's up, the choice's button at frame 2, the other at 1).

**The input on PC** (`0x102217C0`; the GamePad's touches are the mouse's, its stick the menus' keys):

- a left click (a touch pressed this frame) on an available kit's zone with a count, the weapon held: that kit picked and selected;
- Q (`0x119`), Escape (`IO_KeyboardKeyJustPressed(0x1B)`) or the close button (the manager's `0x102ABEA0(0, 0)`): the close asked;
- A / D (the menus' stick, `0x110`) past 0.8, its wait (blended to 50 at 3 a second) past 20: the kit selected one to the left (x below −0.7) or right (above 0.7), 0..3; a change sends every kit's line, plays the notice `0xE` (`Pocket_Drop`) and refreshes the statistics, where the selected kit's perk shows being fitted (4) when it has a count and is available (`0x10222420`);
- E (`0x103`): the selected kit picked when it has a count and is available.

The pick: the current weapon's state of the kit's perk 4, the kit's count one less and its line, both refreshes, the popup up (at frame 2, played), the manager's sound `0x1D` (`DialBox_PopUp`), the choice yes. While the popup is up (only its input runs): a left click on its yes (285..395 × 254..288 of the GamePad's 854 × 480) or no (460..570 × 254..288), A / D the choice (its own wait), E the choice, Escape no. Either closes it at frame 8 with the sound `0x1C` (`DialBox_ButtPress`); no (`0x1021F250`) gives the kit's count back; yes (`0x1021F2B0`) fits it (5).

**The carousel** (`APPWorkbench.cpp`; as the backpack's applications' carousel, [inventory.md](inventory.md) 9.4): with two weapons or more, C (`0x11B`) the previous weapon, V (`0x11C`) the next (`0x10220910`, `0x10220930`: wrapping, both refreshes), or a click released on the strip (0.54..0.62 one on, 0.62..0.7 two on, 0.38..0.46 one back, 0.3..0.38 two back), none while it slides; the notice `0x11` (`Carroussel_Press`); the seven around it sent for the slide, which runs to 1.1 at 5 a second (2.5 for two), the strip's frame `slide × 50 + 51`, the title changed at its middle, then the strip's weapon moved and the seven around it sent again, the frame `0x33`. The title is `"%d - %ls"` of the table's entry by the list's position, with the DLL's English names (known bug #210).

## 5. The upgrade [V]

**The fit** (`0x1021E310`), for each perk being fitted (4) on the current weapon, in the order fire power, firing speed, precision, clip capacity: the game player's bit (`0x10199E40`: also the type's template's instance), the listed weapon's bit and the weapon in hand's when it's of that type (`0x10054460(perk, 1)`), the kit taken from the inventory (`0x101F4450(type, 1)`: the quest items'), for the clip capacity every slot of the type its new maximum (`0x101FF700`: the template's capacity), the state 3 and both refreshes; then the pass (`0x10054F80`) on the weapon in hand.

So an upgrade costs one kit of its perk, needs the weapon held (in a slot or a holster) and a perk it can have that isn't on yet, and is the weapon type's for good: every instance takes it (2), the bench offers no removal. The weapons only seen are listed with their picture greyed (+ 13), their kits unavailable. A kit with none held can't be picked (no "Use", E does nothing: the refusal), nor one whose perk the weapon can't have (2) or has (3). The fit scores nothing (each kit scored when it came in, [score.md](score.md)'s event 5) and plays nothing but the popup's sound; the clip isn't filled: the next reload fills it to the new capacity.

**What changes.** The weapon's runtime values by the pass (2): the L9A1's damage 77 → 88, the shot's timer 0.30 → 0.24 s, the opening angles 1° + 2° → 0.75° + 1.75°, the capacity 13 → 16. The statistics the backpack describes ([inventory.md](inventory.md)) and the workbench shows read the same bits (`0x10054AC0`, `0x10059530`).

## 6. The save [V]

The perks are the game player's bits (`+0x55`, [inventory.md](inventory.md), The items seen), saved with the items seen as the player's `weaponProgression` (`rabbids_save::WeaponState`'s `perks`: {`perkType`, `active`}, [flow/saves.md](flow/saves.md)) and restored before the inventory's load (`0x1019A460`): a continued game's weapons take them at their init (2).

## 7. Original bugs

- The carousel's title is the table's entry of the weapon's position in the list, not of its type, with the DLL's own English names (`0x1021E990`): a shotgun second in the list is titled "2 - P226 Pistol" (#210). The movie doesn't draw the title on PC.
- The on and off show and hide FIRe player 1's element by the id the manager made for player 2's `dps_call` (`+0x630`) (#211).
- `0x10054CB0`'s cases 2 and 3 fall through (2), unobservable: its only caller asks 1 (#212).

## 8. Stand-ins

- The listed weapons are the kit's models' values with the game player's bits, not instances made anew (`0x10053FF0`; T270, as T71 (3)).
- The application's object's sound kits (`0x10039B30`) and its untracked list (`0x10039B10`) aren't kept: nothing plays them (T271).
- Where the DLL reads without testing (the bench's update reading the application, the icons' update reading the selected kit with no kit made, the kits' count with no quest items' application, a listed object without a `Weapon_Entity`), the engine tests and does nothing (T272).
- the headless mode's `--workbench` and ZOMBI's `--play-mission` are tools-only (deviations.md 7).

## 9. Mirrored

The perks on the weapons (2): `Rabbids/Weapons/WeaponUpgrades.cpp`, `WeaponUpgrades.h`, `WeaponUpgrades.cpp` (the setters and the pass), the init's and the selection's parts, the readers (`Weapon_Entity.cpp`, `WeaponEntityShots.cpp`, `PlayerShooting.cpp`), the statistics' texts with the perks (`WeaponUpgrades.cpp`, 0x10054AC0, 0x10059530) and the templates' perks (`Inventory::templatePerks`: the template's instance isn't made, T71 (3)). The workbench (3): `Rabbids/Gameplay/Interactive/SafeHouseStations.cpp`, `SafeHouseStations.h`. The application (4, 5): `Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.cpp`, `APPWorkbench.h` (its life, the readiness, the on and off, the update, the icons), `AppWorkbenchPerks.cpp` (the kits, the events, the input, the popup, the fit), `APPWorkbench.cpp` (the weapons' carousel); the DRC manager's open and close (`0x102ACB50`, `0x102ACDE0`, `Rabbids/UserInterface/GamePad/DrcManager/DRCManager.cpp`); the inventory application's `0x101F7B80` (a type held) and `0x101FF700` (a type's slots' capacity) (`Rabbids/UserInterface/GamePad/AppInventory/AppInventory.cpp`).

## 10. Checks

- `workbench_upgrade` (`tools/check_workbench.py`, the headless mode's `--workbench AI_Workbench --hud --inventory --drc`): in the Safe House's room with the rebirth's loadout, a fire power and a clip capacity kit and the L9A1 out, no prompt before the Prepper pad's objective is validated, then the bench's; E: the application on, the L9A1's statistics and the kits' lines; E, E: the fire power fitted (the game player's bit, damage 77 → 88, the kit gone from the quest items, the state 3, the score unchanged); D, E: nothing with no firing speed kit (the refusal); D, E, E: the clip capacity fitted (the capacity 13 → 16, both L9A1 slots' maximum 16); Q: the close, the exit, the bench on again; R: the clip to 16; the bed's save (`weaponProgression`'s L9A1 with perks 0 and 2 on) and its continue (the L9A1 in hand with 88 and 16, the backpack's description).
- `workbench_screen`, `workbench_popup`, `workbench_carousel` (renders, ZOMBI's `--play-mission activate,1,7` with the pad given): the open screen, the confirmation popup, the carousel's switch to the second weapon.
