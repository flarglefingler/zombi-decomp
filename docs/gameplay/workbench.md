# The workbench

The workbench's weapon upgrades: the perk kits the survivor finds (the fire power, firing speed, clip capacity and precision upgrades), the Safe House's and the shelters' workbenches where one is fitted to a weapon, the GamePad's workbench application ("My Workbench"), what an upgrade changes on the weapon, and the save of the upgrades. Conventions as [flow.md](flow.md): `0x10…` the DLL, [V] read in the DLL or the data, [I] inferred; `WE+0x…` a `rabbids::Weapon_Entity`. The inventory and the GamePad's framework are [inventory.md](inventory.md); the weapons [firearms.md](firearms.md); the score's event 5 for a perk kit found [score.md](score.md).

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

## 9. Mirrored

The perks on the weapons (2): `rabbids/weapons/weapon_perk_for_upgrade.{h,cpp}`, `weapon_entity_perks.cpp` (the setters and the pass), the init's and the selection's parts, the readers (`weapon_entity.cpp`, `weapon_entity_press_hits.cpp`, `behaviour_shoot.cpp`), the statistics' texts with the perks (`weapon_stats.cpp`, 0x10054AC0, 0x10059530) and the templates' perks (`Inventory::templatePerks`: the template's instance isn't made, T71 (3)).
