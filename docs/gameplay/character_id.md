# The identity card

The Prepper pad's identity card ("MY ID"): who the current survivor is, how they're doing, and how many came before. One of the backpack's applications, `rabbids::APPCharacterID` (`Rabbids/UserInterface/GamePad/DrcSmallApps.cpp`, `DrcSmallApps.h`). Conventions as [flow.md](flow.md); the GamePad's framework as [inventory.md](inventory.md) 9; the survivors and their identities as [flow/death.md](flow/death.md).

## 1. On PC [V]

With the backpack open (Tab), V three times turns the carousel to "4 - MY ID". The card (on HUD_COMMANDER, FIRe's player 2, the movie's `dps_character_id`) shows the survivor's first and last names, job, age and sex, the score, the kills, the survivor's number (the first survivor 1, the next 2, …) and the best score; below it the time this survivor has survived, counting. It takes no input.

## 2. The class [V]

`rabbids::APPCharacterID` (hash `0x89B8D8DB`, size `0xE0`, registration `0x1021D770`, factory `0x1021D740`, vtable `0x103410C8`): `DRC_APPCharacterID.obj`, the DRC manager's application 22 of group 1. No reflected fields of its own; `+0xD8` ready, `+0xDC` the HUD's GamePad part. The readiness (`0x1021D320`): the base's, the game player's actor with an inventory, the HUD's GamePad part, the DRC manager (its `0x102DB5C0` is read into a local nothing uses). The reset (`0x1021D720`): the base's, not ready. Its opening phase is the shown phase at once (`0x101E3410`), and its key guide the base's (`0x101CF600`).

**On** (`0x1021D4E0`): the base's (`0x101CF350`); turned on, `setCharacterIDEvent` on player 2 (`0x1021D3C0`, nine arguments) then the DRC manager's elements shown (`0x102AF880`). The arguments:

| # | What | From |
|---|---|---|
| 1, 2 | first and last names | the survivor's name (`0x102DA810`: the DNA's profile name, else its first name and surname from Mng_Player's tables) copied into 0x100 wide characters and cut at its first space; without a space both are the whole name |
| 3 | job | `0x102DA720` |
| 4 | age | `0x102DA650`: `m_Age`, "%d" |
| 5 | sex | `0x102DA680`: Mng_Player's own text file 1, entry 6 for a woman (`m_IsWoman`), else 5 ("F", "M") |
| 6 | score | the game player's `+0x458` (`0x1019A170`), "%d" into 8 characters (7 at most) |
| 7 | kills | the game player's `+0x450`, "%d" (7) |
| 8 | the survivor's number | the game player's `+0x454` + 1, "%d" (7): `+0x454` is the profile's `stats.deaths`, which the player state's restore copies (`0x101BE380`, the save manager's `+0xBC4`) |
| 9 | best score | the greater of the profile's `stats.highScore` (the universe's `+0xC70`, the save manager's `+0xBCC`) and the score, "%d" (0x1F) |

The identity is the game player's copy of the save's `PlayerDna` (`+0x3D0`, `0x101BE800` at the restore): the profile's `player.state.character` here, as the HUD's rebirth log reads it.

**The update** (`0x1021D5E0`): ready once the readiness says so; the key guide; while on or asked for by the carousel, the card (the DRC manager's `+0x6B8`, `dps_character_id`) at the carousel's slide on player 2 (`(0x102AAF80 − 1) · 480`, 0), and the time survived (the game player's `+0x448` truncated, `%02d:%02d:%02d`) written into `dps_time_survived` (`+0x6BC`, FIRe vt+`0x80`) every frame.

## 3. Mirrored [V, 2026-10-16]

`Rabbids/UserInterface/GamePad/DrcSmallApps.cpp`, `DrcSmallApps.h`; the game player's `+0x454` (`Player::deaths`, restored with the kills and the play time, `Rabbids/Save/SaveManager/SaveManager.cpp`), the profile's high score (`SaveManager::profileHighScore`) and the sex's text (`PlayerManager::survivorSex`).

## 4. Checks

`character_id_card` (`tools/check_character_id.py`): a death in the airlock and the next survivor; the card's names, job and age are the rebirth log's, the score and kills 0, survivor 2, best 100 (the first survivor's: the Prepper pad is new gear, the score's event 6, [score.md](score.md)), and the time survived written with the card and counting.
