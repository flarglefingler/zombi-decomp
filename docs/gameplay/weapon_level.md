# The weapon skills

The Prepper pad's weapon skills ("MY SKILLS"): the survivor's handling level in each of the six weapon categories, and the HUD's weapon level notice. One of the backpack's applications, `rabbids::APPWeaponLevel` (`Rabbids/UserInterface/GamePad/DrcSmallApps.cpp`, `DrcSmallApps.h`). The levels themselves are the game manager's curves over the game player's kills per category ([firearms.md](firearms.md) 7.1); conventions as [flow.md](flow.md); the GamePad's framework as [inventory.md](inventory.md) 9.

What isn't mirrored is in T160 of [../deviations.md](../deviations.md); the kills' credit that feeds the weapon kills is [score.md](score.md); the check is 6.

## 1. On PC [V]

With the backpack open (Tab), V four times turns the carousel to "5 - MY SKILLS" (HUD_COMMANDER, FIRe's player 2: the DRC manager's `dps_application_weapon_level`): the six categories (Handguns, Shotguns, Carbines, Hunting Crossbows, SMGs, Assault Rifles), each with its level and the kills it still needs. On the TV the HUD shows the level of the weapon in use when it changes (`displayHUDWeaponLevelEvent`), a level gained with a sound and a line in the loot log.

## 2. The class [V]

`rabbids::APPWeaponLevel` (hash `0x13222034`, size `0xF8`, registration `0x10210450`, factory `0x10210420`, vtable `0x1033DF20`): `DRC_AppWeaponLevel.obj` (its `m_nameID` 7), the DRC manager's application 23 of group 1. Reflected: `step_Almost` (`+0xD8`, a u32, 1 in the data). `+0xDC` the HUD's GamePad part, `+0xE0` ready, `+0xE4`..`+0xF0` the notice waiting (shown, category, level, kind), `+0xF4` its delay.

- **The readiness** (`0x1020FD50`): the base's, the game player's actor with an inventory, the HUD's GamePad part. **The reset** (`0x10210400`): the base's, not ready, no notice waiting.
- **On** (`0x10210040`): the base's; turned on, the DRC manager's elements shown, then for each category 0..5 `updateWeaponLevelEvent` (`0x10210210`): its number, its name (the menus' file 3 entry `0x13`, `0x16`, `0x14`, `0x17`, `0x15`, `0x61`), its number again, its level (the game player's `0x1019ABE0`), the kills to the next level (`0x1019AC20`) and `step_Almost`, each "%d".
- **The update** (`0x102102F0`): ready once the readiness says so; the key guide (the base's); while on or asked for by the carousel, the screen at the carousel's slide (`0x102AAF80 − 1`, here without × 480); the notice's delay counted down, the notice sent when it's over.

**The kills to the next level** (`0x1019AC20`): one more kill at a time until the level changes (the game manager's `0x10289C40`), 0 if the curve's last x (`0x10289D20`: `MTH_FloatCurveMaxXGet`, truncated then rounded) is reached first; 0 at the last level (4), −1 past the categories.

## 3. The HUD's notice [V]

Every frame the player's HUD update (`0x100E4220`) first asks the application for its notice (`0x10210140`), outside the versus modes: without a weapon in use or a handling category (`+0xDE0`, its `+0x5A4` −1) (0, 1, the level kept (`+0xE0C`), 0, no delay); otherwise the category's level and its kind: 2 when it's above the level kept (unsigned), with a second's delay; else 1 when the kills to the next level are at most `step_Almost`; else 0; (1, the category, the level, the kind, the delay), and the level kept becomes the level. The notice (`0x10210140`): the same shown, category and level of the same kind keeps the shorter delay (at least 1e-7), of another kind it waits for the one waiting; a different one replaces it with its delay (at least 1e-7). When the delay ends (`0x1020FDE0`): for kind 2, with the actor, the DRC manager's sound `0x18` and, with the HUD's GamePad part, the loot log's line "<the menus' file 7 entry 0x23> <entry 0x24> <level>" (kind 8); then `displayHUDWeaponLevelEvent(shown, category, level, kind)` on player 2.

The level kept is 4 while the weapon is lowered (`0x100E62B0`), so a weapon taken out shows its level as kind 0 (or 1); a level is gained (kind 2) only by kills with the weapon out, the kills' credit (`0x1025FDE0` → `0x1019AB40`, [score.md](score.md) 2, 3: each level gained also scores 50; `kill_credit` checks the "almost" after a third handgun kill and the level gained with its loot line after the fourth).

## 4. The save [V]

The player state's `xp` (`rabbids_save::PlayerXP`, registration `0x101C4900`, the state's `+0xB0`, the save manager's `+0xBB0`): `weaponsXP`, the six categories' kills (packed u32s, `0x101C36F0`). The snapshot writes the six (`0x1019AA90`); the player state's restore sets them to 0 and copies the saved ones, six at most (`0x1019AA30`).

## 5. Mirrored [V, 2026-10-16]

`Rabbids/UserInterface/GamePad/DrcSmallApps.cpp`, `DrcSmallApps.h`; the HUD update's notice (`Rabbids/Player/PlayableActor/PlayableActorHud.cpp`); the kills to the next level (`Player::weaponProgress`) and the curve's last x (`GameManager::weaponMaxXp`); the save's `xp` (`Rabbids/Save/SaveManager/SaveManager.cpp`).

## 6. Checks

`weapon_level_skills` (`tools/check_weapon_level.py`): a bed save holds six zeros in `weaponsXP`; the fixture gives the handguns 4 kills and continues with the Browning: the HUD's notices (lowered, then the handguns at level 1, kind 0) and the six categories' lines, the handguns at level 1 with 10 kills to the next.
